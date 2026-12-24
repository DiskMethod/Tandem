#ifndef STATION_ENCOUNTER_TICK_H
#define STATION_ENCOUNTER_TICK_H

/* The callback posts receipts only. The game thread checks owner identity
   once per named placement, never once per script row. The current catalog
   has at most one such placement per encounter. No compare across clocks. */
typedef struct {
    uint32_t object, life;
    bool readable;
} EpBinding;

static uint32_t ep_bind(EpBinding *b, const Campaign *campaign, uint32_t object) {
    if (!b->object) {
        b->object = object;
        b->life = world_controller_life(campaign, object);
        b->readable = b->life && b->life <= EP_MAX_LIFE;
    }
    return b->readable && b->object == object ? b->life : 0;
}

static uint64_t ep_echo(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!campaign->engine || !campaign->synced || !campaign->world || !campaign->guest
        || !campaign->scene || campaign->scene != campaign->peer_scene || !ep_airborne(local)
        || !ep_airborne(peer) || (local->down && peer->down) || !story.input.token
        || atomic_load(&bridge.active) != story.input.token
        || local->saw_epoch != campaign->peer_epoch || !story_simulation(campaign)
        || finish_signals() || peer->duo.echo != story.departure.echoed
        || !recent(campaign->now, story.rx, EP_RX))
        return 0;
    TcReceipt reply = tc_receipt(&story.flight_receipts, peer->duo.echo, campaign->now);
    return recent(campaign->now, reply.at, EP_ROUND) ? reply.at : 0;
}

static bool ep_poll(const PhaseHold *p, uint64_t cycle, uint64_t now) {
    uint64_t sample = atomic_load(&p->polled);
    uint64_t at = atomic_load(&p->polled_at);
    return (sample >> 16) == cycle && (uint16_t)sample == (uint16_t)at && recent(now, at, EP_REPEAT)
           && sample == atomic_load(&p->polled);
}

/* Attach a snapshot to this send only. Never persist a negative in me,
   even on a send failure, stalled menu worker, release or exit. */
static bool ep_publish(const Campaign *campaign, StoryFrame *copy) {
    if (!campaign->host || !campaign->engine || !story.input.token || !campaign->now
        || story.input.phase_live != campaign->now)
        return false;
    const Area *area = bridge_area(story.input.token);
    if (!area || area != story_map(story.me.live) || !ep_echo(campaign))
        return false;
    EpBinding owner = {0};
    uint64_t now = callback_now();
    bool any = false;
    const EpLedger *book = &story.input.ledger;
    if (book->life && book->verified == campaign->now) {
        owner = (EpBinding){book->subject, book->life, true};
        if (book->published == book->life)
            for (unsigned i = 0; i < area->n_input; i++) {
                const InputRule *rule = sensors + area->input + i;
                uint64_t cycle = atomic_load(&bridge.cycle[i]);
                if (!ep_rule(rule) || !story.me.hit[i] || (cycle >> 8) != story.input.token
                    || !(cycle & 255u) || rule->object != book->subject)
                    continue;
                *copy = story.me;
                copy->level[MAX_INPUTS / 64] |= (uint64_t)book->published << EP_LIFE_SHIFT;
                any = true;
                break;
            }
    }
    for (unsigned i = 0; i < area->n_input; i++) {
        const InputRule *r = &sensors[area->input + i];
        if (!ep_rule(r) || story.me.hit[i] == 255)
            continue;
        uint64_t cycle = (story.input.token << 8) | (story.me.hit[i] + 1u);
        const PhaseHold *p = bridge.phase + i;
        if (atomic_load(&bridge.cycle[i]) != cycle || !ep_poll(p, cycle, now)
            || atomic_load(&p->succeeded) == cycle)
            continue;
        uint32_t life = ep_bind(&owner, campaign, r->object);
        if (!life || (any && ep_owner(copy) != life) || atomic_load(&bridge.cycle[i]) != cycle
            || atomic_load(&p->succeeded) == cycle)
            continue;
        if (!any) {
            *copy = story.me;
            copy->level[MAX_INPUTS / 64] |= (uint64_t)life << EP_LIFE_SHIFT;
            any = true;
        }
        copy->level[i / 64] |= UINT64_C(1) << (i % 64);
    }
    return any;
}

static void ep_clear(EpEvidence *e) {
    e->first = e->last = 0;
    e->seq = 0;
    e->confirmed = false;
}

/* Require two different host frames, separated by a round trip that
   began on this PC AFTER the first host sample had to have aged out.
   Repeating one old poll, even in several new heartbeats, cannot qualify.
   This only prolongs a real, locally latched success. No owner packet
   creates a wait or changes a local condition or a pilot's controls. */
static bool ep_renew(const Campaign *campaign, EpBinding *owner, const InputRule *rule, unsigned i,
                     uint64_t cycle) {
    EpEvidence *e = story.input.evidence + i;
    const StoryFrame *peer = &story.peer;
    const PhaseHold *local = bridge.phase + i;
    uint64_t echo;
    if (!e->life || !ep_level(peer, i) || peer->hit[i] + 1u != (cycle & 255u) || !peer->host
        || ep_owner(peer) != e->life || !ep_poll(local, cycle, callback_now())
        || atomic_load(&local->waiting) != cycle || atomic_load(&local->returned) == cycle
        || !(echo = ep_echo(campaign)) || ep_bind(owner, campaign, rule->object) != e->life) {
        ep_clear(e);
        return false;
    }
    if (!e->first || !recent(campaign->now, e->last, EP_RX)) {
        e->confirmed = false;
        e->first = story.rx;
    } else if (e->seq != peer->seq && echo > e->first && echo - e->first >= EP_REPEAT) {
        e->confirmed = true;
    }
    e->seq = peer->seq;
    e->last = story.rx;
    if (e->confirmed && !e->reported
        && !recent(campaign->now, story.input.holding_since[i], EP_FALLBACK)) {
        e->reported = true;
        trace(campaign, "story.phase-held", i, rule->kind, cycle & 255);
    }
    return e->confirmed;
}

static void ep_fallback(const Campaign *campaign, const InputRule *rule, unsigned i,
                        uint64_t cycle) {
    /* Not a grant: stop withholding the original one-frame local success.
       The callback still checks the same occurrence, node and event. */
    atomic_store(&bridge.native_only[i], cycle);
    trace(campaign, "story.local", rule->event, rule->slot, cycle & 255);
    trace(campaign, "story.phase-local", i, rule->kind, cycle & 255);
}

/* Active acknowledgements and stale-state protection use the very
   same host incarnation. The 28-bit field is present only on the copy
   being sent, and never carries a partial or local game handle. */
static void ep_sample_owner(const Campaign *campaign, const Area *area, EpBinding *b) {
    EpLedger *q = &story.input.ledger;
    for (unsigned i = 0; i < area->n_input; i++) {
        const InputRule *rule = sensors + area->input + i;
        if (!ep_rule(rule) || atomic_load(&bridge.cycle[i]) >> 8 != story.input.token)
            continue;
        uint32_t life = ep_bind(b, campaign, rule->object);
        if (!life)
            return;
        if (q->life && q->life != life) {
            /* Same map and even the same address can get a new life.
               Retire the old evidence. Never turn an old positive or
               unconsumed permission into this actor's first attack. */
            for (unsigned k = 0; k < area->n_input; k++) {
                const InputRule *p = sensors + area->input + k;
                if (!ep_rule(p) || p->object != rule->object)
                    continue;
                uint64_t cycle = atomic_load(&bridge.cycle[k]);
                if (campaign->host) {
                    story.me.hit[k] = story.me.cycles[k] = 0;
                    if ((cycle >> 8) == story.input.token) {
                        uint64_t old = cycle;
                        atomic_compare_exchange_strong(&bridge.positive[k], &old, 0);
                    }
                } else {
                    atomic_store(&bridge.passed[k], 0);
                    ep_clear(story.input.evidence + k);
                }
            }
            trace(campaign, "story.controller", rule->object, q->life, life);
            uint32_t sender = q->sender;
            *q = (EpLedger){.sender = sender};
            story.urgent = true;
        }
        q->subject = rule->object;
        q->life = life;
        q->verified = campaign->now;
        return;
    }
}

static bool ep_keep_pulse(const Campaign *campaign, unsigned i, uint64_t cycle, uint32_t owner,
                          bool present) {
    EpLedger *b = &story.input.ledger;
    EpPulse *p = b->pending + i;
    unsigned n = cycle & 255;
    if (p->ordinal != n)
        *p = (EpPulse){0};
    if (!present) {
        if (!p->ordinal && b->life && recent(campaign->now, b->verified, EP_BRIEF))
            *p = (EpPulse){.observed = campaign->now, .life = b->life, .ordinal = (uint8_t)n};
        if (p->ordinal && p->life == b->life && recent(campaign->now, p->observed, EP_BRIEF))
            return false;
    } else if (!p->ordinal)
        return true;
    else if (owner && p->life == owner && recent(campaign->now, p->observed, EP_BRIEF)) {
        trace(campaign, "story.pulse", i, n, campaign->now - p->observed);
        *p = (EpPulse){0};
        return true;
    }
    uint64_t old = cycle;
    atomic_compare_exchange_strong(&bridge.positive[i], &old, 0);
    *p = (EpPulse){0};
    return false;
}
#endif
