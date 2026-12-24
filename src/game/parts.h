#ifndef TANDEM_AC6_PARTS_H
#define TANDEM_AC6_PARTS_H
#include "game/character.h"

/* The type-specific record array is distinct from the actor bucket and the placement's type index.
 * This optional observation cannot by itself authorize a binding. */
typedef struct {
    uint32_t count, first;
    uintptr_t entries;
} Ac6PartSpan;

typedef struct {
    uint32_t part;
    uint16_t ordinal, seat;
} Ac6Origin;

static inline bool ac6_placement_source(TandemRead read, uintptr_t bucket, unsigned count,
                                        unsigned seat, uintptr_t slot, uintptr_t actor,
                                        uint64_t lifetime, Ac6Origin *out) {
    if (!read || !out || !valid(bucket) || bucket < 0x10078u || !count || count > AC6_ACTOR_SEATS
        || seat >= count || !ac6_same_actor(read, actor, slot, lifetime))
        return false;
    uintptr_t map, modules, data, source, again, entries[AC6_ACTOR_SEATS];
    Ac6PartSpan t, check;
    if (!GET(bucket - 0x78, 8, map) || !GET(map, 0x6b8, t) || !t.count || t.count > AC6_ACTOR_SEATS
        || t.first > 100000u - t.count || !GET(actor, 0x320, modules) || !GET(modules, 0, data)
        || !GET(data, 8, again) || again != actor || !GET(data, 0x28, source) || !valid(source)
        || !field(read, t.entries, 0, entries, t.count * sizeof(*entries)))
        return false;
    unsigned index = t.count;
    for (unsigned i = 0; i < t.count; i++)
        if (entries[i] == source) {
            if (index != t.count)
                return false;
            index = i;
        }
    if (index == t.count || !GET(t.entries, index * 8u, again) || again != source
        || !GET(map, 0x6b8, check) || check.first != t.first || check.count != t.count
        || check.entries != t.entries || !GET(bucket - 0x78, 8, again) || again != map
        || !GET(data, 0x28, again) || again != source || !GET(modules, 0, again) || again != data
        || !GET(actor, 0x320, again) || again != modules
        || !ac6_same_actor(read, actor, slot, lifetime))
        return false;
    *out = (Ac6Origin){t.first + index, (uint16_t)index, (uint16_t)seat};
    return true;
}
#endif
