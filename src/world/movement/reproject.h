#ifndef TANDEM_SHARED_REPROJECT_H
#define TANDEM_SHARED_REPROJECT_H

/* A positive replacement may follow the SAME surviving host enemy. A
   reliable edge from the old body cannot unlock this path. The host
   must have sampled, published and acknowledged after learning about
   this incarnation. Never promote a directory row into a pose or hit. */
static bool wl_ready(const Campaign *campaign, unsigned i, const WRemote *remote) {
    const WLEntity *entity = wl_at(i);
    const WTrack *track = w_track(i);
    if (!entity || !wl_can_talk(campaign) || campaign->host || !campaign->engine || !track->life
        || !track->blocked_life || track->bound_to || track->terminal || track->inert
        || track->ref.ac || track->seen != ws.sweep || w_staged_member(campaign->staged, i)
        || !al_ordinary(wl.map, i) || !entity->local.positive
        || track->life != entity->local.generation || entity->paired != track->blocked_life)
        return false;
    const WLRequest *q = &entity->request;
    if (q->why != WL_REBIND || q->token != track->life || q->life != track->blocked_life
        || !q->floor || q->floor <= q->after || remote->prior_frame < q->floor
        || remote->frame <= remote->prior_frame || !w_recent(campaign->now, q->ack, WL_PROOF)
        || !w_recent(campaign->now, q->at, WL_QUESTION) || q->revision != atomic_load(&w_revision)
        || q->at < track->bound)
        return false;
    const WFrame *a = &remote->previous, *b = &remote->latest;
    return wl_owner_ok(i, q->life) && remote->frame == entity->known && remote->series >= 2
           && a->key == w_slots[i] && b->key == a->key && a->lifetime == q->life
           && b->lifetime == q->life && a->health && b->health && (a->flags & W_ACTIVE)
           && (b->flags & W_ACTIVE) && a->placement == q->placement && b->placement == q->placement
           && a->base == b->base && a->maximum == b->maximum && w_prior_at(remote) >= track->bound
           && w_recent(campaign->now, w_prior_at(remote), W_POSE_MS)
           && w_motion_at(remote) >= w_prior_at(remote)
           && w_recent(campaign->now, w_motion_at(remote), W_POSE_MS) && remote->intent < W_AUTH_MS;
}

static bool wl_project(const Campaign *campaign, unsigned i, WRemote *remote) {
    WLive live;
    if (!wl_ready(campaign, i, remote) || !w_current(campaign, i, &live) || !w_playing(&live)
        || (live.blocked & 1) || (live.retiring & 0x40) || live.spawn != remote->latest.placement
        || (uint32_t)live.ap.base != remote->latest.base
        || (uint32_t)live.ap.maximum != remote->latest.maximum || !w_anchors(campaign))
        return false;
    WTrack *track = w_track(i);
    if (!w_hostile(campaign->read, campaign->self->actor, track->ref.actor)
        || !w_keep(&track->ref, campaign->read))
        return false;
    WLEntity *entity = wl_at(i);
    /* A stream restart is a baseline, not a series of missed triggers.
       Do not replay weapons, reaction edges, old effects, or drive
       samples. Resume interpolation with the new pair, not an old glide. */
    track->blocked_life = 0;
    track->resume_floor = remote->frame;
    track->projected = (ProjectionFence){.local = campaign->now, .sender = remote->sender_time};
    track->body_received = remote->latest.body_epoch;
    for (unsigned j = 0; j < W_MOUNTS; j++)
        track->part_received[j] = remote->latest.arms[j].entries;
    track->last_armor = remote->armoring;
    track->last_gauge = remote->gauge;
    track->receipt = (AGReceipt){0};
    track->shield = (AGTicket){0};
    remote->glide.count = 0;
    remote->reaction_edge = remote->frame;
    remote->vital_edge = 0;
    remote->effects = (EffectCycle){0};
    remote->charge_edge = false;
    int n = or_seat(od.map, i);
    if (n >= 0 && od.mission == campaign->mission && od.inbox[n].sequence <= remote->frame)
        od.inbox[n] = (ODInbox){0};
    for (unsigned j = ws.queued_parts; j > 0; j--) {
        WPending *v = &ws.pending[j - 1];
        if (v->index == i && v->serial <= track->resume_floor)
            *v = ws.pending[--ws.queued_parts];
    }
    entity->request = (WLRequest){.why = WL_REBIND, .life = remote->latest.lifetime};
    entity->urgent = 0;
    wl.joined++;
    if (campaign->report)
        campaign->report("world.rejoined", i, track->life, remote->latest.lifetime);
    return true;
}

ProjectionFence world_projection_fence(const Campaign *campaign, uint64_t key) {
    if (!campaign || campaign->host || !w_session(campaign) || !key)
        return (ProjectionFence){0};
    int i = w_participant(campaign, key, false);
    if (i < 0)
        return (ProjectionFence){0};
    return w_track(i)->projected;
}

/* A newer fact can arrive before a slow full packet on another lane.
   Apply neither the stale body nor the compact fact. Wait for a real
   host sample of the new state, including for a terminal transition. */
static bool wl_usable(unsigned i, const WRemote *remote) {
    const WLEntity *entity = wl_at(i);
    return !entity || !entity->truth.frame
           || (remote->latest.lifetime == entity->truth.life && remote->frame >= entity->truth.frame
               && (entity->retired != remote->latest.lifetime
                   || wl_state(&remote->latest) == WORLD_ENDED));
}

/* A blocked seat does not enter w_consume. If it was still loading
   when first bound, that must not make the last negative observation
   permanent. Spend at most one normal receiver visit on a fresh read. */
static unsigned wl_recheck(const Campaign *campaign) {
    if (!wl_can_talk(campaign) || campaign->host)
        return 0;
    for (unsigned j = 0; j < wl.map.count; j++) {
        unsigned n = (wl.inspect + j) % wl.map.count;
        WLEntity *entity = wl.entry + n;
        if (!entity->truth.life || entity->truth.state != WORLD_ACTIVE || entity->local.positive
            || !w_recent(campaign->now, entity->heard, W_VITAL_MS) || !entity->local.generation
            || w_recent(campaign->now, entity->inspection, WL_RETRY))
            continue;
        unsigned i = wl.map.first + n;
        WTrack *track = w_track(i);
        if (!track->ref.actor || track->seen != ws.sweep || track->terminal || track->inert
            || track->blocked_life != entity->truth.life || entity->paired != entity->truth.life
            || w_staged_member(campaign->staged, i) || !al_ordinary(wl.map, i))
            continue;
        entity->inspection = campaign->now;
        wl.inspect = (n + 1) % wl.map.count;
        WLive live;
        if (w_current(campaign, i, &live))
            wt_position(campaign, track, &live);
        return 1;
    }
    return 0;
}
#endif
