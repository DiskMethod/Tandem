#ifndef TANDEM_RESIDENCY_HANDOFF_H
#define TANDEM_RESIDENCY_HANDOFF_H

/* The unload radius is NOT a safe handoff to the local pilot. A
   single impact can move the body outside that radius on the next
   turn. Retain our request through the band and return it at the
   area's actual re-entry thresholds, subject to the peer's interest. */
static bool oz_band(ODRange range, ODGap local, ODGap other) {
    return !od_inside(range, local, false) && od_inside(range, local, true)
           && od_inside(range, other, false);
}

/* A game-created active body can cross the other pilot's area
   without ever going dormant. Pre-qualify it from live history;
   this path doesn't admit new, staged or recently replaced bodies. */
static bool oz_live_candidate(const Campaign *campaign, unsigned i, const WSlot *slot) {
    const WTrack *track = w_track(i);
    return slot->status == 4 && slot->want == 4 && !(slot->flags & 3) && track->ref.actor
           && track->ref.actor == slot->actor && track->seen == ws.sweep && track->life
           && !track->terminal && !track->inert && !track->drains && !campaign->duel
           && campaign->engine && !campaign->peer_down && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->peer_scene == campaign->scene
           && campaign->pose_sender && w_recent(campaign->now, campaign->pose_data, AL_SPAN)
           && w_recent(campaign->now, track->authority, W_AUTH_MS)
           && (campaign->host
                   ? (track->sent && track->phase == W_ACTIVE && track->applied_hp)
                   : (track->bound_to && w_remote(i)->latest.lifetime == track->bound_to
                      && (w_remote(i)->latest.flags & W_ACTIVE) && w_remote(i)->latest.health));
}

/* In AC6 zero AP can precede the final ending bit by seconds. Don't
   withdraw an EXISTING distance request while that native transition
   is running. No new radius, actor activation, AP or defeat inference.
   A changed life, retirement, timeout or loss of the pair releases it. */
static bool oz_wait_for_end(const Campaign *campaign, unsigned i, ODResident *resident,
                            const WRef *actor_ref, const WSlot *slot, const Vital *hp,
                            uint8_t ended) {
    const WTrack *track = w_track(i);
    if (!resident->radius || !resident->delivered || resident->ticket.life || resident->layer.active
        || hp->current || hp->maximum <= 0 || (ended & 0x20) || !track->life || track->terminal
        || slot->status != 4 || slot->want != 4 || slot->flags & 3 || track->seen != ws.sweep
        || track->inert || !w_same_ref(&track->ref, actor_ref)
        || !w_same_ref(&resident->r, actor_ref) || campaign->peer_down || campaign->duel
        || !w_session(campaign) || !w_anchors(campaign)
        || !od_radius_owned(campaign->read, actor_ref, resident->radius))
        return false;
    if (!campaign->host
        && (!track->bound_to || track->set_zero != track->bound_to
            || track->bar_defeat == track->bound_to))
        return false;
    if (!resident->finishing) {
        if (!w_recent(campaign->now, track->authority, W_VITAL_MS)
            || (campaign->host && (!track->sent || (!track->drains && !(track->phase & W_ACTIVE)))))
            return false;
        resident->finishing = campaign->now;
        resident->closing_life = track->life;
        if (campaign->report)
            campaign->report("oz.settle", i, track->life, campaign->host);
    }
    if (track->life != resident->closing_life
        || !w_recent(campaign->now, resident->finishing, 4200))
        return false;
    resident->seen = campaign->now;
    return true;
}
#endif
