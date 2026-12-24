#ifndef TANDEM_STATION_WITNESS_H
#define TANDEM_STATION_WITNESS_H
/* A birth is a local observation. Do not sample geometry twice or
   read back individual effect groups on the player build. */
#include "game/launch_view.h"

static int ow_role(const Campaign *campaign, uint64_t id) {
    if (!id || (uint32_t)id == UINT32_MAX)
        return 0;
    if (campaign->pin && id == campaign->pin->local_handle)
        return campaign->host ? 1 : 2;
    if (campaign->guest && id == campaign->guest->handle)
        return campaign->host ? 2 : 1;
    int i = w_by_handle(id);
    return i < 0 ? 3 : 4 + i;
}

/* Some native releases have no weapon slot at all. An animation
   by itself is NOT an attack. Label an already observed physical
   group only while this exact host body and the local graph agree.
   Never use a speculative or pending order as a weapon identity. */
static uint64_t ow_body(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    WRow want = campaign->host ? track->orders.row : remote->latest.body;
    uint32_t entry = campaign->host ? track->orders.epoch : remote->latest.body_epoch;
    if (!want.rows || !entry || entry == UINT32_MAX
        || !w_recent(campaign->now, campaign->host ? track->orders.at : w_motion_at(remote), 90)
        || (campaign->host
                ? entry != track->body
                : (entry != track->body_received || remote->latest.lifetime != track->bound_to
                   || !(remote->latest.flags & W_ACTIVE) || (remote->latest.flags & W_ACS_HELD))))
        return 0;
    WRow row;
    uint32_t count;
    float parameter;
    uint8_t edge;
    int32_t pending;
    if (!w_row(campaign->read, track->ref.act, true, 0, &row, &count, &parameter, &pending, &edge)
        || pending != -1 || memcmp(&want, &row, sizeof row) || !w_keep(&track->ref, campaign->read))
        return 0;
    return ((uint64_t)entry << 32) | row.stamp;
}

/* This label is a comparison key for a shot which otherwise
   passed the local release policy. No packet can nominate a new row.
   The read-only fallback for an ending arm is birth-only. */
uint64_t world_launch_order(const Campaign *campaign, uint64_t key, unsigned lane, bool birth) {
    if (!campaign || (lane >= W_MOUNTS && lane != UINT8_MAX) || !campaign->engine
        || !campaign->world || !campaign->synced || !campaign->self || !campaign->guest
        || !w_session(campaign) || !atomic_load(&od.ready) || od.mission != campaign->mission
        || (!birth && campaign->host))
        return 0;
    int i = w_participant(campaign, key, false);
    if (i < 0 || w_staged_member(campaign->staged, (unsigned)i))
        return 0;
    int n = or_seat(od.map, (unsigned)i);
    if (n < 0)
        return 0;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    WLive live;
    if (!track->life || track->life != od.life[n] || track->seen != ws.sweep || track->terminal
        || track->inert || od_actor(actor_ref->actor) != od.slot + n
        || !w_current(campaign, (unsigned)i, &live) || !w_playing(&live)
        || (!campaign->host && !od_owns((unsigned)i, actor_ref)))
        return 0;
    if (lane == UINT8_MAX)
        return ow_body(campaign, (unsigned)i);
    uint64_t signal = ol_trigger(campaign->read, track, lane, campaign->host);
    if (!signal && !campaign->host && birth)
        signal = ol_born_in(campaign->read, track, lane);
    return signal;
}

void od_birth(const Campaign *campaign, const LaunchView *view, unsigned rounds, unsigned series,
              bool accepted) {
    (void)series;
    if (!campaign || !view || campaign->host || !accepted || !rounds || view->hand >= W_MOUNTS
        || !campaign->engine || !campaign->world || !atomic_load(&od.ready) || !od.map.count
        || od.mission != campaign->mission || od.attempt != campaign->epoch
        || od.party != campaign->peer_epoch)
        return;
    int who = ow_role(campaign, view->owner);
    if (who < 4)
        return;
    unsigned i = (unsigned)(who - 4);
    int n = or_seat(od.map, i);
    if (n < 0 || !(atomic_load(&od.watch[(unsigned)n / 64]) & (UINT64_C(1) << (n & 63)))
        || w_track(i)->ref.handle != view->owner || od.life[n] != w_track(i)->life)
        return;
    ol_launched(campaign, i, view->hand);
}
#endif
