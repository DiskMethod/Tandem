#ifndef TANDEM_LOOK_H
#define TANDEM_LOOK_H

#include "game/reader.h"
#include <math.h>
#include <string.h>

/* The animation target is a homogeneous point in the local map, not
   the AC's yaw, a trigger, a lock handle or a projectile transform.
   The payload is relative to the sender's feet. Reconstruct at the
   guest's actual feet so a map recenter cannot swing the gun around. */
static inline bool look_encode(const int32_t origin[3], const float point[4], int16_t out[3]) {
    double v[3], n = 0;
    memset(out, 0, 3 * sizeof(*out));
    if (point[3] != 1.f || (!point[0] && !point[1] && !point[2]))
        return false;
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(point[i]) || fabs(point[i]) > 1000000.)
            return false;
        v[i] = (point[i] * 1000. - origin[i]) * .001;
        n += v[i] * v[i];
    }
    if (n < 100. || n > 100000000.)
        return false;
    double scale = n > 2990. * 2990. ? 29900. / sqrt(n) : 10.;
    int64_t squared = 0;
    int16_t result[3];
    for (unsigned i = 0; i < 3; i++) {
        result[i] = (int16_t)lround(v[i] * scale);
        squared += (int64_t)result[i] * result[i];
    }
    if (squared < 10000 || squared > 900000000)
        return false;
    memcpy(out, result, sizeof(result));
    return true;
}

static inline bool look_controller(uintptr_t image, TandemRead read, uintptr_t actor,
                                   uintptr_t expected, uintptr_t *out) {
    uintptr_t component, control, effective, type, owner;
    if (!GET(actor, 0, type) || type != image + AC6_PLAYER_TYPE || !GET(actor, 0x4710, control)
        || !GET(control, 0, type) || type != image + expected || !GET(control, 0x170, owner)
        || owner != actor || !GET(actor, 0x80, component) || !GET(component, 0, type)
        || type != image + AC6_PLAYER_COMPONENT || !GET(component, 0x10, owner) || owner != actor
        || !GET(component, 0x6b8, effective) || (!effective && !GET(component, 0x58, effective))
        || effective != control)
        return false;
    *out = control;
    return true;
}

#endif
