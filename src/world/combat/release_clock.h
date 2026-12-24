#ifndef TANDEM_WORLD_RELEASE_CLOCK
#define TANDEM_WORLD_RELEASE_CLOCK

bool world_step_current(const Campaign *campaign, const WorldStep *step) {
    if (!campaign || !step || campaign->host || !campaign->engine || !campaign->synced
        || !w_session(campaign) || campaign->motion_hold || !wl_same(campaign)
        || ws.now != campaign->now || !step->ap || step->placement >= W_MAX
        || !ct_ready(campaign, step->placement, step->life, step->frame))
        return false;
    unsigned i = step->placement;
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const WTimeline *v = &track->timeline;
    WLive live;
    return track->life == step->incarnation && v->at.frame == step->frame && v->at.ap == step->ap
           && remote->latest.health == step->ap && remote->latest.maximum == step->maximum
           && remote->frame == track->last_frame && step->phase == ct_phase(track)
           && step->fields == (step->phase ? track->receipt.fields : 0)
           && (!remote->armoring || remote->armor.lifetime != step->life
               || step->phase >= remote->armoring)
           && w_recent(campaign->now, v->sample, W_POSE_MS) && w_current(campaign, i, &live)
           && w_playing(&live) && live.spawn == v->spawn && live.ap.current == (int32_t)step->ap
           && live.ap.maximum == (int32_t)step->maximum && w_keep(&track->ref, campaign->read);
}

/* Only physical NPC births take this route. Pilot weapons keep their
   separate host hit clock. A floor is NOT a command to play a weapon.
   The local weapon relation, live owner and birth checks still apply. */
CutStatus world_release_cut(const Campaign *campaign, uint64_t source, WorldCut *cut) {
    if (!cut || !campaign || !campaign->engine || !w_session(campaign) || !source
        || campaign->motion_hold || (campaign->down && campaign->peer_down))
        return CUT_EXPIRED;
    int i = w_participant(campaign, source, false);
    if (i < 0)
        return campaign->host ? CUT_EXPIRED : CUT_WAIT;
    WTrack *track = w_track(i);
    WTimeline *v = &track->timeline;
    uint32_t life = campaign->host ? track->life : track->bound_to;
    if (!life || track->terminal || track->inert || w_staged_member(campaign->staged, (unsigned)i))
        return CUT_EXPIRED;
    if (campaign->host) {
        *cut = (WorldCut){0};
        if (ct_live(campaign, (unsigned)i, life))
            cut->frame = v->at.frame;
        else if (ws.serial != UINT32_MAX) {
            /* First sighting, changed state, or refusal: require the
               next real full sample, never the previous permission. */
            cut->frame = ws.serial + 1;
            track->rush = true;
        }
        if (!cut->frame)
            return CUT_EXPIRED;
        if (w_recent(campaign->now, track->missing_phase, W_POSE_MS)) {
            cut->phase = ws.serial + 1;
            cut->fields = track->missing_fields;
        } else if (ct_owned(track, life) && w_recent(campaign->now, v->phase_at, W_POSE_MS)) {
            cut->phase = v->at.phase;
            cut->fields = v->at.fields;
        }
        /* A lost motion packet needn't cost the first shot. A fresh
           observation, not an old frame retransmission, can cover it. */
        if (!w_recent(campaign->now, v->sample, 2 * W_PERIOD))
            track->rush = true;
        return CUT_READY;
    }
    if (!cut->frame || cut->frame <= track->resume_floor || life == track->dead_handled
        || !world_phase_shape(cut->phase, cut->fields)) {
        ++ws.timing.old;
        return CUT_EXPIRED;
    }
    if (!ct_ready(campaign, (unsigned)i, life, cut->frame)
        || !world_phase_covers(ct_phase(track), track->receipt.fields, cut->phase, cut->fields)) {
        ++ws.timing.held;
        v->waited = campaign->now;
        v->waiting_for = cut->frame;
        WLEntity *entity = wl_at((unsigned)i);
        if (entity)
            entity->urgent = campaign->now;
        return CUT_WAIT;
    }
    return CUT_READY;
}
#endif
