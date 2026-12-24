/* Actor policy and phase identities for this profile. */
#ifndef TANDEM_CONTENT_ACTORS_H
#define TANDEM_CONTENT_ACTORS_H
#include <stdint.h>
#include <stddef.h>
#include "content/gameplay.h"

typedef struct {
    uint16_t mission, entity, index, model;
    uint64_t key, ending;
    uint32_t local, definition;
    uint16_t floors;
    uint8_t immunity, shield, count, held, observed;
    uint16_t anchor_first, anchor_last;
    const int32_t *effects;
} TDActor;

static const int32_t td_effects_0[] = {62500300, 62502000, 62502003, 62502600, 62502601, 62502610,
                                       62503000, 62504000, 62508220, 3230100,  3230300,  3230320,
                                       62505000, 62502009, 62502004, 62502010, 62502012, 62504010,
                                       3230820,  3230060,  3230020,  3230040,  62508100, 3230720};
static const int32_t td_effects_1[] = {9991001};
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/encounters.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/encounters.inc"
#else
static const TDActor td_actors[] = {
    {3230, 800, 2031, 6250, UINT64_C(0x5c0016e101f992cb), UINT64_C(0x0000000000001000), 2106800800u,
     62501000u, 63, 1, 1, 17, 13, 24, 2220, 2227, td_effects_0},
    {7930, 800, 2914, 0, UINT64_C(0x447d4f6b27f64ba2), UINT64_C(0x0000000000000000), 2110900800u,
     11601001u, 0, 0, 0, 1, 1, 1, 0, 0, td_effects_1},
    {0}};
#endif

static inline const TDActor *td_actor(uint32_t mission, uint64_t key) {
    size_t lo = 0, hi = sizeof td_actors / sizeof *td_actors - 1;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const TDActor *a = td_actors + mid;
        if (a->mission < mission || (a->mission == mission && a->key < key))
            lo = mid + 1;
        else
            hi = mid;
    }
    const TDActor *a = td_actors + lo;
    return key && a->mission == mission && a->key == key ? a : NULL;
}
#endif
