#ifndef TANDEM_COMPILED_PROFILE_H
#define TANDEM_COMPILED_PROFILE_H
#include <stdbool.h>
#include <string.h>
#include "content/profile_data.h"
#include "content/gameplay.h"
#include "content/overhauls/common/layout.h"
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/equipment.h"
#include "content/overhauls/armoury/world.h"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/equipment.h"
#include "content/overhauls/inferno/world.h"
#endif

/* Gameplay identifies the campaign. Registry also binds runtime table order and local indices.
 * These are compatibility checks, not credentials, and neither peer chooses the other pilot's
 * profile. */
typedef struct {
    uint8_t gameplay[32], registry[32];
} TDContentStamp;

enum TDCompatibility { TD_COMPATIBLE, TD_DIFFERENT_GAME, TD_DIFFERENT_TABLES };

_Static_assert(sizeof(TDContentStamp) == 64, "fixed peer content identity");

static inline TDContentStamp td_stamp_for(unsigned id) {
    switch (id) {
        case TD_ORIGINAL:
            return (TDContentStamp){TD_GAMEPLAY_BYTES, TD_REGISTRY_BYTES};
        case TD_ARMOURY:
            return (TDContentStamp){TD_ARMOURY_GAME, TD_ARMOURY_TABLES};
        case TD_INFERNO:
            return (TDContentStamp){TD_INFERNO_GAME, TD_INFERNO_TABLES};
        default:
            return (TDContentStamp){0};
    }
}

static inline TDContentStamp td_content_stamp(void) {
    return td_stamp_for(TD_GAMEPLAY);
}

static inline enum TDCompatibility td_compatibility(const TDContentStamp *peer) {
    const TDContentStamp here = td_content_stamp();
    if (!peer || memcmp(peer->gameplay, here.gameplay, sizeof here.gameplay))
        return TD_DIFFERENT_GAME;
    if (memcmp(peer->registry, here.registry, sizeof here.registry))
        return TD_DIFFERENT_TABLES;
    return TD_COMPATIBLE;
}

/* Physical row counts are content. Layout/stride, element limits and the
   alias checks in the engine adapter are not. */
static inline unsigned td_expected_rows(bool npc, bool projectile) {
    return projectile ? (npc ? TD_NPC_BULLETS : TD_PILOT_BULLETS)
                      : (npc ? TD_ACTOR_ACTIONS : TD_PILOT_ACTIONS);
}

static inline bool td_core_action(int32_t behavior) {
    if (behavior <= 0)
        return false;
#if TD_GAMEPLAY
    const uint32_t *entries = td_overhaul_cores;
    unsigned hi = sizeof(td_overhaul_cores) / sizeof(*entries);
#else
    const uint32_t *entries = td_core_events;
    unsigned hi = sizeof(td_core_events) / sizeof(*entries);
#endif
    unsigned lo = 1;
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (entries[m] < (uint32_t)behavior)
            lo = m + 1;
        else if (entries[m] > (uint32_t)behavior)
            hi = m;
        else
            return true;
    }
    return false;
}

static inline const TdVolley *td_volley(int32_t behavior) {
    if (behavior <= 0)
        return NULL;
    unsigned lo = 1, hi = sizeof(td_volleys) / sizeof(td_volleys[0]);
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (td_volleys[m].behavior < (uint32_t)behavior)
            lo = m + 1;
        else if (td_volleys[m].behavior > (uint32_t)behavior)
            hi = m;
        else
            return td_volleys + m;
    }
    return NULL;
}

_Static_assert(TD_PROGRESS_COUNT > 0 && TD_PROGRESS_COUNT < 64
                   && TD_PROGRESS_COUNT >= TD_COUNT_CONTRACTS && TD_COUNT_CONTRACTS > 0
                   && !(TD_PROGRESS_MASK >> TD_PROGRESS_COUNT),
               "campaign mask width");

static inline uint16_t td_mission_at(unsigned slot) {
    return slot < TD_PROGRESS_COUNT ? td_progress_ids[slot] : 0;
}

/* Only the lookup index is sorted by mission ID. The saved bit position
   stays fixed even when a new mission sorts before this one. */
static inline uint64_t td_progress_bit(int32_t mission) {
    if (mission <= 0 || mission > UINT16_MAX)
        return 0;
    unsigned a = 0, b = TD_COUNT_CONTRACTS;
    while (a < b) {
        unsigned m = a + (b - a) / 2, slot = td_progress_by_id[m];
        int32_t id = td_mission_at(slot);
        if (id == mission)
            return UINT64_C(1) << slot;
        if (id < mission)
            a = m + 1;
        else
            b = m;
    }
    return 0;
}

/* Boundary of the reviewed retail campaign domain, not the complete
   range of all MissionParam IDs. Never classify training as a sortie. */
static inline bool td_unlisted_story(uint32_t id) {
    return id >= 2000 && id < 9000 && !td_progress_bit((int32_t)id);
}
#endif
