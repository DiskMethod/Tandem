#ifndef TANDEM_STATION_DIRECTORY_H
#define TANDEM_STATION_DIRECTORY_H
#include "content/tables/world/station_families.h"

/* the immutable campaign roster is the domain, not a set of test
   subjects. A placement is distinct from an active replica, which is
   distinct from a schedulable authority command. Nothing here selects
   a controller or grants access to an absent, hidden or inactive actor. */
enum { OR_SEATS = TD_MAP_SEATS, OR_CORE = 4, OR_ROWS = 8, OR_NORMAL = 12, OR_LIVE = 20 };

_Static_assert(OR_LIVE == OR_CORE + 4 * (OR_ROWS - OR_CORE) && OR_SEATS % 64 == 0,
               "replica budget");

typedef struct {
    uint16_t first, count;
} ORMap;

static inline ORMap or_map(int32_t mission) {
    const WRoute *route = w_route(mission);
    if (!route)
        return (ORMap){0};
    uint32_t id =
        0x01000000u | ((unsigned)route->mst / 100) << 16 | ((unsigned)route->mst % 100) << 8;
    int j = w_map(id);
    if (j < 0)
        return (ORMap){0};
    const WMap *map = w_maps + j;
    if (!map->count || map->count > OR_SEATS || (unsigned)map->first + map->count > W_MAX)
        return (ORMap){0};
    return (ORMap){map->first, map->count};
}

static inline int or_seat(ORMap map, unsigned i) {
    if (i >= W_MAX || i < map.first || i - map.first >= map.count || i - map.first >= OR_SEATS
        || !w_slots[i])
        return -1;
    return (int)(i - map.first);
}

static inline int od_ordinal(int32_t mission, unsigned i) {
    return or_seat(or_map(mission), i);
}

static inline bool or_accept(ORMap map, unsigned i, uint64_t role) {
    if (role <= W_PARTNER)
        return true;
    int other = w_find(role);
    return other >= 0 && (unsigned)other != i && or_seat(map, (unsigned)other) >= 0;
}
#endif
