#ifndef TANDEM_STATION_WAIT_H
#define TANDEM_STATION_WAIT_H
#include "content/gameplay.h"

/* Private catalog join, shared by the script and the actor service. One
   qualified poll site per placement. The two engines select it from their
   OWN copy. A peer cannot name an arbitrary ally or supply an actor ID. */
typedef struct {
    uint16_t index, mst, entity, site, event;
    uint8_t slot, kind;
    uint32_t definition;
} AVWait;

static const AVWait av_waits[] = {
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/waits.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/waits.inc"
#else
#include "content/tables/world/station_wait.inc"
#endif
};

enum { AV_WAITS = sizeof av_waits / sizeof av_waits[0] };

static inline unsigned av_placement(unsigned i) {
    for (unsigned j = 0; j < AV_WAITS; j++)
        if (av_waits[j].index == i)
            return j;
    return AV_WAITS;
}

typedef struct {
    uint64_t occurrence, at, handle;
    uint32_t turn, revision, local, sender;
    uint16_t spawn;
    int32_t base, maximum;
    bool permit;
} AVWatch;

void world_vital_watch(const Campaign *, unsigned, uint64_t, bool, bool);
#endif
