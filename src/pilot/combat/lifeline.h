#ifndef TANDEM_LIFELINE_H
#define TANDEM_LIFELINE_H
#include "pilot/pilot.h"
#include "world/world.h"
#include <string.h>
#include <math.h>

enum { CR_VERSION = 0x1202, CR_LEASE = 380, CR_LIVE = 540, CR_STABLE = 350 };

/* A living pilot echoes the offline pilot's knockout number. No revive
   action, destination, checkpoint data or repair quantity on this wire. */
typedef struct {
    uint64_t epoch, to;
    uint32_t seq, attempt, observed;
    uint16_t version;
    uint8_t down, reserved;
} CBeacon;

typedef struct {
    uint64_t epoch, to;
    uint32_t seq, reserved;
    WingImpact gauge;
    uint32_t pad;
} CImpulse;

_Static_assert(sizeof(CBeacon) == 32 && sizeof(CImpulse) == 168, "pilot messages");

typedef struct {
    uint64_t room, epoch, peer, last_seen, paired, last_notice, confirmed_at, confirmation_tick;
    uint64_t last_beacon, last_impact, impulse_time, practice_return, rally_since, rally_check;
    uint32_t attempt, tx, impact_id, mirrored;
    uint16_t checkpoint, rally_marker;
    bool down, ready, rally_notified;
    CBeacon beacon, remote;
    CImpulse impulse;
    CPose latest;
} CLife;

static inline bool cr_fresh(uint64_t now, uint64_t then, unsigned age) {
    return then && now >= then && now - then < age;
}

static inline bool cr_valid(const CBeacon *p) {
    return p->epoch && p->to && p->version == CR_VERSION && p->seq && p->down <= 1 && !p->reserved
           && (!p->down || (p->attempt && !p->observed));
}

static inline uint32_t cr_seen(const CLife *s, const Campaign *campaign) {
    return !s->down && s->remote.down && cr_fresh(campaign->now, s->last_notice, CR_LIVE)
               ? s->remote.attempt
               : 0;
}

static inline bool cr_checkpoint(CLife *s, const Campaign *campaign, uint16_t checkpoint) {
    const CBeacon *p = &s->remote;
    /* Exactly 1 AP is possible on a non-lethal hit. Use the owning
       pilot's KO state, not an AP heuristic, on both sides of a rescue. */
    if (!checkpoint || !s->down || !s->attempt || campaign->peer_down || p->down
        || p->observed != s->attempt || s->latest.flags & (CP_DOWN | CP_PAUSED) || !s->latest.hp
        || !cr_fresh(campaign->now, s->last_notice, CR_LIVE)
        || !cr_fresh(campaign->now, s->last_seen, CR_LIVE)) {
        s->confirmed_at = 0;
        s->checkpoint = 0;
        return false;
    }
    if (!s->confirmed_at || s->checkpoint != checkpoint
        || !cr_fresh(campaign->now, s->confirmation_tick, CR_LIVE)) {
        s->confirmed_at = campaign->now;
        s->checkpoint = checkpoint;
    }
    s->confirmation_tick = campaign->now;
    /* Waiting on one old packet isn't corroboration. Both a new pose
       and a distinct echo of this KO must arrive after the CP was seen.
       Only advancing sequences update the two receive times. */
    return campaign->now - s->confirmed_at >= CR_STABLE && s->last_seen > s->confirmed_at
           && s->last_notice > s->confirmed_at;
}
#endif
