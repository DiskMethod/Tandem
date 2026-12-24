#ifndef TANDEM_VITAL_H
#define TANDEM_VITAL_H
#include "game/reader.h"
#include <string.h>

enum { VITAL_TYPE = 0x38067b8 };

typedef struct {
    int32_t current, maximum, base, other;
} Vital;

static inline bool vital_read(uintptr_t image, TandemRead read, uintptr_t actor, unsigned type,
                              Vital *out) {
    uintptr_t head, modules, data, owner, still;
    uint64_t id, again;
    Vital a, b;
    if (!GET(actor, 0, head) || head != image + type || !GET(actor, 8, id)
        || (uint32_t)id == UINT32_MAX || !GET(actor, 0x320, modules) || !GET(modules, 0, data)
        || !GET(data, 0, head) || head != image + VITAL_TYPE || !GET(data, 8, owner)
        || owner != actor || !GET(data, 0x278, a) || a.maximum <= 0 || a.maximum > 10000000
        || a.current < 0 || a.current > a.maximum || !GET(data, 0x278, b)
        || memcmp(&a, &b, sizeof(a)) || !GET(modules, 0, still) || still != data
        || !GET(actor, 0x320, still) || still != modules || !GET(actor, 8, again) || again != id)
        return false;
    if (b.base < 0 || b.base > 10000000)
        b.base = -1;
    if (b.other < 0 || b.other > 10000000)
        b.other = -1;
    *out = b;
    return true;
}

#endif
