#ifndef TANDEM_STATION_BALLISTIC_H
#define TANDEM_STATION_BALLISTIC_H
#include "pilot/movement/pose_wire.h"

/* Damage authority must not run on a replica pilot's visual clock.
   The translated sampling time includes transport. The separate extra
   interpolation queue is appropriate for the arms and camera, not for
   a real guest shot already in hand on the host. No route to a game
   call here. Only the receiver may compute an earlier service time. */
typedef struct {
    uint64_t display, combat;
} ABTime;

static inline ABTime ab_times(const Campaign *campaign, const CTrack *t, uint64_t stamp) {
    uint64_t now = campaign->now;
    /* Unusable local history is not a combat clock. Keep the original
       empty-history playout, without rounding non-finite inputs. */
    if (!t || !isfinite(t->offset) || !isfinite(t->queue) || t->queue > 2000.
        || now >= UINT64_MAX - 8192) {
        uint64_t later = now >= UINT64_MAX - 48 ? UINT64_MAX : now + 48;
        return (ABTime){later, later};
    }
    uint64_t at = cp_translate(t, stamp, now);
    unsigned queue = cp_buffer(t);
    uint64_t display = at + queue;
    ABTime time = {.display = display, .combat = display};
    if (!campaign->host || !campaign->linked || !campaign->synced || !campaign->world
        || campaign->duel || campaign->peer_down || !campaign->room || !campaign->epoch
        || !campaign->peer_epoch || !campaign->scene || campaign->scene == UINT32_MAX
        || campaign->scene != campaign->peer_scene || campaign->mission != campaign->peer_mission
        || !stamp || !now || !campaign->pose_sender || !campaign->pose_data
        || campaign->pose_data > now || now - campaign->pose_data > 325 || t->n < 3
        || t->n > CP_SAMPLES || t->room != campaign->room || t->epoch != campaign->peer_epoch
        || !t->received || t->received > now || now - t->received > 210 || !t->last
        || !(t->queue >= 21. && t->queue <= 155.) || !(queue >= 21 && queue <= 155)
        || fabs((double)stamp + t->offset - (double)now) > 210. || display <= now
        || (stamp < t->last ? t->last - stamp : stamp - t->last) > 210
        || (t->v[t->n - 1].pose.flags & (CP_PAUSED | CP_DOWN)))
        return time;
    time.combat = at < now ? now : at;
    return time;
}
#endif
