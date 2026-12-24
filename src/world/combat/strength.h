#ifndef TANDEM_WORLD_STRENGTH_H
#define TANDEM_WORLD_STRENGTH_H
#include "content/gameplay.h"
#include <math.h>

enum { TD_ATTACK_LIMIT = TD_GAMEPLAY == TD_ORIGINAL ? 15 : 50 };

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Five channels of the pinned campaign attack calculation. These are
   percentages from the game's local parameter getter, NOT levels, AP
   deltas or network values. The sixth word of the engine tuple and the
   separate status/impact tuple must never be scaled. */
static inline bool w_weapon_factor(float channels[6], const int32_t bonus[5], bool melee) {
    for (unsigned i = 0; i < 5; i++)
        if (bonus[i] < 0 || bonus[i] > TD_ATTACK_LIMIT)
            return false;
    float next[5];
    bool changed = false;
    for (unsigned i = 0; i < 5; i++) {
        float scale = melee    ? (float)(100 + bonus[3]) * .01f
                      : i < 3  ? (float)(100 + bonus[i]) * .01f
                      : i == 3 ? 1.f + (float)(bonus[0] + bonus[1] + bonus[2]) / 3.f * .01f
                               : 1.f;
        if (!isfinite(channels[i]) || channels[i] < 0.f || channels[i] > 256.f)
            return false;
        next[i] = channels[i] * scale;
        changed |= next[i] != channels[i];
    }
    if (changed)
        memcpy(channels, next, sizeof(next));
    return changed;
}
#endif
