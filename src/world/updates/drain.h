#ifndef TANDEM_WORLD_DRAIN_H
#define TANDEM_WORLD_DRAIN_H

/* An AP-zero comparison (EMEVD 4:2) and a completed death (4:0) can be
   many seconds apart. A falling life bar is not a death notification.
   Unlike a referred objective's separate W_OBJECTIVE lane, these are
   ordinary live actors which have already fought on both machines. */
/* Require a second host pulse, not an extra fixed delay. At 60 Hz a
   24 ms gate skipped the very next independent 16/17 ms observation.
   Never infer AP from a hit or send the first observation twice. */
enum { WD_CONFIRM = W_PERIOD, WD_RENEW = 160, WD_EXPIRE = 500 };

/* Time three distinct observations: local zero, first committed body
   row change at/after zero and first local end bit. A graph change can
   be a stagger or a fall; it is NOT evidence a flash was rendered.
   Missing rows and disappearing actors stay unknown. No orders here. */
static WRow w_end_row(const Campaign *campaign, const WTrack *track) {
    WRow r;
    uint32_t entries = 0;
    int32_t pending;
    float value;
    uint8_t pulse;
    TandemRead read = campaign->read;
    uintptr_t act;
    if (track->ref.act && GET(track->ref.modules, 0x28, act) && act == track->ref.act
        && w_row(read, act, true, 0, &r, &entries, &value, &pending, &pulse) && pending == -1
        && w_keep(&track->ref, read))
        return r;
    return (WRow){0};
}

static void w_end_trace(const Campaign *campaign, unsigned i, uint32_t life, const WLive *live,
                        WRow before) {
    WTrack *track = w_track(i);
    WEndTrace *d = &track->descent;
    if (!campaign->report || !life || live->ap.current || (live->spawn & 1) || w_proxy(i))
        return;
    if (!d->at || d->life != life) {
        *d = (WEndTrace){.at = campaign->now, .life = life, .spawn = live->spawn, .start = before};
        ws.last_zero = campaign->now;
        campaign->report("npc.end-zero", i, life, before.rows ? (int64_t)before.state : -1);
    }
    if (d->abandoned || live->spawn != d->spawn || d->last == campaign->now)
        return;
    d->last = campaign->now;
    if (!d->ended && (live->ended & 7)) {
        d->ended = true;
        campaign->report("npc.end-flag", i, life, live->ended & 7);
    }
    if (!d->moved && w_recent(campaign->now, d->at, 480)) {
        WRow next = w_end_row(campaign, track);
        if (!next.rows)
            return;
        if (!d->start.rows)
            d->start = next;
        else if (next.rows == d->start.rows && next.stamp != d->start.stamp) {
            d->moved = true;
            campaign->report("npc.end-graph", i, life, next.state);
        }
    }
}

static void w_end_observe(const Campaign *campaign) {
    /* Only on the short edge, not a second census. The existing pulse
       still records a late end flag even when no longer watching a row. */
    if (!campaign->report || !ws.units || !w_recent(campaign->now, ws.last_zero, 480))
        return;
    unsigned left = 4;
    for (unsigned j = 0; j < ws.units && left; j++) {
        unsigned i = ws.active[ws.end_cursor++ % ws.units];
        WTrack *track = w_track(i);
        WEndTrace *d = &track->descent;
        if (!d->at || d->abandoned || d->last == campaign->now || (d->moved && d->ended)
            || !w_recent(campaign->now, d->at, 480)
            || d->life != (campaign->host ? track->life : track->bound_to))
            continue;
        --left;
        WLive live;
        if (!w_live(campaign, &track->ref, &live) || live.ap.current || live.spawn != d->spawn) {
            d->abandoned = true;
            continue;
        }
        w_end_trace(campaign, i, d->life, &live, (WRow){0});
    }
}

/* Keep tracking the same local physical body during its descent.
   Never touch moving-level directors, proxy endpoints, retirement or
   old notifications whose pose was sampled before a reliable replay. */
static bool w_fall_window(const Campaign *campaign, unsigned i, const WTrack *track) {
    return !w_driven[i] && !w_proxy(i) && w_recent(campaign->now, track->authority, 18000)
           && (!track->fall_at || w_recent(campaign->now, track->fall_at, 2200))
           && (w_bar(i) || track->ref.ac || track->distance < 650. * 650.);
}

static bool w_fall_pair(const Campaign *campaign, unsigned i, const WRemote *remote,
                        const WLive *live) {
    const WTrack *track = w_track(i);
    const WFrame *frame = &remote->latest, *v = &remote->previous;
    if (campaign->host || !w_fall_window(campaign, i, track) || !w_session(campaign)
        || !w_anchors(campaign) || live->ap.current || frame->health
        || frame->placement != live->spawn || (live->spawn & 1) || (live->seat.flags & 3)
        || live->seat.want != 4 || (live->retiring & 0x40) || remote->series < 2 || !remote->before
        || remote->before >= remote->when || remote->when - remote->before > 210
        || !w_recent(campaign->now, w_motion_at(remote), 125)
        || !w_recent(campaign->now, w_prior_at(remote), 235)
        || w_prior_at(remote) >= w_motion_at(remote)
        || w_motion_at(remote) - w_prior_at(remote) > 210 || frame->lifetime != track->bound_to
        || track->authority < track->bound || frame->key != v->key || v->lifetime != frame->lifetime
        || frame->placement != v->placement || frame->base != v->base
        || frame->maximum != v->maximum || !(v->flags & (W_DRAINED | W_SETTLING))
        || track->ref.body == campaign->self->physics
        || track->ref.body == campaign->guest->physics)
        return false;
    if (frame->flags == W_DRAINED) {
        if (v->flags != W_DRAINED || track->set_zero != frame->lifetime || (live->ended & 0x27)
            || (live->blocked & 1))
            return false;
    } else if (frame->flags != (W_DEFEAT | W_SETTLING) || !(live->ended & 7)
               || track->bar_defeat != frame->lifetime || !track->fall_at
               || track->proof_revision != atomic_load(&w_revision))
        return false;
    /* Reject cross-cell jumps, discontinuous cleanup and remote spawns.
       No extrapolation, including the last sample before retirement. */
    double step2 = 0;
    for (unsigned k = 0; k < 3; k++) {
        double step = ((double)frame->point[k] - v->point[k]) * .001;
        step2 += step * step;
    }
    double limit = 18. + .48 * (w_motion_at(remote) - w_prior_at(remote));
    return step2 <= limit * limit;
}

static bool w_drain_host(const Campaign *campaign, unsigned i, const WLive *live) {
    const WTrack *track = w_track(i);
    return campaign->host && !live->ap.current && !(live->ended & 0x27) && !(live->blocked & 1)
           && !(live->seat.flags & 3) && live->seat.want == 4 && !(live->spawn & 1) && track->sent
           && !track->terminal && !w_proxy(i)
           && (av_placement(i) < AV_WAITS
                   ? av_check(campaign, i, live, av_placement(i))
                   : (((track->applied_hp && (track->phase & W_ACTIVE))
                       || track->phase == W_DRAINED)
                      && w_hostile(campaign->read, campaign->self->actor, track->ref.actor)));
}

/* Only a successful send can advance the cadence. A second independent
   sample gets a reliable edge; slow refreshes after that are enough.
   Count AP and the later terminal readback as distinct observations. */
static void w_drain_sent(const Campaign *campaign, unsigned i, const WFrame *frame) {
    WTrack *track = w_track(i);
    if (frame->flags == W_DRAINED) {
        if (!track->drains) {
            track->dry_at = campaign->now;
            if (campaign->report)
                campaign->report("npc.depleted", i, track->applied_hp, frame->lifetime);
        }
        if (track->drains < 2)
            track->drains++;
    } else if (track->drains) {
        if (campaign->report)
            campaign->report("npc.depletion-end", i, (frame->flags & W_DEFEAT) ? 1 : 0,
                             campaign->now >= track->dry_at ? campaign->now - track->dry_at : 0);
        track->drains = 0;
        track->dry_at = 0;
    }
}

/* Two increasing frames after a locally matched living sample. A single
   report, a dormant spawn, a fresh replacement, or a locally protected
   phase never grants a zero. We never remove a floor or immunity here. */
static bool w_drain_ready(const Campaign *campaign, unsigned i, const WRemote *remote,
                          const WLive *live) {
    const WTrack *track = w_track(i);
    const WFrame *frame = &remote->latest, *v = &remote->previous;
    TandemRead read = campaign->read;
    uint8_t bits;
    return !campaign->host && campaign->synced && campaign->linked && !w_proxy(i)
           && frame->flags == W_DRAINED && !frame->health && remote->series >= 2
           && v->flags == W_DRAINED && remote->prior_frame && remote->frame > remote->prior_frame
           && !v->health && frame->lifetime == v->lifetime && frame->lifetime == track->bound_to
           && frame->key == v->key && frame->placement == v->placement
           && frame->placement == live->spawn && frame->maximum == v->maximum
           && frame->base == v->base && track->authority >= track->bound
           && w_recent(campaign->now, track->authority, W_VITAL_MS)
           && w_prior_at(remote) >= track->authority && remote->when >= remote->before
           && w_motion_at(remote) >= w_prior_at(remote)
           && w_recent(campaign->now, w_prior_at(remote), WD_EXPIRE)
           && w_recent(campaign->now, w_motion_at(remote), W_POSE_MS)
           && track->dead_handled != frame->lifetime && track->set_zero != frame->lifetime
           && w_playing(live) && !(live->blocked & 1) && !(live->spawn & 1)
           && GET(track->ref.actor, 0x365, bits) && !(bits & 0x20)
           && av_open(read, track->ref.data, 0x33) != AV_NONE
           && (av_placement(i) < AV_WAITS
                   ? av_check(campaign, i, live, av_placement(i))
                   : w_hostile(read, campaign->self->actor, track->ref.actor));
}
#endif
