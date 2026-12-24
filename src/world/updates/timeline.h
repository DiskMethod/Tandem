#ifndef TANDEM_ACTOR_TIMELINE_H
#define TANDEM_ACTOR_TIMELINE_H

/* A causal predecessor is a lower bound on progress for ONE actor.
   Do not wait for every intervening packet; a newer, compatible full
   state can supersede a lost pose. Never advance a different actor. */
static bool ct_owned(const WTrack *track, uint32_t life) {
    const WTimeline *v = &track->timeline;
    return life && v->at.life == life && v->at.frame && track->life && v->incarnation == track->life
           && v->revision == atomic_load(&w_revision);
}

static uint32_t ct_phase(const WTrack *track) {
    const AGReceipt *a = &track->receipt;
    return !a->pending && !track->shield.serial && a->serial == track->last_armor
                   && a->revision == atomic_load(&w_revision)
               ? a->serial
               : 0;
}

/* Another host path can see a health change between full snapshots.
   Reuse that native observation; it can retire the old permission,
   but only a successfully queued full sample can replace it. */
static void ct_inspect(WTrack *track, const WLive *live) {
    WTimeline *v = &track->timeline;
    if (!track->sent || track->terminal || track->phase != W_ACTIVE
        || !ct_owned(track, track->life))
        return;
    if ((uint32_t)live->ap.current != v->at.ap || (uint32_t)live->ap.maximum != v->at.maximum
        || (uint32_t)live->ap.base != v->base || live->spawn != v->spawn || !w_playing(live)) {
        if (!v->changed)
            track->rush = true;
        v->changed = true;
    }
}

static void ct_commit(const Campaign *campaign, unsigned i, const WFrame *f, uint32_t frame,
                      uint64_t at, unsigned mover) {
    WTrack *track = w_track(i);
    WTimeline *v = &track->timeline;
    if (!frame || !at || !track->life || !f->lifetime
        || f->lifetime != (campaign->host ? track->life : track->bound_to))
        return;
    bool same = ct_owned(track, f->lifetime);
    if (same && frame <= v->at.frame)
        return;
    bool edge = !same || v->spawn != f->placement || v->driver != mover || v->at.ap != f->health
                || v->at.maximum != f->maximum || !w_recent(at, v->sample, W_AUTH_MS);
    if (!same)
        *v = (WTimeline){0};
    /* A newer XYZ alone is not a new dependency for aiming and
       locomotion. Otherwise a steady one-frame presentation delay
       would reduce every command to travel-only forever. Re-anchor
       on meaningful changes and periodically during a long cruise. */
    bool stagger = !!(f->flags & W_ACS_HELD);
    if (edge || v->action != f->body_epoch || v->stagger != stagger
        || !w_recent(at, v->driver_at, 105)) {
        v->driver_frame = frame;
        v->driver_at = at;
    }
    v->stagger = stagger;
    v->action = f->body_epoch;
    v->sample = at;
    v->revision = atomic_load(&w_revision);
    v->incarnation = track->life;
    v->driver = (uint8_t)mover;
    v->spawn = f->placement;
    v->base = f->base;
    v->changed = false;
    WorldStep *b = &v->at;
    b->life = f->lifetime;
    b->placement = (uint16_t)i;
    b->incarnation = track->life;
    b->ap = f->health;
    b->maximum = f->maximum;
    b->frame = frame;
    b->observed_ms = at;
    if (edge)
        b->edge = frame;
    if (campaign->host)
        ++ws.timing.posted;
    else {
        b->phase = ct_phase(track);
        b->fields = b->phase ? track->receipt.fields : 0;
        ++ws.timing.landed;
    }
}

static void ct_post(const Campaign *campaign, unsigned i, const WFrame *f, uint32_t frame) {
    ct_commit(campaign, i, f, frame, campaign->now, (f->flags & W_MOVER_MASK) >> W_MOVER_SHIFT);
}

/* last_frame can advance on a refused placement or on a local AP floor.
   Only a readback from this exact incarnation can cross the boundary. */
static void ct_land(const Campaign *campaign, unsigned i, const WRemote *remote,
                    const WLive *live) {
    const WFrame *frame = &remote->latest;
    WTrack *track = w_track(i);
    if (!track->inert && frame->lifetime == track->bound_to && remote->frame == track->last_frame
        && frame->maximum == (uint32_t)live->ap.maximum && frame->base == (uint32_t)live->ap.base
        && frame->health == (uint32_t)live->ap.current
        && (frame->placement == live->spawn
            || ((frame->flags & W_WITHDRAWN) && (live->ended & 7) && !live->ap.current
                && frame->placement == (live->spawn & ~1u)))
        && (((frame->flags & W_ACTIVE) && w_playing(live))
            || ((frame->flags & W_DEFEAT) && !(frame->flags & W_HIDDEN) && !frame->health
                && (live->ended & 7))))
        ct_commit(campaign, i, frame, remote->frame, w_motion_at(remote), remote->mover);
}

static bool ct_live(const Campaign *campaign, unsigned i, uint32_t life) {
    const WTrack *track = w_track(i);
    const WTimeline *v = &track->timeline;
    const WLEntity *entity = wl_at(i);
    /* The directory's active host life can outlast the local body.
       The last applied serial is history, not an execution permit. */
    if (!track->verified || (entity && wl_body(campaign, i, entity) != BODY_PRESENT))
        return false;
    if (!ct_owned(track, life) || !v->at.ap || !track->ref.actor || track->inert || track->terminal
        || v->driver == MOVE_STAGED || track->seen != ws.sweep || (v->spawn & 1)
        || !wl_owner_ok(i, life) || !w_recent(campaign->now, v->sample, W_AUTH_MS)
        || w_staged_member(campaign->staged, i))
        return false;
    if (campaign->host)
        return track->life == life && track->sent && track->phase == W_ACTIVE && !v->changed
               && track->sampled <= v->sample
               && !w_recent(campaign->now, track->missing_phase, W_POSE_MS);
    const WRemote *remote = w_remote(i);
    /* A newer attempted row can fail to land. The old receipt cannot
       describe the local body while that disagreement is outstanding. */
    return track->bound_to == life && track->dead_handled != life
           && track->last_frame == v->at.frame && remote->latest.lifetime == life
           && (remote->latest.flags & W_ACTIVE) && remote->latest.health
           && remote->latest.maximum == v->at.maximum && remote->latest.placement == v->spawn
           && w_recent(campaign->now, track->authority, W_AUTH_MS);
}

static bool ct_ready(const Campaign *campaign, unsigned i, uint32_t life, uint32_t frame) {
    const WTrack *track = w_track(i);
    return frame && frame > track->resume_floor && track->timeline.at.frame >= frame
           && ct_live(campaign, i, life);
}

/* The full-state path can also carry body and weapon requests. Those
   belong to THIS observation, not to an arbitrary earlier live frame.
   A script may still be playing its own animation. No queued action
   backlog: a newer full sample always supersedes this one. */
static bool ct_integrated(const WTrack *track, const WRemote *remote) {
    return remote->frame > track->resume_floor && track->last_frame == remote->frame
           && ct_owned(track, remote->latest.lifetime) && track->timeline.at.frame == remote->frame;
}

static uint32_t ct_frame(unsigned i, uint32_t life, uint64_t now) {
    const WTrack *track = w_track(i);
    return ct_owned(track, life) && track->timeline.sample == now ? track->timeline.at.frame : 0;
}

static uint16_t ct_back(uint32_t serial, uint32_t frame) {
    return frame && serial > frame && serial - frame <= UINT16_MAX ? (uint16_t)(serial - frame) : 0;
}

/* Armor can be the very thing allowing the host AP to be applied.
   For these two lanes use accepted full-state identity, not the later
   AP receipt. Requiring AP here would deadlock a shield transition. */
static bool ct_prepared(const WTrack *track, const WRemote *remote, uint32_t frame) {
    return frame && frame > track->resume_floor && remote->frame >= frame
           && !(remote->latest.flags & W_HIDDEN) && remote->latest.lifetime >= track->bound_to;
}

/* Promote an existing job, don't add an unbounded urgent queue or new
   reader allowance. Missing over the wire and not yet read here need
   different remedies. Only use the current actor's own dependencies. */
static uint32_t ct_wanted(const Campaign *campaign, unsigned i) {
    if (campaign->host)
        return 0;
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    uint32_t life = track->bound_to;
    if (!life || track->inert || track->terminal || track->seen != ws.sweep
        || remote->latest.lifetime != life || !(remote->latest.flags & W_ACTIVE))
        return 0;
    uint32_t want =
        w_recent(campaign->now, track->timeline.waited, 80) ? track->timeline.waiting_for : 0;
    if (remote->armor.lifetime == life && remote->armoring > track->last_armor
        && remote->armor.frame > want && w_recent(campaign->now, remote->armor_time, W_POSE_MS))
        want = remote->armor.frame;
    if (remote->impact.lifetime == life && remote->gauge > track->last_gauge
        && remote->impact.frame > want && w_recent(campaign->now, remote->gauge_time, W_POSE_MS))
        want = remote->impact.frame;
    int n = or_seat(od.map, i);
    if (n >= 0) {
        const ODInbox *inbox = od.inbox + n;
        if (inbox->data.life == life && inbox->frame > want
            && w_recent(campaign->now, w_sample_at(inbox->seen, inbox->lag), OD_LAG))
            want = inbox->frame;
    }
    return want > track->resume_floor && (!ct_owned(track, life) || track->timeline.at.frame < want)
               ? want
               : 0;
}

bool world_step(const Campaign *campaign, uint16_t entity, uint16_t placement, WorldStep *out) {
    if (!out)
        return false;
    *out = (WorldStep){0};
    if (!wl_same(campaign) || !w_session(campaign) || !campaign->engine || campaign->duel
        || campaign->motion_hold || campaign->scene != campaign->peer_scene || !campaign->scene
        || ws.now != campaign->now || !ws.scan || (campaign->down && campaign->peer_down))
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject || !subject->count
        || (placement == UINT16_MAX && (!subject->named || subject->count != 1)))
        return false;
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        if (placement != UINT16_MAX && placement != i)
            continue;
        const WTrack *track = w_track(i);
        const WLEntity *e = wl_at(i);
        const WorldStep *b = &track->timeline.at;
        if (!e || w_proxy(i) || !ct_live(campaign, i, b->life) || b->life != e->truth.life
            || e->truth.state != WORLD_ACTIVE || b->ap != e->truth.ap
            || b->maximum != e->truth.maximum || e->truth.placement != track->timeline.spawn
            || e->truth.frame != e->known || !b->edge || b->edge > b->frame
            || b->frame < track->resume_floor)
            return false;
        *out = *b;
        if (!campaign->host) {
            out->phase = ct_phase(track);
            out->fields = out->phase ? track->receipt.fields : 0;
        }
        return true;
    }
    return false;
}

static void ct_report(const Campaign *campaign) {
    if (!campaign->report)
        return;
    if (ws.timing.posted || ws.timing.landed || ws.timing.old)
        campaign->report("clock.actor", ws.timing.posted, ws.timing.landed, ws.timing.old);
    if (ws.timing.held || ws.timing.parts || ws.timing.drive)
        campaign->report("clock.wait", ws.timing.held, ws.timing.parts, ws.timing.drive);
    if (ws.timing.charge || ws.timing.gauges || ws.timing.unconfirmed)
        campaign->report("clock.state", ws.timing.charge, ws.timing.gauges, ws.timing.unconfirmed);
    memset(&ws.timing, 0, sizeof ws.timing);
}
#endif
