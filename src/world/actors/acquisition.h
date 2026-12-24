#ifndef TANDEM_WORLD_ACQUISITION_H
#define TANDEM_WORLD_ACQUISITION_H

/* AC6 evaluates distance to its local primary, area intersection and
   available work separately. A resident request can address the first
   two, not the scene's loading capacity. Stable 0 and 2 may be inspected;
   transitions 1/3/5, command-pending and authored removals never qualify.
   One physical instance, no creation from a remote descriptor. */

/* Do not let a recently streamed-out owner wait for the directory to
   grow stale before asking the living witness. The first window uses
   the last *local* active observation near the peer. After it, a real
   request for that exact life is required. This only nominates a
   question. Two independent peer replies, the present map, team, seat,
   activation masks, distance and area checks still own admission. */
static bool wl_lost_owner(const Campaign *campaign, unsigned i, const WLEntity *entity) {
    const WTrack *track = w_track(i);
    const WLFact *b = &entity->truth;
    if (!campaign->host || !campaign->engine || !campaign->pose_sender
        || !w_recent(campaign->now, campaign->pose_data, AL_SPAN) || !b->life || !b->ap
        || b->state != WORLD_ACTIVE || b->frame != entity->known || entity->witness.life != b->life
        || entity->witness.body != track->life
        || entity->witness.revision != atomic_load(&w_revision) || track->life != b->life
        || entity->retired == b->life || track->terminal || track->inert || track->drains
        || !track->sent || track->phase != W_ACTIVE || track->seen == ws.sweep
        || (entity->status != 0 && entity->status != 2) || entity->status != entity->want
        || (entity->flags & 3) || !w_recent(campaign->now, entity->observed, 2 * WL_ROTATE))
        return false;
    if (wl_requested(campaign, entity))
        return entity->request.why == WL_REFETCH && entity->request.life == b->life;
    return w_recent(campaign->now, entity->witness.active, W_AUTH_MS)
           && w_recent(campaign->now, track->pace.at, W_AUTH_MS)
           && w_distance(track->pace.position, campaign->peer_xyz) <= AL_FAR * AL_FAR;
}

static bool wl_pair_needed(const Campaign *campaign, unsigned i) {
    const WLEntity *entity = wl_at(i);
    if (!entity || !wl_can_talk(campaign) || campaign->peer_down || !al_ordinary(wl.map, i)
        || w_staged_member(campaign->staged, i) || !ws.scan)
        return false;
    if (campaign->host) {
        if (!(wl_requested(campaign, entity)
              && (entity->request.why == WL_DISCOVER || entity->request.why == WL_SCRIPT))
            && !wl_lost_owner(campaign, i, entity))
            return false;
        if (entity->truth.life && entity->truth.life == entity->retired)
            return false;
    } else {
        const WRemote *remote = w_remote(i);
        if (!entity->truth.life || entity->truth.state != WORLD_ACTIVE
            || entity->truth.life != remote->latest.lifetime
            || entity->truth.life == entity->retired || remote->frame != entity->known
            || !(remote->latest.flags & W_ACTIVE)
            || !w_recent(campaign->now, w_motion_at(remote), W_AUTH_MS))
            return false;
        /* The source must be living and near this actor on its own
           machine to vouch for a second area. Do not poll across maps. */
        double d = 0;
        for (unsigned k = 0; k < 3; k++) {
            double x = (double)campaign->center[k] + remote->latest.point[k] * .001
                       - campaign->peer_xyz[k] * .001;
            d += x * x;
        }
        if (!(d < AL_FAR * AL_FAR))
            return false;
    }
    WorldBody body = wl_body(campaign, i, entity);
    return !(entity->flags & 3) && world_pending(body);
}

static bool wl_preload(const Campaign *campaign, unsigned i, const WSlot *seat) {
    if (ac6_residency(seat) != AC6_PRELOADED || seat->flags & 3 || !wl_pair_needed(campaign, i))
        return false;
    unsigned n = i - od.map.first;
    return n < od.map.count && al_due(campaign, n);
}

static void wl_inspected(const Campaign *campaign, unsigned i, const WSlot *seat, uint32_t flags,
                         uint32_t negative, uint8_t loaded) {
    WLEntity *entity = wl_at(i);
    if (!entity)
        return;
    entity->inspected_slot = campaign->now;
    entity->status = seat->status;
    entity->want = seat->want;
    entity->flags = seat->flags;
    entity->allow = (uint16_t)flags;
    entity->deny = (uint16_t)negative;
    entity->loaded = loaded;
}

static bool wl_transfer(const Campaign *campaign, unsigned n, ODResident *resident,
                        const WSlot *seat, uint32_t allow, uint32_t deny) {
    if (!resident->radius || resident->layer.active || resident->ticket.life || seat->status
        || seat->want || seat->flags & 3
        || !((allow == 498 && deny == 13) || (allow == 502 && deny == 9)))
        return false;
    /* Do not revoke a still-owned range request for one turn just as
       AC6 reports a separate area veto. Ask for two real observations
       while it is held. On silence or changed ownership let it go. */
    if (!resident->transfer)
        resident->transfer = campaign->now;
    if (!w_recent(campaign->now, resident->transfer, AL_SPAN + AL_GAP))
        return false;
    al.probed[n] = campaign->now;
    resident->seen = campaign->now;
    return true;
}

/* A borrowed draw-group bit is no longer needed once AC6's natural
   groups intersect again. Return it without also throwing away a valid
   distance-only request. Never transfer ownership of a script edit. */
static bool wl_release_layer(const Campaign *campaign, const WArea *area, ODResident *resident) {
    if (!resident->layer.active || !resident->ticket.life || !resident->radius
        || !resident->delivered || !w_same_ref(&resident->r, &resident->layer.r))
        return false;
    ALProof p;
    if (!al_read(campaign, &ws.index, area, &resident->r, &p)
        || memcmp(&p.actor.area, &resident->layer.held, sizeof p.actor.area)
        || !al_overlap(&p.local.area, &resident->layer.before)
        || !od_radius_owned(campaign->read, &resident->r, resident->radius))
        return false;
    unsigned outcome = al_end(resident, campaign->read);
    if (outcome != AL_RESTORED && outcome != AL_NATIVE)
        return false;
    resident->ticket = (ALNote){0};
    resident->issued = resident->transfer = 0;
    resident->checked = 0;
    if (campaign->report)
        campaign->report("world.handback", area->map, resident->r.index, outcome);
    return true;
}
#endif
