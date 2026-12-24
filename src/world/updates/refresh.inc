/* Bound idle work and decide when full rediscovery is required. */
/* Optimization for a repeated, already-bound observation. No game call
   follows this read. Moving, newly visible, firing or hurt bodies always
   take the complete rediscovery path below before any mutation. */
static bool w_stationary(const Campaign *campaign, WTrack *track, const WRemote *remote) {
    const WFrame *frame = &remote->latest;
    if (track->local_end || !track->last_frame || track->bound_to != frame->lifetime
        || !track->verified || track->choreography.waiting
        || w_recent(campaign->now, track->guided, 280) || (frame->flags & W_ACS_HELD)
        || track->reaction.held || track->reaction.waiting
        || (track->tune_at && !w_recent(campaign->now, track->tune_at, 370))
        || !(frame->flags & W_ACTIVE) || !remote->before || frame->body_epoch > track->body_received
        || w_focus_due(campaign, track, frame)
        || memcmp(remote->previous.point, frame->point, sizeof(frame->point))
        || memcmp(remote->previous.rotation, frame->rotation, sizeof(frame->rotation)))
        return false;
    for (unsigned j = 0; j < W_MOUNTS; j++)
        if (frame->arms[j].entries > track->part_received[j])
            return false;
    WLive live;
    if (!w_live(campaign, &track->ref, &live) || !w_playing(&live)
        || frame->maximum != (uint32_t)live.ap.maximum || frame->base != (uint32_t)live.ap.base
        || frame->health != (uint32_t)live.ap.current || frame->placement != live.spawn)
        return false;
    double dot = 0, gap = 0;
    for (unsigned j = 0; j < 4; j++) {
        dot += live.q[j] * frame->rotation[j] / 32767.;
        if (j < 3) {
            double d = campaign->center[j] + frame->point[j] * .001 - live.pos[j];
            gap += d * d;
        }
    }
    if (!(gap <= .16 * .16 && fabs(dot) >= .99987))
        return false;
    wl_local(campaign, (unsigned)(w_catalog_index(track)), &live);
    wt_position(campaign, track, &live);
    return true;
}

/* Record *observed* AP after the local game's setter, not just a network
   receive. Before-motion error is cell-relative and contains no position. */
static void w_receipt(const Campaign *campaign, unsigned i, const WLive *live,
                      const WRemote *remote) {
    const WFrame *frame = &remote->latest;
    WTrack *track = w_track(i);
    ws.checks++;
    if (ws.cleanup.team)
        w_cleanup_sample(i, frame, (uint32_t)live->ap.current);
    if (!live->ap.current)
        wm_departed(campaign, i, frame);
    if ((uint32_t)live->ap.current != frame->health) {
        ws.unequal++;
        bool early = !live->ap.current && frame->health;
        if (campaign->report
            && (track->mismatch_life != frame->lifetime || track->mismatch_zero != early
                || !w_recent(campaign->now, track->mismatch_at, 2500))) {
            track->mismatch_at = campaign->now;
            track->mismatch_life = frame->lifetime;
            track->mismatch_zero = early;
            campaign->report("npc.ap-gap", i, live->ap.current, frame->health);
            campaign->report("npc.ap-owner", i, frame->lifetime, live->ended);
        }
    } else if (track->mismatch_life) {
        if (campaign->report && track->mismatch_life == frame->lifetime)
            campaign->report("npc.ap-agreed", i, frame->lifetime, frame->health);
        track->mismatch_life = 0;
        track->mismatch_at = 0;
        track->mismatch_zero = false;
    }
    bool concluded = !frame->health && !live->ap.current && (live->ended & 7)
                     && (frame->flags & W_DEFEAT) && !(frame->flags & W_HIDDEN);
    ct_land(campaign, i, remote, live);
    wl_observe(campaign, i, frame, w_playing(live) && live->spawn == frame->placement, concluded);
    bool terminal = concluded && track->bar_defeat != frame->lifetime;
    if (concluded) {
        unsigned revision = atomic_load(&w_revision);
        if (terminal || track->proof_revision != revision) {
            track->proof_at = campaign->now;
            track->proof_revision = revision;
        }
    }
    if (terminal) {
        if (track->terminal_due)
            ++ws.recovered;
        track->local_end = 0; /* confirmed ending now has its own stronger fence */
        ws.verified_dead++;
        track->bar_defeat = track->dead_handled = frame->lifetime;
        track->terminal_due = 0;
        w_log_end(campaign, i, frame->lifetime, false);
        if (campaign->report && (frame->flags & W_WITHDRAWN))
            campaign->report("world.exit-applied", i, frame->lifetime,
                             track->set_zero == frame->lifetime);
        w_concluded_effect(campaign, i, remote);
    }
    if (campaign->report && w_bar(i)
        && (!w_recent(campaign->now, track->bar_at, 1700) || terminal)) {
        double d = 0;
        for (unsigned j = 0; j < 3; j++) {
            double x = (live->pos[j] - campaign->center[j]) * 1000. - frame->point[j];
            d += x * x;
        }
        campaign->report("npc.bar-ap", i, live->ap.current, frame->health);
        campaign->report("npc.bar-motion", i, (int64_t)sqrt(d),
                         (int64_t)(campaign->now - w_motion_at(remote)));
        track->bar_at = campaign->now;
    }
}

static bool w_due(const Campaign *campaign, const WTrack *track, const WRemote *remote) {
    return track->terminal_due && track->terminal_due <= campaign->now
           && (remote->latest.flags & W_DEFEAT) && !(remote->latest.flags & W_HIDDEN)
           && remote->latest.lifetime == track->bound_to
           && remote->latest.lifetime != track->bar_defeat
           && w_recent(campaign->now, remote->when, W_VITAL_MS);
}

static void w_delay(const Campaign *campaign, WTrack *track, const WFrame *frame) {
    if (!(frame->flags & W_DEFEAT) || (frame->flags & W_HIDDEN)
        || track->bar_defeat == frame->lifetime)
        return;
    if (!track->terminal_due)
        ++ws.delayed;
    track->terminal_due = campaign->now + 72;
}

static void w_live_authority(const Campaign *campaign, unsigned i, const WRemote *remote) {
    WTrack *track = w_track(i);
    uint64_t at = w_motion_at(remote);
    track->authority = at >= track->bound ? at : 0;
    wc_offer(i, w_recent(campaign->now, track->authority, W_AUTH_MS) ? track->ref.handle : 0);
}

#include "world/movement/reproject.h"
