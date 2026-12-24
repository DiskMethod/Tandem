#ifndef TANDEM_MOMENT_TICK_H
#define TANDEM_MOMENT_TICK_H

/* A missing countdown owner also reads as zero. Check the owner before and after the read and
 * require a positive sample in this attempt before reporting expiry. */
static bool countdown_value(const Campaign *campaign, const MomentSpan *area, uintptr_t *owner,
                            float *seconds) {
    TandemRead read = campaign->read;
    uintptr_t manager;
    return read && GET(campaign->image, AC6_PROFILES_RVA, manager) && GET(manager, 0x48, *owner)
           && GET(*owner, 0x94, *seconds) && *seconds >= 0.f && *seconds <= area->limit + 1.f
           && story_ptr(read, manager, 0x48, *owner)
           && story_ptr(read, campaign->image, AC6_PROFILES_RVA, manager);
}

static void moment_clock(const Campaign *campaign, const MomentSpan *area, uint64_t token) {
    if (!area->limit)
        return;
    MomentWork *in = &story.input.moments;
    uintptr_t owner = 0;
    float seconds = 0;
    bool valid_clock = countdown_value(campaign, area, &owner, &seconds);
    if (valid_clock && seconds > 0.f) {
        in->clock = owner;
        in->live_clock = token;
    }
    if (!valid_clock || owner != in->clock)
        in->live_clock = 0;
    atomic_store(&bridge.moments.clock, in->live_clock);
}

/* Several groups can watch the same escort, boss or wave on one tick.
   Limit distinct (test, subject) queries, not actors or memory reads.
   Never cache a world proof into the next frame or budget cheap clocks. */
enum { WITNESS_ACTOR = 1, WITNESS_SHIELD, WITNESS_ALIGNED, WITNESS_ALERT, WITNESS_STEP };

enum { WITNESS_BUDGET = 10 };

typedef struct {
    struct {
        unsigned mode, entity;
        bool live;
    } proof[WITNESS_BUDGET];

    unsigned n, blocked;
} MomentCache;

static bool moment_witness(const Campaign *campaign, MomentCache *cache, unsigned mode,
                           unsigned entity) {
    for (unsigned i = 0; i < cache->n; i++)
        if (cache->proof[i].mode == mode && cache->proof[i].entity == entity)
            return cache->proof[i].live;
    if (cache->n == WITNESS_BUDGET) {
        ++cache->blocked;
        return false;
    }
    unsigned i = cache->n++;
    cache->proof[i].mode = mode;
    cache->proof[i].entity = entity;
    cache->proof[i].live = mode == WITNESS_ALIGNED  ? world_event_aligned(campaign, entity)
                           : mode == WITNESS_SHIELD ? world_event_shield(campaign, entity)
                           : mode == WITNESS_ALERT
                               ? world_alert(campaign, entity)
                               : (mode == WITNESS_STEP && world_component_zero(campaign, entity))
                                     || world_event(campaign, entity);
    return cache->proof[i].live;
}

static bool moment_source(const Campaign *campaign, MomentCache *cache, const MomentRule *rule) {
    if (rule->guard) {
        unsigned entity = rule->guard & MOMENT_GUARD_ID;
        unsigned mode = (rule->guard & MOMENT_GUARD_SHIELD) ? WITNESS_SHIELD : WITNESS_ACTOR;
        if (rule->lead == MOMENT_ALERT)
            mode = entity >= 5000 ? WITNESS_ALERT : WITNESS_ALIGNED;
        else if (phase_actor(rule))
            mode = WITNESS_ALIGNED;
        else if (moment_component(rule))
            mode = WITNESS_STEP;
        return moment_witness(campaign, cache, mode, entity);
    }
    switch (rule->kind) {
        case MOMENT_SHIELD:
            return moment_witness(campaign, cache, WITNESS_SHIELD, rule->subject);
        case MOMENT_HEALTH:
        case MOMENT_POINTS:
        case MOMENT_DEAD:
        case MOMENT_EFFECT:
            return moment_witness(campaign, cache, WITNESS_ACTOR, rule->subject);
        case MOMENT_REGION:
            return moment_witness(campaign, cache, rule->lead ? WITNESS_ALIGNED : WITNESS_ACTOR,
                                  rule->subject);
        case MOMENT_RANGE:
            return moment_witness(campaign, cache, WITNESS_ACTOR, rule->subject)
                   && moment_witness(campaign, cache, WITNESS_ACTOR, rule->operand);
        default:
            return true;
    }
}

static void moment_receipt(const Campaign *campaign, const char *label, const MomentRule *rule,
                           unsigned i, uint64_t stamp, uint64_t started, uint64_t now) {
    /* c = local site / registration / authored slot / kind / outcome
       / wait-ms. No actor handles, save contents or raw game arguments. */
    uint64_t elapsed = started && now >= started ? now - started : 0;
    if (elapsed > 65535)
        elapsed = 65535;
    uint64_t value = i | ((stamp & 15) << 8) | ((uint64_t)rule->slot << 12)
                     | ((uint64_t)rule->kind << 20) | ((stamp & 240) << 20) | (elapsed << 32);
    /* Log-only discriminator: an exact count captured locally vs a
       post-AP follow-up. Do not reinterpret a legacy AP or death row. */
    if (((stamp & MOMENT_CAPTURE) && moment_count_edge(rule))
        || ((stamp & MOMENT_REPAIR) && rule->lead == MOMENT_CODA))
        value |= UINT64_C(1) << 28;
    if ((stamp & MOMENT_REPAIR) && phase_actor(rule))
        value |= UINT64_C(1) << 29;
    trace(campaign, label, story.me.live, rule->event, (int64_t)value);
}

#include "campaign/interactions/transit.h"

/* Keep only the identity of an AP-zero actor still shutting down. Never
   authorize a post-AP signal until BOTH world controllers independently
   reach their ordinary verified defeat receipt. No actor writes here. */
static void moment_drop_trail(MomentWork *in, unsigned j) {
    in->following &= ~(1u << j);
    in->prior_life[j] = UINT32_MAX; /* no re-acquisition on this registration */
}

static void moment_cut_trails(MomentWork *in) {
    if (in->following)
        for (unsigned j = 0; j < CODA_TRACKS; j++)
            if (in->following & (1u << j))
                moment_drop_trail(in, j);
}

static void moment_trails(const Campaign *campaign, MomentWork *in, const MomentSpan *span,
                          uint64_t now) {
    if (!in->following)
        return;
    for (unsigned j = 0; j < CODA_TRACKS; j++)
        if (in->following & (1u << j)) {
            MomentTrail *t = in->pending + j;
            if (t->site + 1u >= span->count) {
                moment_drop_trail(in, j);
                continue;
            }
            const MomentRule *rule = moments + span->first + t->site;
            MomentNode *ap = bridge.moments.sites + t->site;
            uint64_t id = (story.input.token << 8) | 1;
            uint64_t spent = atomic_load(&ap[1].consumed);
            if (!recent(now, t->began, 18000) || !recent(now, t->checked, 350)
                || atomic_load(&ap->occurrence) != id || !atomic_load(&ap->owner)
                || !atomic_load(&ap->event)
                || ((spent & ~UINT64_C(0xf0)) == id
                    && ((spent & (MOMENT_REPAIR | MOMENT_LOCAL))
                        || !recent(now, atomic_load(&ap[1].started), 550)))) {
                moment_drop_trail(in, j);
            } else if (now != t->checked) {
                if (!world_zero_trail(campaign, rule->subject, &t->trail))
                    moment_drop_trail(in, j);
                else
                    t->checked = now;
            }
        }
}

static void moment_disarm(void) {
    MomentReader *reader = &bridge.moments;
    if (atomic_exchange(&reader->armed, 0)) {
        ed_suspend(&story.input.moments);
        sc_reset();
        story.input.moments.broken = callback_now();
        moment_cut_trails(&story.input.moments);
        passage_suspend(&story.input.moments, callback_now());
        for (unsigned i = 0; i < MOMENT_LIMIT; i++) {
            atomic_store(&reader->sites[i].grant, 0);
            atomic_store(&reader->sites[i].until, 0);
        }
    }
    memset(story.me.moments.fresh, 0, sizeof story.me.moments.fresh);
    memset(story.me.moments.ending, 0, sizeof story.me.moments.ending);
}

/* An unsigned post-AP marker is not permission to trigger a death.
   Bind this secondary event to the *original* mutually witnessed AP
   registration, engine event instance and host lifetime. No guessed
   milestone on expiry, unexpected re-entry or an unmatched new actor. */
static uint16_t moment_coda(const Campaign *campaign, const MomentRule *rule, unsigned i,
                            uint64_t id, uint64_t now) {
    if (!i || rule->slot >= CODA_TRACKS || rule->kind != MOMENT_EFFECT || (id & 255) != 1)
        return 0;
    const MomentRule *prior = rule - 1;
    MomentNode *a = &bridge.moments.sites[i - 1], *b = a + 1;
    MomentWork *in = &story.input.moments;
    uint32_t life = in->prior_life[rule->slot];
    bool delayed = (in->following & (1u << rule->slot)) != 0;
    if (!life || life > UINT16_MAX || prior->subject != rule->subject || prior->event != rule->event
        || prior->slot != rule->slot
        || (prior->kind != MOMENT_HEALTH && prior->kind != MOMENT_POINTS) || prior->test
        || prior->operand || prior->value != 0x3f800000 || atomic_load(&a->occurrence) != id
        || atomic_load(&a->consumed) != id || !atomic_load(&a->owner) || !atomic_load(&b->owner)
        || atomic_load(&a->event) != atomic_load(&b->event)
        || !recent(now, atomic_load(&a->finished), delayed ? 18000 : 4200)
        || moment_edge(&story.me.moments, i - 1) != 1 || !moment_echo(&story.me.moments, i - 1)
        || moment_edge(&story.peer.moments, i - 1) != 1 || !moment_echo(&story.peer.moments, i - 1)
        || (!campaign->host && story.peer.moments.ending[rule->slot] != life))
        return 0;
    if (delayed) {
        MomentTrail *t = in->pending + rule->slot;
        if (t->site + 1u != i || !recent(now, t->checked, 350) || t->trail.sender != life
            || !world_zero_trail(campaign, rule->subject, &t->trail)) {
            moment_drop_trail(in, rule->slot);
            return 0;
        }
    }
    return life == world_defeat_receipt(campaign, rule->subject) ? (uint16_t)life : 0;
}

static uint16_t chord_life(const Campaign *campaign, const PhaseChord *g, const MomentRule *rule,
                           uint64_t id, bool source) {
    if (!g || g->channel >= PASSAGE_CHANNEL || (id & 255) != 1)
        return 0;
    uint32_t *bound = &story.input.moments.prior_life[g->channel];
    uint32_t life = world_controller_life(campaign, rule->guard);
    if (!*bound)
        *bound = life ? life : UINT32_MAX;
    if (!life || life > UINT16_MAX || life != *bound
        || (!source && story.peer.moments.ending[g->channel] != life))
        return 0;
    return (uint16_t)life;
}

static uint16_t waypoint_life(const Campaign *campaign, unsigned channel, const MomentRule *rule,
                              uint64_t id) {
    if (channel >= PASSAGE_CHANNEL)
        return 0;
    MomentWork *in = &story.input.moments;
    uint32_t life = world_aligned_life(campaign, rule->subject);
    uint32_t *bound = in->prior_life + channel;
    if (in->route_instance[channel] != (id & MOMENT_ORDINAL)) {
        in->route_instance[channel] = (uint8_t)(id & MOMENT_ORDINAL);
        *bound = life;
    }
    if (!life || life > UINT16_MAX || life != *bound
        || (!campaign->host && story.peer.moments.ending[channel] != life)) {
        *bound = UINT32_MAX;
        return 0;
    }
    return (uint16_t)life;
}

/* AC6 may legitimately release the first copy on its local deadline.
   That registration no longer polls. The slower copy should not have
   to wait out a *second* deadline once it has its own genuine result.
   Only acknowledge a matching offer which has already echoed ours.
   Never mark this source fresh, reconstruct a result, or let this
   acknowledgment arm an actor transfer or a subsequent repair. */
static bool moment_receipt_only(const MomentSpan *span, const Passage *walk, const MomentRule *rule,
                                unsigned i) {
    return !rule->lead && !moment_component(rule) && !moment_timed(rule)
           && rule->kind != MOMENT_RESIDENT && !(i + 1 < span->count && rule[1].lead == MOMENT_CODA)
           && !(walk && (walk->arm == i || passage_site(walk, i)));
}

static bool moment_late_echo(const MomentSpan *span, const Passage *walk, const MomentRule *rule,
                             const MomentNode *node, unsigned i, uint64_t id, uint64_t consumed,
                             uint64_t started, uint64_t now) {
    const MomentWire *m = &story.me.moments, *p = &story.peer.moments;
    unsigned n = (unsigned)(id & MOMENT_ORDINAL);
    if (!(consumed & MOMENT_LOCAL) || (consumed & (MOMENT_EMPTY | MOMENT_REPAIR))
        || !moment_receipt_only(span, walk, rule, i) || moment_echo(m, i) || moment_edge(m, i) != n
        || moment_edge(p, i) != n || !moment_echo(p, i) || !started
        || started <= story.input.moments.broken || atomic_load(&node->signal) != id)
        return false;
    uint64_t finished = atomic_load(&node->finished);
    return finished >= started && finished - started >= moment_window(rule)
           && recent(now, finished, 18000) && atomic_load(&node->owner) && atomic_load(&node->event)
           && atomic_load(&node->occurrence) == id && atomic_load(&node->consumed) == consumed;
}

/* After real contention, reserve time for an original result that
   hasn't even entered the exchange. Inside the final 400 ms it still
   needs two directions of traffic plus both callback polls. Preserve
   rotation within both groups. These are scheduling hints, not grants:
   the consumer still checks all identities and times from scratch. */
static void moment_priorities(const MomentSpan *span, const MomentReader *reader,
                              const MomentWire *mine, uint64_t token, uint64_t now, unsigned start,
                              uint8_t order[MOMENT_LIMIT]) {
    _Static_assert(MOMENT_LIMIT <= 256, "one-byte local site index");
    unsigned early = 0, rest = 0;
    uint8_t normal[MOMENT_LIMIT];
    for (unsigned k = 0; k < span->count; k++) {
        unsigned i = (start + k) % span->count;
        const MomentNode *node = reader->sites + i;
        const MomentRule *rule = moments + span->first + i;
        uint64_t id = atomic_load(&node->occurrence), since = atomic_load(&node->started);
        unsigned window = moment_window(rule);
        if ((id >> 8) == token && (id & MOMENT_ORDINAL)
            && moment_edge(mine, i) != (id & MOMENT_ORDINAL) && recent(now, since, window)
            && window - (now - since) <= 400
            && (atomic_load(&node->consumed) & ~UINT64_C(0xf0)) != id)
            order[early++] = (uint8_t)i;
        else
            normal[rest++] = (uint8_t)i;
    }
    memcpy(order + early, normal, rest);
}

static void moment_tick(const Campaign *campaign, const Area *area) {
    const MomentSpan *span = moment_span(area);
    MomentReader *reader = &bridge.moments;
    MomentWork *in = &story.input.moments;
    MomentWire *mine = &story.me.moments;
    const MomentWire *peer = &story.peer.moments;
    uint64_t token = story.input.token, now = callback_now();
    bool listening =
        token && campaign->engine && campaign->world && campaign->synced && campaign->guest
        && story.me.focus && story.peer.focus && !story.me.film && !story.peer.film
        && !story.me.pause && !story.peer.pause && !(campaign->down && campaign->peer_down)
        && !(story.me.down && story.peer.down) && !field_action(story.me.plan.kind)
        && !field_action(story.peer.plan.kind) && recent(campaign->now, story.rx, DUO_HICCUP);
    if (!listening) {
        moment_disarm();
        atomic_store(&reader->expires, now + 340);
        return;
    }
    moment_clock(campaign, span, token);
    memset(mine->ending, 0, sizeof mine->ending);
    atomic_store(&reader->expires, now + 340);
    atomic_store(&reader->armed, token);
    /* Keep hearing the local wait during ordinary packet jitter. A
       previously granted passage, however, is not a lease on stale data.
       Do not mint an echo, repair or passage until a new frame arrives. */
    if (!recent(campaign->now, story.rx, 480)) {
        ed_suspend(in);
        in->broken = now;
        passage_suspend(in, now);
        moment_cut_trails(in);
        for (unsigned i = 0; i < span->count; i++) {
            atomic_store(&reader->sites[i].grant, 0);
            atomic_store(&reader->sites[i].until, 0);
        }
        memset(mine->fresh, 0, sizeof mine->fresh);
        return;
    }
    moment_trails(campaign, in, span, now);
    const Passage *passing = passage_for(area);
    unsigned start = in->cursor;
    MomentCache cache = {0};
    bool updated = false;
    unsigned later = 0;
    uint8_t tail[MOMENT_LIMIT], order[MOMENT_LIMIT];
    bool pressure = recent(now, in->pressure, 300);
    if (pressure)
        moment_priorities(span, reader, mine, token, now, start, order);
    /* A spectator still runs the encounter. One-way wake-ups are
       allowed only from the surviving pilot with BOTH KO receipts.
       The abandoned body cannot be a new source of contact. */
    bool pair_up = !(campaign->down || campaign->peer_down || story.me.down || story.peer.down);
    bool lead =
        pair_up
        || (campaign->peer_down && story.peer.knockout && story.me.witness == story.peer.knockout
            && story_spectator_witness(campaign));
    bool follow = pair_up || (campaign->down && story_watch_live(campaign));
    for (unsigned k = 0; k < span->count + later; k++) {
        bool first = k < span->count;
        unsigned i =
            first ? (pressure ? order[k] : (start + k) % span->count) : tail[k - span->count];
        MomentNode *node = reader->sites + i;
        bool was_fresh = moment_fresh(mine, i);
        moment_publish(mine, i, false);
        unsigned remote = moment_edge(peer, i);
        if (in->remote[i] != remote) {
            in->remote[i] = (uint8_t)remote;
            in->peer_at[i] = now;
        }
        uint64_t id = atomic_load(&node->occurrence);
        if ((id >> 8) != token || !(id & MOMENT_ORDINAL))
            continue;
        const MomentRule *rule = &moments[span->first + i];
        uint64_t consumed = atomic_load(&node->consumed);
        uint64_t started = atomic_load(&node->started);
        bool can_share = rule->lead != MOMENT_ALERT || lead;
        bool can_follow = rule->lead != MOMENT_ALERT || follow;
        if ((consumed & ~UINT64_C(0xf0)) == id) {
            if (moment_late_echo(span, passing, rule, node, i, id, consumed, started, now)) {
                moment_offer(mine, i, (unsigned)(id & MOMENT_ORDINAL), true);
                updated = true;
                moment_receipt(campaign, "story.moment-late", rule, i, consumed, started, now);
            }
            /* If the final echo was dropped, repeat the original source
               while that same local activation is still fresh. No renewal
               after a pause, a repair, a local fallback or a lost witness. */
            if (was_fresh && can_share && moment_lead(rule, campaign->host)
                && !(consumed & (MOMENT_REPAIR | MOMENT_LOCAL)) && atomic_load(&node->signal) == id
                && moment_edge(mine, i) == (id & MOMENT_ORDINAL) && recent(now, started, 550)
                && moment_source(campaign, &cache, rule)) {
                if (rule->lead == MOMENT_CODA) {
                    uint16_t life = moment_coda(campaign, rule, i, id, now);
                    if (life) {
                        mine->ending[rule->slot] = life;
                        moment_publish(mine, i, true);
                    }
                } else if (phase_actor(rule)) {
                    const PhaseChord *g = phase_chord(area, rule);
                    uint16_t life = chord_life(campaign, g, rule, id, true);
                    if (life) {
                        mine->ending[g->channel] = life;
                        moment_publish(mine, i, true);
                    }
                } else if (rule->lead == MOMENT_WAYPOINT) {
                    unsigned j = waypoint_channel(span, i);
                    uint16_t life = waypoint_life(campaign, j, rule, id);
                    if (life) {
                        mine->ending[j] = life;
                        moment_publish(mine, i, true);
                    }
                } else
                    moment_publish(mine, i, true);
            }
            if (in->reported[i] != consumed) {
                in->reported[i] = consumed;
                if (rule->lead == MOMENT_ALERT && !(consumed & MOMENT_EMPTY) && campaign->attention
                    && ((consumed & MOMENT_REPAIR) ? can_follow : can_share))
                    campaign->attention(campaign, rule->guard & MOMENT_GUARD_ID, UINT16_MAX);
                moment_receipt(campaign, "story.moment", rule, i, consumed, started,
                               atomic_load(&node->finished));
            }
            continue;
        }
        unsigned n = (unsigned)(id & MOMENT_ORDINAL);
        unsigned wait = av_site(area, rule, i);
        if (wait < AV_WAITS && n == 1 && recent(campaign->now, story.rx, 230)) {
            uint64_t sample = atomic_load(&node->eligible);
            uint64_t observed = atomic_load(&node->observed);
            bool yes = sample == (id | MOMENT_CAPTURE);
            bool announced = !campaign->host && remote == n && recent(now, in->peer_at[i], 480);
            if ((yes || sample == id) && observed > in->broken && recent(now, observed, 120)
                && atomic_load(&node->owner) && atomic_load(&node->event)
                && atomic_load(&node->occurrence) == id)
                world_vital_watch(campaign, wait, id, yes, announced);
        }
        if (moment_component(rule) && atomic_load(&node->owner) && atomic_load(&node->event)
            && recent(now, atomic_load(&node->observed), 200)) {
            uint16_t site = (uint16_t)((n << 8) | (i + 1));
            world_component_watch(campaign, rule->subject, site);
            uint64_t observed = atomic_load(&node->eligible);
            if (observed && observed == atomic_load(&node->observed)
                && atomic_load(&node->signal) == id && atomic_load(&node->occurrence) == id)
                world_component_sample(campaign, rule->subject, site, observed);
        }
        if (moment_timed(rule) && atomic_load(&reader->clock) != token) {
            /* A missing owner reads as zero in AC6. A stale, previously
               verified countdown must not qualify this observation. */
            atomic_store(&node->grant, 0);
            uint64_t before = id;
            atomic_compare_exchange_strong(&node->signal, &before, 0);
            if (moment_edge(mine, i)) {
                moment_offer(mine, i, 0, false);
                updated = true;
            }
            continue;
        }
        if (started && in->warned[i] != n && !recent(now, started, 450)) {
            moment_receipt(campaign, "story.moment-wait", rule, i, id, started, now);
            in->warned[i] = (uint8_t)n;
        }
        bool local = atomic_load(&node->signal) == id;
        if (wait < AV_WAITS && !local && atomic_load(&node->grant)) {
            atomic_store(&node->grant, 0);
            atomic_store(&node->until, 0);
        }
        if ((rule->kind == MOMENT_RESIDENT || wait < AV_WAITS) && !local && moment_edge(mine, i)) {
            moment_offer(mine, i, 0, false);
            updated = true;
        }
        bool both = remote == n;
        if ((remote != 0 && !local) || (local && !both)
            || (rule->kind == MOMENT_RESIDENT && !local))
            ed_attention(campaign, rule, i, first, remote != 0, now, &in->director);
        unsigned decision = ed_decide(campaign, area, span, i, id, now, both, local, node);
        enum ScoreDecision clock = sc_moment(campaign, rule, node, i, id, now, both, local);
        if (decision == ED_PENDING || clock == SC_DEFER) {
            atomic_store(&node->grant, 0);
            atomic_store(&node->until, 0);
            continue;
        }
        /* Only the follower can recover a missed NPC waypoint or a
           qualified post-AP signal. Either pilot can open a verified AI
           wake-up OR. The receiver must be polling this node now. */
        bool projection = !local && can_follow && moment_lead(rule, !campaign->host) && both
                          && moment_fresh(peer, i) && recent(now, in->peer_at[i], 475)
                          && recent(campaign->now, story.rx, 230);
        if (decision == ED_CONCLUDED || clock == SCORE_RECOVER_LEVEL)
            projection = true;
        bool fresh =
            local && can_share && moment_lead(rule, campaign->host) && recent(now, started, 550);
        uint16_t life = 0;
        unsigned channel = rule->slot;
        const PhaseChord *chord = NULL;
        if (rule->lead == MOMENT_WAYPOINT && (projection || fresh)) {
            channel = waypoint_channel(span, i);
            life = waypoint_life(campaign, channel, rule, id);
            if (!life)
                projection = fresh = false;
        }
        if (phase_actor(rule) && (projection || fresh)) {
            if (projection && atomic_load(&node->eligible) != id)
                projection = false;
            chord = phase_chord(area, rule);
            if (fresh || projection)
                life = chord_life(campaign, chord, rule, id, fresh);
            if (!life)
                projection = fresh = false;
        }
        if (rule->lead == MOMENT_CODA && (projection || fresh)) {
            life = moment_coda(campaign, rule, i, id, now);
            if (!life)
                projection = fresh = false;
        }
        if (!projection && !passage_site(passing, i)
            && atomic_load(&node->grant) == (id | MOMENT_REPAIR))
            atomic_store(&node->grant, 0);
        if (!local && !projection)
            continue;
        if (!recent(now, atomic_load(&node->observed), 310))
            continue;
        bool matched = both && moment_echo(peer, i);
        bool announced = moment_edge(mine, i) == n;
        /* Don't repeatedly walk a loaded NPC group while waiting for
           the peer. Re-check on grant, however, even after an echo. */
        if (!fresh && !projection && announced && !matched && both == moment_echo(mine, i))
            continue;
        if (!fresh && !projection && matched && now < atomic_load(&node->until)
            && (atomic_load(&node->grant) & ~UINT64_C(0xf0)) == id)
            continue;
        /* A catch-up must not steal one of the ten actor proofs from
           a joint release still inside its original window. Inspect it
           at the end of this same pass; normal priority after 180 ms.
           No additional probes, saved pointers, or weaker proofs. */
        if (first && matched && local && announced && moment_echo(mine, i)
            && recent(now, started, 180) && !recent(now, in->peer_at[i], moment_window(rule))
            && moment_receipt_only(span, passing, rule, i)) {
            tail[later++] = (uint8_t)i;
            continue;
        }
        unsigned previous = cache.n;
        bool proved = decision == ED_CONCLUDED || (life && rule->lead == MOMENT_WAYPOINT)
                      || moment_source(campaign, &cache, rule);
        if (cache.n > previous)
            in->cursor = (i + 1) % span->count;
        if (!proved || atomic_load(&node->occurrence) != id) {
            if (projection)
                atomic_store(&node->grant, 0);
            continue;
        }
        if (!announced || (both && !moment_echo(mine, i))) {
            moment_offer(mine, i, n, both);
            updated = true;
        }
        if (life && fresh)
            mine->ending[chord ? chord->channel : channel] = life;
        moment_publish(mine, i, fresh);
        if (matched) {
            if (n == 1 && local && i + 1 < span->count && rule[1].lead == MOMENT_CODA
                && rule[1].slot < CODA_TRACKS && !in->prior_life[rule[1].slot]) {
                unsigned j = rule[1].slot;
                uint32_t ended = world_defeat_receipt(campaign, rule->subject);
                MomentTrail *t = in->pending + j;
                if (ended)
                    in->prior_life[j] = ended;
                else if (world_zero_trail(campaign, rule->subject, &t->trail)) {
                    t->began = t->checked = now;
                    t->site = (uint16_t)i;
                    in->prior_life[j] = t->trail.sender;
                    in->following |= 1u << j;
                } else
                    in->prior_life[j] = UINT32_MAX;
            }
            atomic_store(&node->until, now + (projection ? 120 : 210));
            atomic_store(&node->grant, id | (projection ? MOMENT_REPAIR : 0));
        }
    }
    ed_report(campaign, area, span, token, now);
    if (cache.blocked) {
        ++in->crowded;
        in->deferred += cache.blocked;
        if (cache.blocked >= 4)
            in->pressure = now;
    }
    if (passage_tick(campaign, passing, reader, in, mine, peer, token, now))
        updated = true;
    /* Both sides repeat all offers and echoes on ordinary heartbeats.
       Coalesce same-frame scene events; do not enqueue one packet per
       enemy, timer or callback. */
    if (updated && !recent(now, in->published, 30)) {
        story.urgent = true;
        in->published = now;
    }
}
#endif
