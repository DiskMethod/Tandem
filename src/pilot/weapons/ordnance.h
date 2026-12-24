#ifndef TANDEM_STATION_ORDNANCE_H
#define TANDEM_STATION_ORDNANCE_H

/* This runs only on real observations, after full receiving-side
   permit and geometry checks. A successful shadow spends one observed
   local birth INSTEAD of asking for another projection. A command
   receipt by itself is never a shot. Do not mutate a projectile, mark
   a collision, suppress damage, or borrow a different actor's release. */
enum CSPrediction { CS_ABSENT, CS_PREDICTED, CS_CONFLICT, CS_DIFFERENT_RAY };

/* The core is driven by the body action, not by one of the four gun
   counters. An order is correlation evidence only, not an instruction. */
static unsigned cy_lane(const CShot *shot) {
    return td_core_action(shot->behavior) ? CS_NO_MOUNT : shot->slot;
}

enum { CY_SOURCE = 1, CY_BIRTH, CY_MATCH, CY_UNSEEN, CY_REPLICA };

/* Read-only rejection evidence collected only at the final diagnostic
   deadline. Each bit records a possible reason for a distinct shadow;
   no single reason (or a missing log) is asserted to be the cause.
   Bit 0: matching attack family. 1: spent. 2: stale generation/time.
   3: different release. 4: different body occurrence. 5: other mount.
   6: unlocked/changed target without an order. 7: displaced origin.
   Bit 8: valid action stamp on host; 9: this body is still playing it. */
static unsigned cy_missing(const Campaign *campaign, const CShot *shot) {
    uint64_t revision = world_launch_revision();
    unsigned mask = shot->order ? 256u : 0;
    if (shot->order
        && world_launch_order(campaign, shot->actor, cy_lane(shot), false) == shot->order)
        mask |= 512u;
    for (unsigned j = 0; j < CS_CACHE; j++) {
        const Shadow *p = &state.observed[j];
        if (p->actor != shot->actor || p->behavior != shot->behavior)
            continue;
        mask |= 1u;
        if (p->used) {
            mask |= 2u;
            continue;
        }
        if (p->revision != revision || campaign->now < p->time
            || campaign->now - p->time > CS_NPC_FRESH) {
            mask |= 4u;
            continue;
        }
        if (p->dummy != shot->dummy || p->match != shot->match) {
            mask |= 8u;
            continue;
        }
        if (p->order && shot->order && p->order != shot->order)
            mask |= 16u;
        if (p->slot != shot->slot || p->hand != shot->hand || p->node != shot->node
            || p->port != shot->port)
            mask |= 32u;
        if ((!p->order || !shot->order)
            && (p->target != shot->target || p->kind != shot->target_kind || p->bone != shot->bone
                || p->component != !!(shot->flags & CS_OFFSET)))
            mask |= 64u;
        double d = 0;
        for (unsigned k = 0; k < 3; k++) {
            double gap = (double)p->xyz[k] - shot->origin[k] - shot->muzzle[k];
            d += gap * gap;
        }
        if (d > 52000. * 52000.)
            mask |= 128u;
    }
    return mask;
}

static void cy_trace(const Campaign *campaign, const CShot *shot, unsigned kind, unsigned late) {
    if (!campaign->report)
        return;
    if (!state.decision_at || campaign->now < state.decision_at
        || campaign->now - state.decision_at >= 250) {
        state.decision_at = campaign->now;
        memset(state.decisions, 0, sizeof state.decisions);
    }
    /* A seven-stage rack can have fourteen records on the wing. Keep
       a separate allowance for an overlapping core and ordinary shots. */
    unsigned family = td_core_action(shot->behavior) ? 1u : td_volley(shot->behavior) ? 2u : 0u;
    if (state.decisions[family] >= (family == 2 ? 16u : 8u))
        return;
    ++state.decisions[family];
    uint32_t serial = kind == CY_BIRTH ? 0 : shot->serial;
    /* A familiar number on a different emitter is NOT graph authority.
       If that release instead takes the regular projection path, keep
       the full pair key to distinguish them in diagnostics. */
    unsigned code = family == 2 ? kind + 5 : family == 1 && kind == CY_REPLICA ? 11 : kind;
    campaign->report(
        "ol.owner", ((int64_t)serial << 16) | (code << 12) | (late > 4095 ? 4095 : late),
        shot->behavior,
        ((int64_t)(uint32_t)shot->actor << 16) | (shot->slot << 8) | shot->target_kind);
    if (family) {
        campaign->report("ol.entry", serial, (uint32_t)(shot->order >> 32), (uint32_t)shot->order);
        campaign->report("ol.emitter", serial, (uint32_t)shot->actor,
                         (uint32_t)(shot->actor >> 32));
        if (kind == CY_UNSEEN)
            campaign->report("ol.no-match", serial, cy_missing(campaign, shot), late);
    }
}

static bool cy_identity(const Shadow *p, const CShot *shot) {
    return p->target == shot->target && p->kind == shot->target_kind && p->slot == shot->slot
           && p->hand == shot->hand && p->node == shot->node && p->port == shot->port
           && p->bone == shot->bone && p->component == !!(shot->flags & CS_OFFSET);
}

static enum CSPrediction cy_predict(const CShot *shot, uint64_t now, bool core, bool graph) {
    if (shot->actor == CS_PILOT)
        return CS_ABSENT;
    Shadow *best = NULL, *conflict = NULL;
    unsigned score = 0;
    uint64_t revision = world_launch_revision();
    for (unsigned j = 0; j < CS_CACHE; j++) {
        Shadow *p = &state.observed[j];
        if (p->used || p->actor != shot->actor || p->behavior != shot->behavior
            || p->dummy != shot->dummy || p->match != shot->match || p->revision != revision
            || now < p->time || now - p->time > CS_NPC_FRESH)
            continue;
        double d = 0, cosine = 0;
        for (unsigned i = 0; i < 3; i++) {
            double error = (double)p->xyz[i] - shot->origin[i] - shot->muzzle[i];
            d += error * error;
            cosine += shot->front[i] * (double)p->front[i];
        }
        if (d > 52000. * 52000.)
            continue;
        bool parallel = cosine >= .92 * 32767. * 32767.;
        bool both = shot->order && p->order && shot->slot == p->slot;
        /* The slotless body label can corroborate an observed shot,
           not rule it out. Unrelated body motion can change while a
           group persists. Mount orders are independent lifetimes. */
        if (both && shot->order != p->order && (shot->slot < 4 || core))
            continue;
        bool stamp = both && shot->order == p->order && revision
                     && (shot->slot < 4 || shot->slot == CS_NO_MOUNT || core)
                     && ((shot->target && shot->target_kind && shot->target_kind < CS_FREE)
                         || shot->target_kind == CS_GROUND || core);
        /* The origin of a self-field is the AC itself. A ground target
           becoming a pilot lock cannot create another physical event.
           Retain the release identity (including behavior and dummy) and
           spend a native birth once. Missing agreement is observable. */
        if (core) {
            if (!both && !cy_identity(p, shot))
                continue;
            if (p->slot != shot->slot || p->node != shot->node || p->hand != shot->hand
                || p->port != shot->port)
                continue;
            unsigned rank = stamp ? (parallel ? 3u : 2u) : 1u;
            if (!best || rank > score || (rank == score && p->time < best->time)) {
                best = p;
                score = rank;
            }
            continue;
        }
        /* Two still-locked games can independently aim at different
           positions of the same moving pilot. Label the disagreement;
           a second round cannot correct the angle of the first. */
        if (!parallel && !stamp)
            continue;
        if (cy_identity(p, shot)) {
            unsigned rank = stamp ? (parallel ? 3u : 2u) : 1u;
            if (!best || rank > score || (rank == score && p->time < best->time)) {
                best = p;
                score = rank;
            }
        } else if (parallel && !p->held && (!conflict || p->time < conflict->time))
            conflict = p;
    }
    if (best) {
        best->used = true;
        if (best->observation)
            cy_twin(best->observation, shot);
        if (score >= 2)
            ++state.correlated;
        return score == 2 ? CS_DIFFERENT_RAY : CS_PREDICTED;
    }
    /* Hold a conflicting lock only once. It stays unclaimed so the
       matching receipt can still use it. */
    if (conflict && !graph) {
        conflict->held = true;
        return CS_CONFLICT;
    }
    return CS_ABSENT;
}

static inline enum CSPrediction predicted(const CShot *shot, uint64_t now) {
    return cy_predict(shot, now, false, false);
}

/* A bounded reservation, not a deferred *second* submission. Deadlines
   are absolute from the original playout cut, not the last scan. Thus a
   burst cannot accumulate a frame of delay for each successive release.
   An unlabeled source can still have a confirmed local actuator.
   Without either an actuator or a matching order there is no reason to
   delay an ordinary launch. An explicitly superseded mount needs no grace. */
enum { CS_BIRTH_GRACE = 36, CS_CORE_PROOF = 115 };

static inline bool cy_check(const Campaign *campaign, const CShot *shot, const Delivery *d,
                            bool core) {
    if (!d || shot != &d->shot || d->deferred || !d->revision || campaign->host
        || shot->actor < CS_NPC || campaign->now < d->due || campaign->now < d->at
        || campaign->now - d->at >= CS_NPC_FRESH || d->revision != world_launch_revision())
        return false;
    uint64_t age = campaign->now - d->due;
    if (core)
        return age < CS_CORE_PROOF;
    if (age >= CS_BIRTH_GRACE || (!d->checked_at && age > 19))
        return false;
    uint64_t active = world_launch_order(campaign, shot->actor, cy_lane(shot), false);
    return active && (!shot->order || active == shot->order);
}

static void cy_matched(const Campaign *campaign, const CShot *shot, enum CSPrediction prior,
                       unsigned late, bool graph, bool waited) {
    if (prior == CS_DIFFERENT_RAY) {
        ++state.diverged;
        if (campaign->report && (state.diverged & 15u) == 1)
            campaign->report("ol.ray", shot->serial, shot->slot, shot->order >> 32);
    }
    if (waited) {
        ++state.arrived_next;
        if (!shot->order)
            ++state.arrived_untagged;
        if (late >= 30)
            ++state.late_pairs;
    }
    if (graph) {
        if (td_core_action(shot->behavior))
            ++state.native_pairs;
        else
            ++state.rack_pairs;
        cy_trace(campaign, shot, CY_MATCH, late);
    }
    world_trace_aim(campaign, shot->actor, shot->serial, WA_LOCAL, shot->target_kind,
                    shot->target == CS_PILOT     ? campaign->guest->handle
                    : shot->target == CS_PARTNER ? campaign->pin->local_handle
                                                 : 0);
    ++state.collapsed;
}

static void cy_unseen(const Campaign *campaign, const CShot *shot, unsigned late) {
    if (td_core_action(shot->behavior))
        ++state.native_missing;
    else
        ++state.rack_missing;
    cy_trace(campaign, shot, CY_UNSEEN, late);
}

static void cy_observe_later(const Delivery *d, uint64_t local) {
    if (state.proofs >= CS_PROOFS) {
        ++state.proof_gaps;
        return;
    }
    state.proof[state.proofs++] =
        (GraphProof){.sent = *d, .local = local, .shadows = state.shadows};
    ++state.checked_next;
    if (!d->shot.order)
        ++state.unlabeled;
}

/* The prior permit, chamber, graph and release cut have already been
   checked. Here we can only match an independently admitted local birth.
   No new shots, no reads of a now-stowed bank, no gameplay retries, no
   request for a new world frame. A missing owner is a gap, not a miss. */
static void cy_late_births(const Campaign *campaign) {
    unsigned kept = 0;
    for (unsigned i = 0; i < state.proofs; i++) {
        GraphProof *p = state.proof + i;
        const Delivery *d = &p->sent;
        const CShot *shot = &d->shot;
        if (campaign->host || state.baseline || campaign->now < d->due || campaign->now < d->at
            || campaign->now - d->at >= CS_NPC_FRESH || !delivery_owner(campaign, d)) {
            ++state.proof_gaps;
            continue;
        }
        unsigned age = (unsigned)(campaign->now - d->due);
        if (p->shadows != state.shadows || age >= CS_CORE_PROOF) {
            if (world_handle(campaign, shot->actor) != p->local) {
                ++state.proof_gaps;
                continue;
            }
            if (p->shadows != state.shadows) {
                p->shadows = state.shadows;
                enum CSPrediction match =
                    cy_predict(shot, campaign->now, td_core_action(shot->behavior), true);
                if (match == CS_PREDICTED || match == CS_DIFFERENT_RAY) {
                    cy_matched(campaign, shot, match, age, true, true);
                    continue;
                }
            }
            if (age >= CS_CORE_PROOF) {
                cy_unseen(campaign, shot, age);
                continue;
            }
        }
        if (kept != i)
            state.proof[kept] = *p;
        ++kept;
    }
    state.proofs = kept;
}
#endif
