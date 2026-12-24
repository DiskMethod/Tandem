/* Capture a physical AC6 group. Resolve a new, independent native remote
   projection on the other computer. A gesture can never manufacture an
   attack and a local hit result is never sent as an instruction. */
#include "pilot/weapons/project.h"
#include "pilot/weapons/delivery_policy.h"
#include "pilot/weapons/permit.h"
#include "pilot/pilot.h"
#include "game/launch_view.h"
#include "pilot/weapons/receipt.h"
extern void od_birth(const Campaign *, const LaunchView *, unsigned, unsigned, bool);

enum { CS_CACHE = 192, CS_SWEEP = 256, CS_CREDITS = 100, CS_NPC_FRESH = 190 };

typedef struct {
    uint64_t key, who;
    uint32_t group;
    bool seen;
} Witness;

typedef struct {
    uint64_t owner, updated;
    uint32_t group, series;
} Sequence;

typedef struct {
    CShot shot;
    uint64_t at, due, pilot, partner, revision, checked_at, combat, sender;
    uintptr_t actor, guest;
    bool deferred, waiting;
} Delivery;

/* Once an action belongs to the game's own graph it is FINISHED from
   the delivery queue's perspective. A late local observation must never
   compete with a shot, reserve a series or return to submission. */
enum { CS_PROOFS = 32 };

typedef struct {
    Delivery sent;
    uint64_t local;
    unsigned shadows;
} GraphProof;

typedef struct {
    uint64_t actor, time, target, order, revision;
    int32_t behavior, dummy, bone, xyz[3];
    int16_t front[3], hand, node, port;
    uint32_t match, observation;
    uint8_t kind, slot;
    bool component, used, held;
} Shadow;

static struct {
    uint64_t room, epoch, peer, diag, ready, credit_at, surveyed;
    uint32_t scene, tx, rx, sequence, n;
    Witness witnessed[CAP_GROUPS];
    uint32_t uncertain[CAP_GROUPS + 1]; /* 1 + group lifetime, overflow last */
    Sequence source[CAP_GROUPS], mirror[CS_CACHE];
    /* Read-only evidence for the peer's own body animation. Never mix
       these samples with shooter history or turn them into a release. */
    Witness core_view[16];
    unsigned core_samples;
    Shadow observed[CS_CACHE];
    unsigned shadows, credits, window, accepted, reused, blocked, discarded, substituted, collapsed;
    unsigned retried, recovered, unreadable;
    CRBook book;
    unsigned releases, skipped, unmatched, lost, replaced, invalid, targets, stale, checked, failed;
    unsigned conflicts, unlocked, regrouped, filtered, interrupted, postponed;
    unsigned stamped, correlated, diverged, checked_next, arrived_next, arrived_untagged;
    unsigned native_births, native_pairs, native_missing, late_pairs, unlabeled, decisions[3];
    unsigned rack_births, rack_pairs, rack_missing, proofs, proof_gaps;
    GraphProof proof[CS_PROOFS];
    uint64_t decision_at;
    unsigned waiting, reached, skipped_cut;
    bool baseline;
    Delivery queue[CS_QUEUE];
    uintptr_t manager, pool;
} state;

static bool same(const Campaign *campaign) {
    return campaign->room && state.room == campaign->room && state.epoch == campaign->epoch
           && state.peer == campaign->peer_epoch && state.scene == campaign->scene;
}

#include "pilot/combat/effect_ledger.h"

bool launch_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                    uint64_t due) {
    return launch_arrival(campaign, type, data, n, due, due);
}

bool launch_arrival(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                    uint64_t due, uint64_t combat) {
    return launch_timed(campaign, type, data, n, due, combat, 0);
}

bool launch_timed(const Campaign *campaign, uint16_t type, const void *data, size_t n, uint64_t due,
                  uint64_t combat, uint64_t sender) {
    if (type != CP_LAUNCH || !data)
        return false;
    const CSalvo *packet = data;
    if (!cs_salvo(packet, n, campaign->host, campaign->epoch))
        return false;
    if (!same(campaign)) {
        if (campaign->report)
            campaign->report("ordnance.outside", packet->count, campaign->mission, campaign->scene);
        return true;
    }
    bool active = campaign->synced && campaign->guest && campaign->self && campaign->pin
                  && state.ready && !state.baseline;
    bool stale = due < campaign->now ? campaign->now - due > 350 : due - campaign->now > 360;
    if (!state.credit_at || campaign->now - state.credit_at >= 250) {
        state.credits = CS_CREDITS;
        state.credit_at = campaign->now;
    }
    for (unsigned i = 0; i < packet->count; i++) {
        const CShot *shot = packet->v + i;
        if (shot->serial <= state.rx)
            continue;
        state.rx = shot->serial;
        if (!active) {
            ++state.filtered;
            ++state.lost;
            continue;
        }
        if (stale) {
            ++state.stale;
            continue;
        }
        if (!state.credits || state.n >= CS_QUEUE) {
            ++state.lost;
            continue;
        }
        --state.credits;
        if (campaign->host && campaign->report && shot->actor == CS_PILOT)
            campaign->report("oc.queued", shot->serial, shot->behavior, shot->slot);
        uint64_t first = due;
        if (campaign->host && !campaign->duel && !campaign->peer_down && shot->actor == CS_PILOT
            && combat >= campaign->now && combat < due && due - combat <= 155)
            first = combat;
        state.queue[state.n++] = (Delivery){.shot = *shot,
                                            .at = campaign->now,
                                            .due = due,
                                            .combat = first,
                                            .sender = sender,
                                            .actor = campaign->self->actor,
                                            .guest = campaign->guest->actor,
                                            .pilot = campaign->pin->local_handle,
                                            .partner = campaign->guest->handle,
                                            .revision = world_launch_revision()};
    }
    return true;
}

enum ShotGate { SHOT_CLOSED, SHOT_UNREAD, SHOT_READY };

static enum ShotGate shot_gate(const Campaign *campaign, uintptr_t *mgr, uintptr_t *pool) {
    TandemRead read = campaign->read;
    uintptr_t v;
    uint8_t suspended;
    if (!campaign->engine || campaign->motion_hold || !campaign->world || !campaign->linked
        || !campaign->synced || !campaign->guest || !campaign->pin || !campaign->self
        || !campaign->state || campaign->state->gate != GATE_INACTIVE
        || campaign->guest->actor == campaign->self->actor)
        return SHOT_CLOSED;
    if (!GET(campaign->image, AC6_BULLET_RVA, *mgr))
        return SHOT_UNREAD;
    if (!valid(*mgr))
        return SHOT_CLOSED;
    if (!GET(*mgr, 0, *pool))
        return SHOT_UNREAD;
    if (!valid(*pool))
        return SHOT_CLOSED;
    if (!GET(*mgr, 0xb9, suspended))
        return SHOT_UNREAD;
    if (suspended)
        return SHOT_CLOSED;
    if (!GET(*mgr, 0x20, v))
        return SHOT_UNREAD;
    if (!valid(v))
        return SHOT_CLOSED;
    if (!GET(campaign->image, AC6_CHARS_RVA, v))
        return SHOT_UNREAD;
    if (v != campaign->pin->manager)
        return SHOT_CLOSED;
    if (!GET(v, 0xa5a0, v))
        return SHOT_UNREAD;
    if (v != campaign->self->actor)
        return SHOT_CLOSED;
    if (!GET(v, 8, v))
        return SHOT_UNREAD;
    if (v != campaign->pin->local_handle)
        return SHOT_CLOSED;
    if (!GET(campaign->guest->actor, 8, v))
        return SHOT_UNREAD;
    return v == campaign->guest->handle ? SHOT_READY : SHOT_CLOSED;
}

static bool shot_ready(const Campaign *campaign, uintptr_t *mgr, uintptr_t *pool) {
    return shot_gate(campaign, mgr, pool) == SHOT_READY;
}

static bool delivery_owner(const Campaign *campaign, const Delivery *q) {
    if (q->shot.actor >= CS_NPC && campaign->projection_fence) {
        ProjectionFence f = campaign->projection_fence(campaign, q->shot.actor);
        if ((f.local && q->at <= f.local) || (f.sender && q->sender <= f.sender))
            return false;
    }
    return campaign->self && campaign->guest && campaign->pin && campaign->self->actor == q->actor
           && campaign->pin->local_handle == q->pilot && campaign->guest->actor == q->guest
           && campaign->guest->handle == q->partner && q->revision == world_launch_revision();
}

/* Never send on a missed observation. A single unreadable lookup while
   the round is STILL in its normal playout buffer may be retried on
   the next update. No extension of the original deadline, no retry of
   a submitted group, and no crossing a known pause or owner change. */
static void interrupt_queue(const Campaign *campaign, bool unread) {
    state.proof_gaps += state.proofs;
    state.proofs = 0;
    unsigned kept = 0;
    for (unsigned j = 0; j < state.n; j++) {
        Delivery item = state.queue[j];
        if (unread && !item.deferred && item.revision && campaign->now >= item.at
            && campaign->now < item.due && delivery_owner(campaign, &item)) {
            item.deferred = true;
            state.queue[kept++] = item;
            ++state.postponed;
        }
    }
    state.discarded += state.n - kept;
    state.interrupted += state.n - kept;
    state.n = kept;
}

#include "pilot/weapons/projection.inc"
#include "pilot/weapons/observe.inc"
#include "pilot/weapons/deliver.inc"

/* One physical projectile pool per attempt. A transient read gap keeps
   pending deliveries only while the last observed binding still agrees. */
static bool survey_releases(const Campaign *campaign) {
    uintptr_t mgr = 0, pool = 0;
    if (!same(campaign)) {
        if (state.n && campaign->report)
            campaign->report("ordnance.departed", state.n, state.epoch, state.scene);
        memset(&state, 0, sizeof(state));
        state.room = campaign->room;
        state.epoch = campaign->epoch;
        state.peer = campaign->peer_epoch;
        state.scene = campaign->scene;
    }
    enum ShotGate gate = shot_gate(campaign, &mgr, &pool);
    if (gate != SHOT_READY || !player_linked()) {
        bool unread = gate == SHOT_UNREAD && player_linked() && (!mgr || mgr == state.manager)
                      && (!pool || pool == state.pool);
        if (!unread) {
            cr_forget(&state.book);
            if (!state.baseline && state.ready) {
                cy_totals(campaign);
                memset(state.observed, 0, sizeof state.observed);
                state.shadows = 0;
            }
            state.baseline = true;
        }
        interrupt_queue(campaign, unread);
        return false;
    }
    bool first = !state.ready || state.manager != mgr || state.pool != pool;
    if (first) {
        cr_forget(&state.book);
        cy_reset();
        interrupt_queue(campaign, false);
        state.ready = 0;
        if (!cs_projection_code(campaign->image, campaign->read)) {
            if (!state.failed++)
                campaign->report("ordnance.build", 0, 0, 0);
            return false;
        }
        state.manager = mgr;
        state.pool = pool;
        state.ready = campaign->now;
        memset(state.witnessed, 0, sizeof(state.witnessed));
        memset(state.core_view, 0, sizeof(state.core_view));
        state.core_samples = 0;
        memset(state.uncertain, 0, sizeof(state.uncertain));
        memset(state.source, 0, sizeof(state.source));
        memset(state.mirror, 0, sizeof(state.mirror));
        memset(state.observed, 0, sizeof(state.observed));
        state.shadows = 0;
        state.n = 0;
        campaign->report("ordnance.ready", campaign->mission, campaign->epoch, campaign->host);
    }
    if (first || !state.diag || campaign->now - state.diag >= 2050)
        campaign->report("ordnance.scope", campaign->mission,
                         campaign->host ? campaign->scene : campaign->peer_scene,
                         campaign->host ? campaign->peer_scene : campaign->scene);
    /* Reconcile previous engine ticks before sampling a local NPC echo. */
    cr_tick(&state.book, campaign);
    /* An active group can linger across a pause, a lost pose stream
       or a sleeping game update. Its presence afterwards is not a new
       shot. Reuse the initial survey (no send); retain the serial
       watermarks and remember the existing physical instance keys.
       A torn list cannot retire a pending survey. One briefly missed
       preflight while the binding stays intact is not a departure. */
    if (first
        || (state.surveyed
            && (campaign->now < state.surveyed || campaign->now - state.surveyed > 340)))
        state.baseline = true;
    cy_lifetimes(campaign);
    if (scan(campaign, state.baseline)) {
        state.baseline = false;
        state.surveyed = campaign->now;
    }
    cy_late_births(campaign);

    return true;
}

/* A reliable NPC release may arrive ahead of its motion. Hold it until
   that actor's presentation clock has reached the matching source frame. */
static CutStatus delivery_cut(const Campaign *campaign, Delivery *delivery) {
    if (delivery->shot.actor < CS_NPC)
        return CUT_READY;
    if (delivery->waiting
        && (campaign->now - delivery->due >= 80 || campaign->now - delivery->at >= CS_NPC_FRESH))
        return CUT_EXPIRED;
    WorldCut cut = cs_cut(&delivery->shot);
    CutStatus clock = campaign->release_cut
                          ? campaign->release_cut(campaign, delivery->shot.actor, &cut)
                          : CUT_EXPIRED;
    if (clock == CUT_READY) {
        if (delivery->waiting) {
            delivery->waiting = false;
            ++state.reached;
        }
        return CUT_READY;
    }
    if (clock != CUT_WAIT || campaign->now < delivery->due || campaign->now - delivery->due >= 80
        || campaign->now - delivery->at >= CS_NPC_FRESH)
        return CUT_EXPIRED;
    if (!delivery->waiting)
        ++state.waiting;
    delivery->waiting = true;
    return CUT_WAIT;
}

/* Compact in place. The retained prefix enforces ordering only within
   one actor's series, leaving unrelated weapons free to make progress. */
static void deliver_releases(const Campaign *campaign) {
    unsigned kept = 0, deliveries = 0, reservations = 0;
    for (unsigned i = 0; i < state.n; i++) {
        Delivery *delivery = &state.queue[i];
        if (campaign->now < delivery->at || campaign->now - delivery->at > 560
            || (campaign->now > delivery->due
                && campaign->now - delivery->due
                       > (delivery->deferred ? DELIVERY_RETRY_MS : 340u))) {
            ++state.discarded;
            continue;
        }
        if (!delivery_owner(campaign, delivery)) {
            ++state.discarded;
            ++state.interrupted;
            continue;
        }
        bool early = campaign->now < delivery->due;
        bool expedite = campaign->host && !campaign->duel && !campaign->peer_down
                        && delivery->shot.actor == CS_PILOT;
        bool ready =
            !early
            || (expedite && delivery->combat && delivery->combat <= campaign->now
                && delivery->combat >= delivery->at && delivery->due - delivery->combat <= 155);
        /* A late retry, or even a second packet with a shorter clock
           estimate, must not overtake a pending member of this series.
           Distinct weapons and all NPC and visual queues are independent. */
        for (unsigned j = 0; ready && j < kept; j++)
            if (state.queue[j].shot.series == delivery->shot.series
                && state.queue[j].shot.actor == delivery->shot.actor)
                ready = false;
        if (!ready) {
            state.queue[kept++] = *delivery;
            continue;
        }
        if (deliveries >= 32) {
            state.queue[kept++] = *delivery;
            continue;
        }
        if (delivery->checked_at && campaign->now <= delivery->checked_at) {
            state.queue[kept++] = *delivery;
            continue;
        }

        CutStatus cut = delivery_cut(campaign, delivery);
        if (cut != CUT_READY) {
            if (cut == CUT_WAIT)
                state.queue[kept++] = *delivery;
            else {
                ++state.skipped_cut;
                ++state.discarded;
            }
            continue;
        }
        ++deliveries;
        unsigned phase = delivery->shot.actor == CS_PILOT && !campaign->host
                             ? receive_one(campaign, &delivery->shot)
                             : receive_due(campaign, &delivery->shot, delivery);

        enum DeliveryDecision decision =
            delivery_decision(phase, early, early ? 0 : campaign->now - delivery->due);
        if (decision == DELIVERY_ORIGINAL_TIME) {
            delivery->combat = delivery->due;
            state.queue[kept++] = *delivery;
            continue;
        }

        if (decision == DELIVERY_OBSERVE) {
            if (++reservations <= 32)
                --deliveries;
            if (!delivery->checked_at) {
                ++state.checked_next;
                if (!delivery->shot.order)
                    ++state.unlabeled;
            }
            delivery->checked_at = campaign->now;
            state.queue[kept++] = *delivery;
            continue;
        }

        if (decision == DELIVERY_COMPLETE)
            continue;
        if (decision == DELIVERY_RETRY) {
            state.queue[kept++] = *delivery;
            continue;
        }
        if ((++state.blocked & 31u) == 1)
            campaign->report("ordnance.decline", phase, delivery->shot.actor == CS_PILOT,
                             delivery->shot.slot);
    }
    state.n = kept;
}

static void report_releases(const Campaign *campaign) {
    if (!state.diag || campaign->now - state.diag >= 2050) {
        cy_totals(campaign);
        if (state.waiting || state.skipped_cut)
            campaign->report("clock.release", state.waiting, state.reached, state.skipped_cut);
        if (state.stamped || state.checked_next) {
            campaign->report("ol.releases", state.stamped, state.correlated, state.diverged);
            campaign->report("ol.scans", state.checked_next, state.arrived_next, state.late_pairs);
            if (state.unlabeled)
                campaign->report("ol.unlabeled", state.unlabeled, state.arrived_untagged,
                                 campaign->mission);
        }
        if (state.native_pairs || state.native_missing || state.native_births) {
            campaign->report("ol.core", state.native_births, state.native_pairs,
                             state.native_missing);
        }
        if (state.rack_pairs || state.rack_missing || state.rack_births)
            campaign->report("ol.volley", state.rack_births, state.rack_pairs, state.rack_missing);
        if (state.proof_gaps) {
            campaign->report("ol.watch-gap", state.proof_gaps, state.proofs, campaign->mission);
            state.proof_gaps = 0;
        }
        campaign->report("ordnance.sent", state.releases, state.unmatched, state.skipped);
        const CRBook *b = &state.book;
        campaign->report("ordnance.mirror", state.checked, state.accepted, b->confirmed);
        campaign->report("ordnance.arrival", b->late, b->rounds, b->live);
        campaign->report("ordnance.unseen", b->unseen, b->invalid, b->overlap + b->full);
        campaign->report("ordnance.intent", b->locked, b->owner, b->other);
        campaign->report("ordnance.capture", state.retried, state.recovered, state.unreadable);
        campaign->report("ordnance.reuse", state.reused, b->retained, b->overflow);
        campaign->report("ordnance.match", state.targets, state.substituted, state.collapsed);
        campaign->report("ordnance.focus", state.conflicts, state.unlocked, state.regrouped);
        campaign->report("ordnance.lost", state.blocked, state.discarded, state.lost + state.stale);
        if (state.filtered || state.interrupted || state.postponed)
            campaign->report("ordnance.gates", state.filtered, state.interrupted, state.postponed);
        state.diag = campaign->now;
    }
}

void launch_tick(const Campaign *campaign) {
    if (!survey_releases(campaign))
        return;
    deliver_releases(campaign);
    report_releases(campaign);
}
