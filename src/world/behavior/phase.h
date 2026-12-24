#ifndef TANDEM_WORLD_PHASE_H
#define TANDEM_WORLD_PHASE_H

/* Armor and phase state are distinct from AP and ACS. Only stock game
   writers, readers and event operations are used. No supplied ID, origin,
   node pointer, allocator or party reference is passed to a game method. */
enum {
    W_SHIELD = 1,
    W_THRESHOLD = 2,
    W_PROTECTION = 4,
    W_STATUS = 8,
    W_LOCKED = 1,
    W_UNRESTRICTED = 0,
    W_RATIO_FIRST = 2,
    W_ABS_ONE = W_RATIO_FIRST + W_COUNT(w_ratios),
    W_ABS_TWO = W_ABS_ONE + 1,
    W_EFFECT_OWNER = 0x3839eb8,
    W_LIVE_EFFECTS = 192
};

_Static_assert(W_ABS_TWO < 16, "phase floor mask");
_Static_assert((W_SHIELD | W_THRESHOLD | W_PROTECTION | W_STATUS) == WORLD_PHASE_MASK,
               "phase receipt classes must match the sender");

/* Terminal membership is a witness, never a trigger to kill. */
typedef struct {
    const int32_t *list;
    unsigned count, held;
    uint32_t local, definition;
    uint16_t floors;
    bool immunity, generic;
    uint64_t ending;
} WRegistry;

static bool w_special(const Campaign *campaign, uint64_t key) {
    return td_actor(campaign->mission, key) != NULL;
}

static WRegistry w_registry(const Campaign *campaign, uint64_t key) {
    const TDActor *a = td_actor(campaign->mission, key);
    if (a)
        return (WRegistry){a->effects, a->count,      a->held, a->local, a->definition,
                           a->floors,  !!a->immunity, false,   a->ending};
    int i = w_find(key);
    if (i >= 0 && w_rule_index[i]) {
        const WPhaseRule *p = w_phase_rules + w_rule_index[i] - 1;
        const WRoute *route = w_route(campaign->mission);
        if (route && route->mst == p->mst)
            return (WRegistry){w_phase_ids + p->first,
                               p->count,
                               p->count,
                               2100000000u + p->mst * 10000u + p->entity,
                               p->definition,
                               p->floors,
                               !!p->immunity,
                               true,
                               0};
    }
    return (WRegistry){0};
}

static bool w_terminal_profile(const Campaign *campaign, uint64_t key) {
    /* Registration-specific: a different map observes the very same
       status as an ordinary, non-terminal event. Never use the ID alone. */
    const TDActor *a = td_actor(campaign->mission, key);
    return a && a->ending;
}

static bool w_phase_changed(const WArmor *left, const WArmor *right) {
    return left->lifetime != right->lifetime || left->maximum != right->maximum
           || left->fields != right->fields || left->effects != right->effects
           || left->floor != right->floor || left->immune != right->immune;
}

static uint64_t w_bits(unsigned n) {
    return (UINT64_C(1) << n) - 1;
}

static bool w_allowed_floor(WRegistry reg, uint8_t floor) {
    /* Unrestricted is an observation, not a new script selector. Generic
       clearing can undo only a matching floor installed for this life. */
    return reg.floors && floor <= W_ABS_TWO
           && (floor == W_UNRESTRICTED || (reg.floors & (1u << floor)));
}

static bool w_blocks_zero(uint8_t floor) {
    return floor >= W_ABS_ONE || (floor >= W_RATIO_FIRST && w_ratios[floor - W_RATIO_FIRST] > 0.f);
}

static bool w_armor_ok(const Campaign *campaign, const WArmor *armor) {
    if (!armor->key || !armor->lifetime || !armor->maximum || armor->maximum > 10000000
        || !armor->fields || (armor->fields & ~15u) || armor->unused || armor->immune > 1
        || (!(armor->fields & W_PROTECTION) && armor->immune) || armor->floor > W_ABS_TWO
        || (!(armor->fields & W_THRESHOLD) && armor->floor)
        || (!(armor->fields & W_STATUS) && armor->effects))
        return false;
    if (armor->fields & W_SHIELD) {
        if (!(armor->capacity > 0.00000012f && armor->capacity <= 10000000.f)
            || !(armor->barrier >= -.000101f && armor->barrier <= armor->capacity))
            return false;
    } else if (armor->capacity != 0.f || armor->barrier != 0.f)
        return false;
    WRegistry reg = w_registry(campaign, armor->key);
    if ((armor->fields & W_STATUS) && !reg.count)
        return false;
    if ((armor->fields & W_PROTECTION) && !reg.immunity)
        return false;
    if ((armor->fields & W_THRESHOLD) && !w_allowed_floor(reg, armor->floor))
        return false;
    return !(armor->effects & ~w_bits(reg.count));
}

#include "world/controller/combat/effect_cycle.h"
#include "world/controller/combat/shield.h"

static bool w_receive_armor(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                            size_t n, uint32_t lag, uint64_t sample) {
    WArmor rows[W_BURST];
    int ids[W_BURST];
    if (header->count > W_BURST || n != sizeof(*rows) * header->count)
        return false;
    memcpy(rows, src, n);
    for (unsigned j = 0; j < header->count; j++) {
        ids[j] = w_find(rows[j].key);
        if (ids[j] < 0 || !rows[j].frame || rows[j].frame >= header->serial
            || !w_armor_ok(campaign, rows + j))
            return false;
        for (unsigned k = 0; k < j; k++)
            if (ids[k] == ids[j])
                return false;
    }
    for (unsigned j = 0; j < header->count; j++) {
        WArmor *armor = rows + j;
        WRemote *r = w_remote(ids[j]);
        if (armor->frame <= w_track(ids[j])->resume_floor || header->serial <= r->armoring
            || armor->lifetime < r->latest.lifetime
            || (armor->lifetime == r->armor.lifetime && armor->frame < r->armor.frame)
            || armor->lifetime < r->armor.lifetime) {
            ++ws.stale;
            continue;
        }
        if (armor->frame > r->frame)
            ++ws.timing.charge;
        uint64_t at = w_sample_at(campaign->now, lag);
        if (!w_recent(campaign->now, at, W_VITAL_MS))
            at = 0;
        bool consecutive = r->armor.lifetime == armor->lifetime
                           && r->armor.maximum == armor->maximum && at >= r->armor_time
                           && w_recent(campaign->now, r->armor_time, 1000);
        r->armor_before = consecutive ? r->armor_time : 0;
        r->constant = consecutive ? (uint8_t)(r->armor.fields & armor->fields) : 0;
        if (r->armor.floor != armor->floor)
            r->constant &= ~W_THRESHOLD;
        if (r->armor.immune != armor->immune)
            r->constant &= ~W_PROTECTION;
        r->steady = (r->constant & W_STATUS) ? ~(r->armor.effects ^ armor->effects) : 0;
        ec_receive(campaign, (unsigned)ids[j], armor, sample);
        /* An identical heartbeat does not open a prediction gap in
           between receipt and the next actor turn. It also cannot
           extend the ticket: only a fresh native readback can do that. */
        if (!consecutive || !(r->constant & W_SHIELD) || !at || r->armor.capacity != armor->capacity
            || r->armor.barrier != armor->barrier || !(armor->barrier > 0.f))
            charge_forget((unsigned)ids[j]);
        r->charge_edge = ag_change(&r->armor, armor)
                         || (r->charge_edge && r->armoring > w_track(ids[j])->last_armor
                             && (armor->fields & W_SHIELD) && r->armor.lifetime == armor->lifetime);
        r->armor = *armor;
        r->armor_time = at;
        r->armoring = header->serial;
        ++ws.rx;
    }
    return true;
}

/* Query the actor's own live status list. Reject unstable membership rather than treating it as an
 * absent effect. */
static bool w_membership(const Campaign *campaign, const WRef *actor_ref, WRegistry reg,
                         uint64_t *out) {
    TandemRead read = campaign->read;

    struct {
        uintptr_t tag, head, actor;
    } h, again;

    struct Item {
        int32_t key, other;
        uintptr_t row;
        uint8_t reserved[0x28];
        uintptr_t next, prior;
    } node;

    _Static_assert(offsetof(struct Item, next) == 0x38, "status link");
    uintptr_t list, current, previous = 0;
    if (!reg.count || !GET(actor_ref->actor, 0x308, list) || !GET(list, 0, h)
        || h.tag != campaign->image + W_EFFECT_OWNER || h.actor != actor_ref->actor)
        return false;
    uint64_t observed = 0;
    unsigned n = 0;
    for (current = h.head; current; current = node.next) {
        if (++n > W_LIVE_EFFECTS || !GET(current, 0, node) || node.prior != previous
            || node.next == current || !valid(node.row))
            return false;
        for (unsigned j = 0; j < reg.count; j++)
            if (node.key == reg.list[j])
                observed |= UINT64_C(1) << j;
        previous = current;
    }
    if (!GET(list, 0, again) || memcmp(&h, &again, sizeof(h))
        || !GET(actor_ref->actor, 0x308, current) || list != current)
        return false;
    *out = observed;
    return true;
}

/* Floor commands at EMEVD 2004:1034/1035 and the paired 2004:15
   immunity bits. A non-authored or half-transitioned value is unknown. */
static void w_protections(const Campaign *campaign, const WRef *actor_ref, WArmor *armor) {
    TandemRead read = campaign->read;
    uint8_t policy, body;
    int32_t lower;
    float ratio;
    if (!GET(actor_ref->data, 0x384, policy) || !GET(actor_ref->actor, 0x365, body))
        return;
    if ((policy & 1) == ((body >> 5) & 1)) {
        armor->immune = policy & 1;
        armor->fields |= W_PROTECTION;
    }
    if (!(policy & 12)) {
        armor->floor = W_UNRESTRICTED;
        armor->fields |= W_THRESHOLD;
    } else if ((policy & 12) == 4 && GET(actor_ref->data, 0x2c4, lower) && lower >= 0
               && lower <= 2) {
        armor->floor = lower ? (uint8_t)(W_ABS_ONE + lower - 1) : W_LOCKED;
        armor->fields |= W_THRESHOLD;
    } else if ((policy & 12) == 8 && GET(actor_ref->data, 0x2c8, ratio)) {
        for (unsigned j = 0; j < W_COUNT(w_ratios); j++)
            if (w_ratios[j] == ratio) {
                armor->floor = (uint8_t)(W_RATIO_FIRST + j);
                armor->fields |= W_THRESHOLD;
                break;
            }
    }
}

static void w_armor_observe(const Campaign *campaign, unsigned i, const WFrame *frame,
                            WArmors *updates, WArmors *changes) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    WRegistry reg = w_registry(campaign, frame->key);
    WArmor armor = {.key = frame->key, .lifetime = frame->lifetime, .maximum = frame->maximum};
    if (frame->flags & W_HIDDEN)
        return;
    WShield b;
    if ((frame->flags & W_ACTIVE) && w_shield(campaign, actor_ref, &b)) {
        armor.fields |= W_SHIELD;
        armor.capacity = b.maximum;
        armor.barrier = b.current;
    }
    if (reg.local && actor_ref->definition == reg.definition) {
        if (reg.generic) {
            /* A persistent marker doesn't need a linked-list walk at
               motion frequency. A shield or defeat still proceeds now. */
            if (!track->follow_phase && !armor.fields && (frame->flags & W_ACTIVE)
                && w_recent(campaign->now, track->queried, w_bar(i) ? 46 : 140))
                return;
            track->queried = campaign->now;
        }
        if (reg.immunity || reg.floors) {
            w_protections(campaign, actor_ref, &armor);
            if (!reg.immunity) {
                armor.fields &= ~W_PROTECTION;
                armor.immune = 0;
            }
            if (!w_allowed_floor(reg, armor.floor)) {
                armor.fields &= ~W_THRESHOLD;
                armor.floor = 0;
            }
        }
        if (reg.count && w_membership(campaign, actor_ref, reg, &armor.effects)) {
            armor.fields |= W_STATUS;
            if (!(frame->flags & W_DEFEAT) || frame->health)
                armor.effects &= ~reg.ending;
        }
    }
    if (!armor.fields || !w_armor_ok(campaign, &armor))
        return;
    bool change = w_phase_changed(&track->armor, &armor) || ag_change(&track->armor, &armor);
    /* A receiver needs two observations of durable state. The second
       must be an independent engine read, not a duplicate packet. */
    bool follow = (track->follow_phase && track->armor_at < campaign->now)
                  || w_recent(campaign->now, track->missing_phase, W_POSE_MS);
    /* A standing, fully charged target may receive the first shot at
       any time. Don't let its normal unchanged-value heartbeat (up
       to 410ms) systematically arrive after a 380ms contact receipt. */
    unsigned renew = reg.local ? (reg.generic && !w_bar(i) ? 325 : 190) : 410;
    if ((armor.fields & W_SHIELD) && armor.barrier > 0
        && (w_bar(i) || w_driven[i] || track->pace.priority
            || track->distance <= WP_MEDIUM * WP_MEDIUM))
        renew = W_AUTH_MS * 2 / 5;
    if (!change && !follow && track->armor.barrier == armor.barrier
        && track->armor.capacity == armor.capacity
        && w_recent(campaign->now, track->armor_at, renew))
        return;
    if (!w_keep(actor_ref, campaign->read))
        return;
    WArmors *batch = change || follow ? changes : updates;
    batch->row[batch->header.count++] = armor;
}

static bool w_post_defeat(const Campaign *campaign, const WTrack *track, const WArmor *armor) {
    if (!track->post_ap || !track->terminal || track->life != armor->lifetime
        || !(armor->fields & W_STATUS))
        return false;
    const TDActor *role = td_actor(campaign->mission, armor->key);
    return role && (armor->effects & role->ending);
}

static void w_armor_sent(const Campaign *campaign, WTrack *track, const WArmor *armor,
                         uint64_t sampled) {
    bool changed = w_phase_changed(&track->armor, armor);
    bool pair = track->follow_phase && !changed && track->armor_at < sampled
                && w_recent(sampled, track->armor_at, 1000);
    if (pair) {
        ++ws.phase_pairs;
        if (w_post_defeat(campaign, track, armor)) {
            track->post_ap = 0;
            ++ws.post_witness;
        }
    }
    /* No confirmation for gauge-only changes. A rejected send leaves
       the last successful sample intact so the next tick can retry. */
    track->follow_phase = (armor->fields & ~W_SHIELD) && !pair && (changed || track->follow_phase);
    if (ag_change(&track->armor, armor))
        ++ws.shield_edges;
    track->charge_rush = false;
    track->armor = *armor;
    track->armor_at = sampled;
}

static void ct_ending(const Campaign *campaign, unsigned i, const WArmor *armor) {
    /* Preserve exactly one genuine post-AP marker if either half of
       the pair met a full outbox. Its original lifetime AND observation
       time survive. It can only follow a successful terminal frame. */
    if (!w_post_defeat(campaign, w_track(i), armor))
        return;
    for (unsigned k = 0; k < W_CUES; k++) {
        WTerminal *p = ws.terminal + k;
        if (p->index != i || !p->recorded || p->frame.lifetime != armor->lifetime
            || p->revision != atomic_load(&w_revision) || p->frame.key != armor->key
            || p->frame.maximum != armor->maximum)
            continue;
        p->pending_phase = *armor;
        p->pending_at = campaign->now;
        if (!armor->frame && p->deliveries < 3)
            p->retry = campaign->now;
        return;
    }
}

static void ag_unposted(const Campaign *campaign, WTrack *track, const WArmor *armor) {
    if (!track->terminal && track->life == armor->lifetime) {
        if (!w_recent(campaign->now, track->missing_phase, W_POSE_MS))
            track->rush = true;
        track->missing_phase = campaign->now;
        track->missing_fields = armor->fields;
    }
}

static void w_armor_send(const Campaign *campaign, WArmors *batch, uint16_t kind) {
    unsigned ready = 0;
    for (unsigned j = 0; j < batch->header.count; j++) {
        WArmor armor = batch->row[j];
        int i = w_find(armor.key);
        if (i < 0)
            continue;
        if (!(armor.frame = ct_frame((unsigned)i, armor.lifetime, campaign->now))) {
            /* Never commit an effect whose predecessor failed to queue. */
            if (kind == W_PHASE) {
                ag_unposted(campaign, w_track(i), &armor);
                ct_ending(campaign, (unsigned)i, &armor);
            }
            w_track(i)->rush = true;
            continue;
        }
        batch->row[ready++] = armor;
    }
    batch->header.count = (uint16_t)ready;
    bool ok = w_send(campaign, kind, &batch->header, sizeof(WArmor));
    for (unsigned j = 0; j < batch->header.count; j++) {
        const WArmor *a = batch->row + j;
        int i = w_find(a->key);
        if (i < 0)
            continue;
        WTrack *track = w_track(i);
        if (!ok && kind == W_PHASE && !track->terminal && ag_change(&track->armor, a)) {
            /* One urgent re-observation, not a queue of old values. */
            if (!track->charge_rush)
                track->charge_rush = track->rush = true;
            ++ws.shield_declined;
        }
        if (ok) {
            if (kind == W_PHASE) {
                track->missing_phase = 0;
                track->missing_fields = 0;
                track->timeline.at.phase = batch->header.serial;
                track->timeline.at.fields = a->fields;
                track->timeline.phase_at = campaign->now;
                track->timeline.driver_frame = a->frame;
                track->timeline.driver_at = campaign->now;
            }
            w_armor_sent(campaign, track, a, campaign->now);
        } else if (kind == W_PHASE) {
            ag_unposted(campaign, track, a);
            ct_ending(campaign, (unsigned)i, a);
        }
    }
}

static bool w_named(const Campaign *campaign, const WRef *actor_ref, WRegistry reg,
                    const uint32_t key[3]) {
    /* Require a direct, local actor identity before applying a phase change. An unresolved actor or
     * group is not an alternative. */
    return reg.local && actor_ref->definition == reg.definition && key[0] == reg.local
           && w_keep(actor_ref, campaign->read) && wr_direct(campaign, actor_ref, key);
}

static void w_sync_effects(const Campaign *campaign, WTrack *track, const WRemote *remote,
                           WRegistry reg, const uint32_t key[3], uint64_t opposite) {
    const WRef *actor_ref = &track->ref;
    const WArmor *armor = &remote->armor;
    uint64_t live;
    if (!(armor->fields & W_STATUS) || !w_membership(campaign, actor_ref, reg, &live))
        return;
    /* A status receipt attests to a real membership observation, not
       that a native one-shot has fired. Only story can attest to that
       event. Requiring its result here could block its own producer. */
    if (track->receipt.serial == remote->armoring)
        track->receipt.pending &= ~W_STATUS;
    uint64_t mask = w_bits(reg.held), wanted = armor->effects;
    uint64_t changes = (live ^ wanted) & mask & remote->steady;
    /* Only the timed part has one-shot semantics. Re-arm on
       a confirmed absence, not a missing sample or a single flicker. */
    uint64_t timed = w_bits(reg.count) & ~mask;
    track->played &= timed & ~(opposite | (remote->steady & ~wanted));
    track->played |= timed & wanted & live;
    changes |= wanted & timed & ~track->played & ~live;
    if (reg.generic) {
        /* Observe the local game first. A marker consumed by its own
           script isn't re-triggered on every heartbeat. A clear needs
           a preceding host presence in this same life. */
        if (remote->armor_before < track->bound || !(remote->latest.flags & W_ACTIVE))
            return;
        uint64_t steady = remote->steady & mask;
        /* A missing list sample, one flickering bit or a delayed packet
           isn't a new occurrence. Only a confirmed opposite edge can
           re-arm a locally consumed effect in the same lifetime. */
        track->seen_effects |= wanted & steady;
        track->settled_effects &=
            ~((opposite & mask) | (steady & (track->authored_effects ^ wanted)));
        track->authored_effects = (track->authored_effects & ~steady) | (wanted & steady);
        track->settled_effects |= steady & ~(live ^ wanted);
        changes &= track->seen_effects & ~track->settled_effects;
    }
    /* This terminal effect is a script condition after zero AP, not just a visual. Require a
     * committed defeat in this lifetime. Never clear or replay an effect the local script has
     * already consumed. */
    uint64_t ending = reg.ending;
    if (ending) {
        if (live & ending)
            track->settled_effects |= ending;
        TandemRead read = campaign->read;
        uint8_t ended;
        int32_t health;
        if (!(wanted & ending) || !(remote->latest.flags & W_DEFEAT)
            || track->bar_defeat != armor->lifetime || (track->settled_effects & ending)
            || !GET(actor_ref->data, 0x278, health) || health
            || !GET(actor_ref->actor, 0x366, ended) || !(ended & 7))
            changes &= ~ending;
    }
    if (!remote->latest.health)
        changes &= ending;
    if (!changes)
        return;
    uintptr_t session, repo;
    uint32_t mode;
    TandemRead read = campaign->read;
    if (!GET(campaign->image, AC6_SESSION_RVA, session) || !GET(session, 0x10, mode) || mode == 6
        || !GET(campaign->image, 0x4e27300, repo) || !valid(repo))
        return;
    unsigned budget = 4;
    /* A short pulse can expire before the next steady refresh.
       Consume these first, never enlarging either game-work budget. */
    for (unsigned k = 0; k < reg.count && budget; k++) {
        unsigned j = reg.held + k;
        if (j >= reg.count)
            j -= reg.count;
        uint64_t bit = UINT64_C(1) << j;
        if (!(changes & bit))
            continue;
        if (reg.generic && !ws.effect_budget) {
            ++ws.late_effects;
            break;
        }
        if (!w_named(campaign, actor_ref, reg, key)
            || !w_membership(campaign, actor_ref, reg, &live))
            break;
        /* Seeing an already present signal or entering the native
           operation consumes it. A busy service or failed read does not.
           Never guess that a declined operation had no side effects. */
        if (timed & bit)
            track->played |= bit;
        if (!((live ^ wanted) & bit))
            continue;
        /* A locally registered native producer wins even if we see its
           output before its input grant. No second play on a heartbeat.
           Only a confirmed fall can rearm this one-shot slot. */
        if ((timed & bit) && (wanted & bit) && campaign->script_output
            && campaign->script_output(campaign, reg.local, reg.list[j]))
            continue;
        --budget;
        if (reg.generic)
            --ws.effect_budget;
        bool ok = (wanted & bit) ? w_path.bestow(actor_ref->actor, reg.list[j])
                                 : w_path.clear(actor_ref->actor, reg.list[j]);
        if (ok) {
            if (reg.generic || (ending & bit))
                track->settled_effects |= bit;
            ++ws.effects;
            /* Acknowledgement is not proof of membership. Count only
               the observed result. Do not reapply a consumed marker. */
            uint64_t after;
            if (w_named(campaign, actor_ref, reg, key)
                && w_membership(campaign, actor_ref, reg, &after) && !((after ^ wanted) & bit))
                ++ws.effect_visible;
        } else
            ++ws.phase_rejects;
    }
}

static void w_armor_apply(const Campaign *campaign, unsigned i, const WLive *live) {
    WTrack *track = w_track(i);
    WRemote *remote = w_remote(i);
    const WRef *actor_ref = &track->ref;
    const WArmor *armor = &remote->armor;
    bool retry = ag_pending(campaign, track, remote);
    if (!ct_prepared(track, remote, armor->frame) || !remote->armoring
        || (!retry && remote->armoring <= track->last_armor) || armor->lifetime != track->bound_to
        || armor->lifetime != remote->latest.lifetime
        || armor->maximum != (uint32_t)live->ap.maximum
        || !w_recent(campaign->now, remote->armor_time, W_VITAL_MS)
        || remote->armor_time < track->bound)
        return;
    if ((remote->latest.flags & W_ACTIVE) && !w_playing(live))
        return;
    if (!(remote->latest.flags & (W_ACTIVE | W_DEFEAT)))
        return;
    if (retry) {
        if (w_playing(live))
            ag_deliver(campaign, track, remote, true);
        return;
    }
    uint64_t opposite = ec_consume(campaign, track, remote);
    track->last_armor = remote->armoring;
    track->receipt = (AGReceipt){.serial = remote->armoring,
                                 .revision = atomic_load(&w_revision),
                                 .fields = armor->fields,
                                 .pending = armor->fields};
    if (w_playing(live) && remote->latest.health)
        ag_deliver(campaign, track, remote, false);
    if (!(armor->fields & ~W_SHIELD))
        return;
    WRegistry reg = w_registry(campaign, armor->key);
    uint32_t key[3] = {reg.local, 0, UINT16_MAX};
    if (!w_named(campaign, actor_ref, reg, key))
        return;
    if (reg.generic) {
        if (!w_playing(live) || !w_recent(campaign->now, remote->when, W_VITAL_MS))
            return;
        ++ws.phase_checks;
        if (remote->armor_before >= track->bound && remote->constant)
            ++ws.phase_matches;
    }
    if ((reg.floors || reg.immunity) && live->ap.current) {
        WArmor local = {0};
        w_protections(campaign, actor_ref, &local);
        uint8_t stable = reg.generic ? (remote->armor_before >= track->bound ? remote->constant : 0)
                                     : armor->fields;
        if (!(local.fields & W_THRESHOLD) || track->owned_floor != local.floor)
            track->owned_floor = 0;
        /* A prior armor update may arrive on another lane after a death.
           Never add a new phase guard while trying to consume a terminal. */
        if ((remote->latest.flags & (W_DEFEAT | W_DRAINED)) && w_blocks_zero(armor->floor))
            stable &= ~W_THRESHOLD;
        if ((remote->latest.flags & (W_DEFEAT | W_DRAINED)) && armor->immune)
            stable &= ~W_PROTECTION;
        if (reg.generic && armor->floor == W_UNRESTRICTED && !track->owned_floor)
            stable &= ~W_THRESHOLD;
        if ((local.fields & stable & W_THRESHOLD) && local.floor != armor->floor
            && (!local.floor || (reg.floors & (1u << local.floor)))
            && w_keep(actor_ref, campaign->read)) {
            if (armor->floor >= W_ABS_ONE)
                w_path.floor(actor_ref->actor, (int32_t)(armor->floor - W_ABS_ONE + 1));
            else if (armor->floor >= W_RATIO_FIRST)
                w_path.ratio(actor_ref->data, w_ratios[armor->floor - W_RATIO_FIRST]);
            else
                w_path.floor(actor_ref->actor, armor->floor == W_LOCKED ? 0 : -1);
            WArmor after = {0};
            w_protections(campaign, actor_ref, &after);
            if ((after.fields & W_THRESHOLD) && after.floor == armor->floor) {
                if (reg.generic)
                    track->owned_floor = armor->floor;
                ++ws.thresholds;
            } else
                ++ws.phase_rejects;
        }
        if ((local.fields & stable & W_PROTECTION) && local.immune != armor->immune
            && w_named(campaign, actor_ref, reg, key)) {
            w_path.resist(key, armor->immune);
            if (!w_named(campaign, actor_ref, reg, key))
                return;
            w_path.invulnerable(key, armor->immune);
            WArmor after = {0};
            w_protections(campaign, actor_ref, &after);
            if ((after.fields & W_PROTECTION) && after.immune == armor->immune)
                ++ws.immunity;
            else
                ++ws.phase_rejects;
        }
    }
    /* An attempted protection change may be deliberately refused.
       Recheck the small, paired fields without repeating a setter. */
    if ((armor->fields & (W_PROTECTION | W_THRESHOLD)) && w_keep(actor_ref, campaign->read)) {
        WArmor observed = {0};
        w_protections(campaign, actor_ref, &observed);
        if ((observed.fields & W_PROTECTION) && observed.immune == armor->immune)
            track->receipt.pending &= ~W_PROTECTION;
        if ((observed.fields & W_THRESHOLD) && observed.floor == armor->floor)
            track->receipt.pending &= ~W_THRESHOLD;
    }
    w_sync_effects(campaign, track, remote, reg, key, opposite);
}

/* An armor edge can be processed before a delayed AP receipt on the same
   engine tick. Revisit a confirmed terminal status once at that receipt;
   never re-run the complete armor/protection path or originate a kill. */
static void w_concluded_effect(const Campaign *campaign, unsigned i, const WRemote *remote) {
    WTrack *track = w_track(i);
    const WArmor *armor = &remote->armor;
    if (!remote->armoring || track->last_armor != remote->armoring || armor->key != w_slots[i]
        || armor->lifetime != track->bar_defeat || armor->maximum != remote->latest.maximum
        || !(armor->fields & W_STATUS) || !w_recent(campaign->now, remote->armor_time, W_VITAL_MS))
        return;
    WRegistry reg = w_registry(campaign, armor->key);
    uint32_t key[3] = {reg.local, 0, UINT16_MAX};
    if ((armor->effects & remote->steady & reg.ending) && w_named(campaign, &track->ref, reg, key))
        w_sync_effects(campaign, track, remote, reg, key, 0);
}
#endif
