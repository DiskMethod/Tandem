#ifndef TANDEM_ENCOUNTER_VIEW_H
#define TANDEM_ENCOUNTER_VIEW_H
#include "game/vital.h"
#include <math.h>
#include <string.h>

enum { ENEMY_TYPE = 0x3833bb8, BATTLE_BLOCK_TYPE = 0x383b560, BATTLE_MAPS = 326 };

/* A model name can be shared by several actors. Require a consistent full placement label and
 * independently verify the model, even when one copy of the label is shortened. */
static inline bool call_number(TandemRead read, uintptr_t data, size_t which, int32_t *out) {
    uintptr_t text, check;
    uint64_t size[2];
    uint16_t value[11];
    if (!GET(data, which + 0x98, size) || size[0] != 10 || size[1] < size[0] || size[1] > 1024
        || !GET(data, which + 0x88, text) || !GET(text, 0, value) || value[0] != 'c'
        || value[5] != '_' || value[10] || !GET(data, which + 0x88, check) || check != text)
        return false;
    int32_t id = 0;
    for (unsigned j = 1; j < 10; j++) {
        if (j == 5)
            continue;
        if (value[j] < '0' || value[j] > '9')
            return false;
        id = id * 10 + (value[j] - '0');
    }
    *out = id;
    return true;
}

static inline int32_t enemy_placement(TandemRead read, uintptr_t actor, uintptr_t modules,
                                      unsigned expected_model) {
    uintptr_t data, owner;
    int32_t model, a, b;
    uint64_t size[2];
    uintptr_t label, check;
    uint16_t prefix[6];
    if (!GET(modules, 0, data) || !GET(data, 8, owner) || owner != actor || !GET(actor, 0x8c, model)
        || model <= 0 || model > 9999 || !call_number(read, data, 0x2d0, &b)
        || (expected_model ? (unsigned)model != expected_model : b / 10000 != model)
        || !GET(data, 0x1b8 + 0x98, size))
        return -1;
    if (size[0] == 10)
        return call_number(read, data, 0x1b8, &a) && a == b ? b : -1;
    if (size[0] != 5 || size[1] != 63 || !GET(data, 0x1b8 + 0x88, label) || label != data + 0x1b8
        || !GET(label, 0, prefix) || prefix[0] != 'c' || prefix[5]
        || !GET(data, 0x1b8 + 0x88, check) || check != label)
        return -1;
    for (int i = 4; i > 0; i--, model /= 10)
        if (prefix[i] != '0' + model % 10)
            return -1;
    return b;
}

static inline int32_t enemy_call(TandemRead read, uintptr_t actor, uintptr_t modules) {
    return enemy_placement(read, actor, modules, 0);
}

/* The mission pool is not a member of the 63B0 collection. A sorted
   entry and a matching direct lookup must name the same local bucket.
   Never assume the current index key or the bucket's own +8 field. */
typedef struct {
    uintptr_t manager, primary, directory, end, lookup, limit;
    uint32_t count;
} ActiveMaps;

typedef struct {
    uintptr_t bucket;
    uint32_t index, key, map;
} ActiveArea;

static inline bool maps_open(TandemRead read, uintptr_t manager, uintptr_t primary,
                             ActiveMaps *out) {
    ActiveMaps maps = {.manager = manager, .primary = primary};
    uintptr_t actor;
    if (!GET(manager, 0xa5a0, actor) || actor != primary || !valid(actor)
        || !GET(manager, 0xa558, maps.count) || !maps.count || maps.count > BATTLE_MAPS
        || !GET(manager, 0xa568, maps.directory) || !GET(manager, 0xa570, maps.end)
        || !valid(maps.directory) || maps.end < maps.directory || (maps.end - maps.directory) % 24
        || (maps.end - maps.directory) / 24 < maps.count
        || (maps.end - maps.directory) / 24 > BATTLE_MAPS || !GET(manager, 0xa588, maps.lookup)
        || !GET(manager, 0xa590, maps.limit) || !valid(maps.lookup) || maps.limit < maps.lookup
        || (maps.limit - maps.lookup) % 8 || (maps.limit - maps.lookup) / 8 > BATTLE_MAPS)
        return false;
    *out = maps;
    return true;
}

static inline bool maps_same(uintptr_t image, TandemRead read, const ActiveMaps *maps) {
    ActiveMaps end;
    uintptr_t manager;
    return GET(image, AC6_CHARS_RVA, manager) && manager == maps->manager
           && maps_open(read, manager, maps->primary, &end) && end.count == maps->count
           && end.directory == maps->directory && end.end == maps->end && end.lookup == maps->lookup
           && end.limit == maps->limit;
}

static inline bool map_get(uintptr_t image, TandemRead read, const ActiveMaps *maps, unsigned i,
                           ActiveArea *out) {
    ActiveArea a = {.index = i, .map = UINT32_MAX};
    uintptr_t again, type;
    uint32_t id;
    if (i >= maps->count || !GET(maps->directory, i * 24, a.bucket) || !valid(a.bucket)
        || !GET(maps->directory, i * 24 + 8, a.key) || a.key >= (maps->limit - maps->lookup) / 8
        || !GET(maps->lookup, a.key * 8, again) || again != a.bucket)
        return false;
    if ((a.bucket < maps->manager + 0x6538 || a.bucket > maps->manager + 0x6640)
        && GET(a.bucket - 0x78, 0, type) && type == image + BATTLE_BLOCK_TYPE
        && GET(a.bucket - 0x78, 0x10, id) && id != UINT32_MAX && GET(a.bucket, 0, type)
        && type == image + AC6_PLAYER_BUCKET_TYPE)
        a.map = id;
    *out = a;
    return true;
}

static inline bool map_same(uintptr_t image, TandemRead read, const ActiveMaps *maps,
                            const ActiveArea *before) {
    ActiveArea a;
    return map_get(image, read, maps, before->index, &a) && a.bucket == before->bucket
           && a.key == before->key && a.map == before->map;
}
#endif
