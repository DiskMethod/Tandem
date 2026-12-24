/* One local simulation step. The local track and received history stay
   paired for the step, but a game call can invalidate the live body. */
typedef struct {
    const Campaign *campaign;
    unsigned index;
    WTrack *track;
    WRemote *remote;
    bool fresh_frame, pose_recent, impact_due;
    WLive live;
} ActorStep;

/* A withdrawal, a returned body or a capacity mismatch may consume this
   update without ever reaching the motion and attack paths. */
static bool w_prepare_local_body(ActorStep *step) {
    const Campaign *campaign = step->campaign;
    unsigned i = step->index;
    WTrack *track = step->track;
    WRemote *remote = step->remote;
    const WFrame *frame = &remote->latest;
    WLive *live = &step->live;
    const bool fresh_frame = step->fresh_frame;
    if (!w_current(campaign, i, live)) {
        steer_retire(i);
        ws.refused++;
        return false;
    }
    if (track->local_end && w_playing(live)) {
        /* The native actor came back under the same handle. Only the
           next independently verified census may name a new body. */
        md_yield(i);
        steer_retire(i);
        w_bias_drop(i);
        return false;
    }
    if (frame->flags & W_WITHDRAWN) {
        wc_offer(i, 0);
        steer_retire(i);
        enum WXOutcome disposition = wx_local(campaign, i, frame, live);
        if (disposition == WX_SKIP)
            return false;
        if (disposition == WX_OBSERVED) {
            track->last_frame = remote->frame;
            w_receipt(campaign, i, live, remote);
            return false;
        }
    }
    /* Retain lifetime/placement evidence for script observations. An
       update for a loaded but disabled body does not authorize a wake,
       health adjustment, pose, targeting, effects or a reaction. */
    track->inert = frame->health && live->ap.current > 0 && !(live->ended & 0x27)
                   && w_dormant(campaign, &track->ref, i);
    if (track->inert || !w_playing(live) || w_staged_member(campaign->staged, i))
        steer_retire(i);
    if (!track->inert && !(frame->flags & W_WITHDRAWN))
        w_tune(campaign, i, live);
    if (frame->base != (uint32_t)live->ap.base) {
        ws.refused++;
        return false;
    }
    if (frame->maximum != (uint32_t)live->ap.maximum) {
        /* Locally hidden NPCs are not calibrated until they actually
           enter play. Don't deadlock on a scaled host maximum. Only the
           ordinary two-observation wake may run before that re-check. */
        if (!track->inert && fresh_frame && campaign->difficulty && w_rating[i]
            && (frame->flags & W_ACTIVE) && (live->spawn & 1) && live->ap.maximum == live->ap.base
            && frame->maximum == (uint32_t)w_capacity(campaign->difficulty, live->ap.base))
            (void)w_placement(campaign, i, remote, live);
        else
            ++ws.refused;
        return false;
    }
    return true;
}

/* A sender lifetime is independent of the address and handle on this
   machine. Retire permissions and one-shot state before changing owners. */
static bool w_accept_lifetime(ActorStep *step) {
    const Campaign *campaign = step->campaign;
    unsigned i = step->index;
    WTrack *track = step->track;
    WRemote *remote = step->remote;
    const WFrame *frame = &remote->latest;
    WLive *live = &step->live;
    const bool fresh_frame = step->fresh_frame;
    if (track->bound_to && track->bound_to != frame->lifetime) {
        charge_forget(i);
        /* The local object can survive a source-side respawn. Retire
           the old drive before any consumer considers this new body,
           even when the ordinary local binder still likes its address. */
        int seat = or_seat(od.map, i);
        if (seat >= 0 && od.mission == campaign->mission) {
            ODDock *dock = od.slot + seat;
            atomic_store(&dock->serial, 0);
            atomic_store(&dock->engaged, 0);
            atomic_store(&dock->moving, false);
            dock->qualify = 0;
        }
        /* Wait for stock respawn. A new sender lifetime is never allowed to
           take over a local incarnation that was already terminal. */
        if (!live->ap.current || (live->ended & 0x27) || remote->series < 2
            || frame->lifetime < track->bound_to
            || (track->dead_handled == track->bound_to
                && (!w_playing(live) || !(frame->flags & W_ACTIVE))))
            return false;
        memset(track->part_received, 0, sizeof(track->part_received));
        track->resume_floor = 0;
        track->projected = (ProjectionFence){0};
        memset(track->trigger, 0, sizeof(track->trigger));
        track->of_mark = (OFMark){0};
        track->graph_floor = 0;
        track->choreography = (WBodyCheck){0};
        track->graph_seen = 0;
        track->body_received = 0;
        track->last_target = 0;
        track->last_armor = 0;
        track->played = 0;
        track->shield = (AGTicket){0};
        track->receipt = (AGReceipt){0};
        track->checked_focus = track->focus_key = track->diverged = track->sought = 0;
        w_bias_drop(i);
        steer_retire(i);
        track->seen_effects = track->settled_effects = track->authored_effects = 0;
        track->reaction = (WReaction){0};
        track->owned_floor = 0;
        track->terminal_due = 0;
        track->authority = track->fall_at = track->fall_diag = 0;
        track->set_zero = 0;
    }
    track->bound_to = frame->lifetime;
    if (track->descent.at && (frame->flags & W_ACTIVE) && w_playing(live))
        track->descent = (WEndTrace){0};
    if (fresh_frame && !track->inert) {
        WLEntity *entity = wl_at(i);
        if (entity)
            entity->paired = frame->lifetime;
    }
    if (track->inert) {
        if (fresh_frame)
            track->last_frame = remote->frame;
        charge_forget(i);
        track->authority = 0;
        wc_offer(i, 0);
        ++ws.observed_idle;
        return false;
    }
    return true;
}

/* Commit placement and AP once per full update. A terminal pose may
   continue to animate after the last action has already been consumed. */
static bool w_apply_full_row(ActorStep *step) {
    const Campaign *campaign = step->campaign;
    unsigned i = step->index;
    WTrack *track = step->track;
    WRemote *remote = step->remote;
    const WFrame *frame = &remote->latest;
    WLive *live = &step->live;
    bool transit = al_ordinary(or_map(campaign->mission), i)
                   && !w_staged_member(campaign->staged, i)
                   && wc_in_transit(campaign, i, live, frame);
    track->last_frame = remote->frame;
    if (!transit)
        wc_offer(i, 0);
    if (!w_placement(campaign, i, remote, live)) {
        w_delay(campaign, track, frame);
        return false;
    }
    bool alive = w_health(campaign, i, remote, live);
    if (!alive) {
        /* A local scripted floor can decline the AP request. A living
           actor still follows the host's motion. Never invent defeat
           or continue a stale owner after a local death callback. */
        if (!w_current(campaign, i, live) || frame->maximum != (uint32_t)live->ap.maximum
            || frame->base != (uint32_t)live->ap.base) {
            w_delay(campaign, track, frame);
            return false;
        }
    }
    if ((frame->flags & W_ACTIVE) && w_playing(live)) {
        track->set_zero = 0;
        track->fall_at = track->fall_diag = 0;
    }
    if ((frame->flags & (W_DRAINED | W_DEFEAT)) && !(frame->flags & W_HIDDEN) && !live->ap.current
        && frame->placement == live->spawn && track->authority >= track->bound && track->authority)
        w_end_trace(campaign, i, frame->lifetime, live, (WRow){0});
    if ((frame->flags & W_DEFEAT) && !track->fall_at)
        track->fall_at = campaign->now;
    if ((frame->flags & (W_ACTIVE | W_DEFEAT)) || (frame->flags == W_DRAINED && !live->ap.current))
        w_receipt(campaign, i, live, remote);
    w_delay(campaign, track, frame);
    if (frame->flags & (W_DRAINED | W_SETTLING)) {
        /* The AP path has finished and re-bound the actor. Do not
           replay actions, attacks, focus, stagger, or life flags. */
        w_pose(campaign, i, live, remote);
        return false;
    }
    if (!alive && (!frame->health || (live->blocked & 1)))
        return false;
    return true;
}

/* Motion can advance without a new action. Attacks, targets and stagger
   require a separate receipt that the full update was actually integrated. */
static void w_apply_motion(ActorStep *step) {
    const Campaign *campaign = step->campaign;
    unsigned i = step->index;
    WTrack *track = step->track;
    WRemote *remote = step->remote;
    const WFrame *frame = &remote->latest;
    WLive *live = &step->live;
    const bool fresh_frame = step->fresh_frame;
    const bool pose_recent = step->pose_recent;
    const bool impact_due = step->impact_due;
    wt_position(campaign, track, live);
    if (!w_playing(live) || !(frame->flags & W_ACTIVE))
        return;
    if (fresh_frame) {
        w_live_authority(campaign, i, remote);
        wt_sample(campaign, track);
    }
    if (pose_recent) {
        md_probe(campaign, i, false);
        w_pose(campaign, i, live, remote);
    }
    /* Keep placement, armor (which can unblock AP), and continuous
       motion independent. Never advance a fresh action, target, mount
       or stagger here while the attempted full row is unconfirmed. */
    if (!ct_integrated(track, remote)) {
        if (fresh_frame && remote->frame > track->resume_floor)
            ++ws.timing.unconfirmed;
        return;
    }
    if (pose_recent) {
        if (fresh_frame) {
            if (!md_owned(remote->mover) && !md_owned(track->movement.kind)
                && !od_owns(i, &track->ref))
                w_attention(campaign, i, remote);
            if (remote->mover != MOVE_STAGED && remote->mover != MOVE_ATTACHMENT)
                w_actions(campaign, i, frame);
        }
        if ((fresh_frame || impact_due) && !w_apply_reaction(campaign, i, remote))
            return;
    } else if (remote->impact.reaction)
        return;
    if (impact_due) {
        track->last_gauge = remote->gauge;
        if (w_keep(&track->ref, campaign->read)
            && w_owned(campaign->image, campaign->read, track->ref.damage,
                       track->ref.ac ? W_AC_DAMAGE : W_DAMAGE, track->ref.actor)
            && w_restore_impact(campaign, &w_path, track->ref.damage, &remote->impact))
            ++ws.gauges;
        else
            ++ws.refused;
    }
}

/* Apply one queued change only if its actor, map and lifetime still match. */
static void w_consume(const Campaign *campaign, unsigned i) {
    WRemote *remote = w_remote(i);
    WTrack *track = w_track(i);
    const WFrame *frame = &remote->latest;
    if (!remote->frame || !w_recent(campaign->now, remote->when, W_VITAL_MS) || !track->ref.actor
        || remote->when < track->bound || !wl_usable(i, remote))
        return;
    /* A previously rejected body cannot reacquire authority from the
       motion row that was pending at the time of the rejection. */
    if (track->bound_to && !track->authority && remote->frame <= track->resume_floor)
        return;
    if (frame->lifetime <= track->blocked_life && !wl_project(campaign, i, remote))
        return;
    const bool fresh_frame = remote->frame > track->last_frame || w_due(campaign, track, remote);
    const bool pose_recent = w_motion_at(remote) >= track->bound
                             && w_recent(campaign->now, w_motion_at(remote), W_POSE_MS);
    const bool impact_due =
        ct_prepared(track, remote, remote->impact.frame) && remote->gauge > track->last_gauge
        && remote->gauge > remote->reaction_edge
        && remote->impact.reaction == ((frame->flags & W_ACS_HELD) ? frame->body_epoch : 0)
        && remote->impact.lifetime == frame->lifetime && remote->impact.maximum == frame->maximum
        && w_recent(campaign->now, remote->gauge_time, W_POSE_MS);
    const bool armor_due = ag_service(campaign, track, remote);
    if (!fresh_frame && !armor_due && !impact_due && (frame->flags & (W_DRAINED | W_SETTLING))) {
        /* Playback only. Revalidate the same incarnation every local
           step. This lane never replays a death, authorization, health
           receipt, action or animation request. */
        WLive after;
        if (pose_recent && wg_draining(&remote->glide, campaign->now)
            && w_current(campaign, i, &after) && frame->maximum == (uint32_t)after.ap.maximum
            && frame->base == (uint32_t)after.ap.base) {
            uint64_t before = track->last_motion;
            w_pose(campaign, i, &after, remote);
            if (track->last_motion != before)
                ++ws.fall_steps;
        }
        return;
    }
    if (!fresh_frame && !impact_due && !armor_due && (!pose_recent || !(frame->flags & W_ACTIVE)))
        return;
    if (fresh_frame && !impact_due && !armor_due && !w_staged_member(campaign->staged, i)
        && !w_renew_ref(campaign, i, track)
        && (!w_bar(i) || w_recent(campaign->now, track->bar_at, 1700))
        && w_stationary(campaign, track, remote)) {
        track->last_frame = remote->frame;
        w_live_authority(campaign, i, remote);
        wt_sample(campaign, track);
        ct_commit(campaign, i, frame, remote->frame, w_motion_at(remote), remote->mover);
        wl_observe(campaign, i, frame, true, false);
        return;
    }

    ActorStep step = {
        .campaign = campaign,
        .index = i,
        .track = track,
        .remote = remote,
        .fresh_frame = fresh_frame,
        .pose_recent = pose_recent,
        .impact_due = impact_due,
    };
    if (!w_prepare_local_body(&step) || !w_accept_lifetime(&step))
        return;
    if (armor_due) {
        w_armor_apply(campaign, i, &step.live);
        if (!w_live(campaign, &track->ref, &step.live))
            return;
    }
    if (fresh_frame && !w_apply_full_row(&step))
        return;
    w_apply_motion(&step);
}
