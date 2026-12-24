/* Look up currently bound actors by handle, world key or target. */
static int w_by_handle(uint64_t h) {
    if ((uint32_t)h == UINT32_MAX || !h)
        return -1;
    int match = -1;
    for (unsigned j = 0; j < ws.units; j++) {
        int i = ws.active[j];
        if (w_track(i)->ref.handle != h)
            continue;
        if (match >= 0)
            return -1;
        match = i;
    }
    return match;
}

static bool w_lookup(const Campaign *campaign, int i, WLive *live) {
    return i >= 0 && w_session(campaign) && w_anchors(campaign)
           && w_current(campaign, (unsigned)i, live) && w_playing(live);
}

/* A late missile must not be launched from a new occupant of the same
   placement. The pinned catalog's low 32 bits are unique, so qualify
   the high half by host lifetime without growing CShot. A static key
   denotes neither a valid shot nor the lifetime of a newly loaded NPC.
   No registry ordinal or process handle leaves the originating process. */
static uint32_t w_launch_life(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    if (!wl_owner_ok(i, campaign->host ? track->life : track->bound_to))
        return 0;
    if (campaign->host)
        return track->terminal ? 0 : track->life;
    const WRemote *remote = w_remote(i);
    if (!track->bound_to || track->bound_to != remote->latest.lifetime || !track->last_frame
        || !w_recent(campaign->now, track->authority, W_AUTH_MS)
        || !(remote->latest.flags & W_ACTIVE) || track->bound_to == track->dead_handled)
        return 0;
    return track->bound_to;
}

static int w_participant(const Campaign *campaign, uint64_t key, bool marker) {
    if (!campaign || !key)
        return -1;
    unsigned j = (unsigned)key & (W_HASH - 1);
    while (indices[j]) {
        unsigned i = indices[j] - 1;
        if ((uint32_t)w_slots[i] == (uint32_t)key) {
            uint32_t lifetime = (uint32_t)((w_slots[i] ^ key) >> 32);
            if (!lifetime)
                return marker ? (int)i : -1;
            return lifetime == w_launch_life(campaign, i) ? (int)i : -1;
        }
        j = (j + 1) & (W_HASH - 1);
    }
    return -1;
}

uint64_t world_key(const Campaign *campaign, uint64_t local_handle) {
    WLive live;
    int i = w_by_handle(local_handle);
    if (!w_lookup(campaign, i, &live))
        return 0;
    uint32_t life = w_launch_life(campaign, (unsigned)i);
    return life ? w_slots[i] ^ ((uint64_t)life << 32) : 0;
}

#include "world/combat/release_clock.h"

uint64_t world_handle(const Campaign *campaign, uint64_t key) {
    int i = w_participant(campaign, key, true);
    WLive live;
    return w_lookup(campaign, i, &live) ? w_track(i)->ref.handle : UINT64_MAX;
}

bool world_position(const Campaign *campaign, uint64_t key, int32_t xyz[3]) {
    int i = w_participant(campaign, key, true);
    WLive live;
    if (!xyz || !w_lookup(campaign, i, &live))
        return false;
    for (unsigned j = 0; j < 3; j++)
        xyz[j] = (int32_t)lround((double)live.pos[j] * 1000.);
    return true;
}

bool world_open_space(const Campaign *campaign, const int32_t xyz[3]) {
    if (!xyz || !w_session(campaign) || !campaign->engine || !w_anchors(campaign) || !ws.count
        || campaign->now < ws.seated || campaign->now - ws.seated < 600)
        return false;
    for (unsigned j = 0; j < ws.units; j++) {
        WLive live;
        const WRef *actor_ref = &w_track(ws.active[j])->ref;
        if (!w_live(campaign, actor_ref, &live))
            return false;
        if (w_playing(&live) && w_distance(live.pos, xyz) < 18. * 18.)
            return false;
    }
    return w_anchors(campaign);
}

uint64_t world_nearest(const Campaign *campaign, const int32_t xyz[3], unsigned radius_mm) {
    if (!xyz || !radius_mm || !w_session(campaign) || !campaign->engine || !w_anchors(campaign))
        return 0;
    const double radius = radius_mm * .001, limit = radius * radius;
    double best = INFINITY, next = INFINITY;
    int pick = -1;
    for (unsigned j = 0; j < ws.units; j++) {
        unsigned i = ws.active[j];
        const WRef *actor_ref = &w_track(i)->ref;
        WLive live;
        /* Skip distant actors cheaply. A local read alone can never
           qualify the key or trigger the engine's team query. */
        if (!w_live(campaign, actor_ref, &live) || !w_playing(&live)
            || w_distance(live.pos, xyz) > limit || !w_current(campaign, i, &live)
            || !w_playing(&live))
            continue;
        double d = w_distance(live.pos, xyz);
        if (d > limit || !w_hostile(campaign->read, campaign->self->actor, actor_ref->actor))
            continue;
        if (d < best) {
            next = best;
            best = d;
            pick = (int)i;
        } else if (d < next)
            next = d;
    }
    /* Co-located spawns and sub-quarter-unit ties are not resolvable
       from a point alone. Keep the world-space ping in those cases. */
    if (pick < 0 || sqrt(next) - sqrt(best) < .25)
        return 0;
    WLive live;
    return w_lookup(campaign, pick, &live) && w_distance(live.pos, xyz) <= limit ? w_slots[pick]
                                                                                 : 0;
}

uint64_t world_lock(const Campaign *campaign) {
    if (!w_session(campaign) || !campaign->engine || !w_anchors(campaign))
        return 0;
    uint64_t handle = w_selected(campaign);
    int i = w_by_handle(handle);
    WLive live;
    if (!w_lookup(campaign, i, &live)
        || !w_hostile(campaign->read, campaign->self->actor, w_track(i)->ref.actor)
        || w_selected(campaign) != handle)
        return 0;
    return w_slots[i];
}
