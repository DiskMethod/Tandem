#ifndef TANDEM_WORLD_GUIDANCE_H
#define TANDEM_WORLD_GUIDANCE_H
#include <stdint.h>
#include "content/gameplay.h"

typedef struct {
    uint16_t map, index, entity;
    uint32_t placement;
} WCapture;

typedef struct {
    uint16_t map, event, site, group;
    uint8_t required, count;
} WFinish;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/guidance.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/guidance.inc"
#else
#include "content/tables/world/guidance.inc"
#endif

static inline const WFinish *finish_wait(uint16_t map) {
    for (unsigned i = 0; i < sizeof w_finishes / sizeof *w_finishes; i++)
        if (w_finishes[i].map == map)
            return w_finishes + i;
    return 0;
}
#endif
