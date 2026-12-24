#ifndef TANDEM_LAUNCH_VIEW_H
#define TANDEM_LAUNCH_VIEW_H
/* Read-only in-process shot evidence. Do not enumerate arbitrary objects,
   serialize addresses, or consider a chamber debit a spawned projectile. */
#include "game/reader.h"
#include <math.h>
#include <string.h>

#include "game/launch_layout.h"

typedef struct {
    uintptr_t manager, group;
    uint64_t owner;
    uint32_t serial;
    uint8_t hand;
    int32_t behavior, bullet, dummy, attack, which, alternate, node, part[2], lock, units;
    uint8_t bits[7];
    float pose[12], velocity[4];
} LaunchView;

static bool group_identity(TandemRead read, uintptr_t manager, uintptr_t group, uint32_t serial) {
    uint32_t ordinal = serial & 0x3fff;
    if (ordinal == 0x3ffe)
        return true; /* linked overflow slot */
    uintptr_t base;
    return ordinal < CAP_GROUPS && GET(manager, 0x20, base) && valid(base)
           && group == base + GROUP_BYTES * (uintptr_t)ordinal;
}

static bool launch_read(TandemRead read, uintptr_t mgr, uintptr_t group, uint64_t actor,
                        LaunchView *s) {
    uint8_t flags;
    uintptr_t p = group + 0x480;
    s->group = group;
    s->manager = mgr;
    if (!GET(group, 0x434, flags) || !(flags & 1) || !GET(group, 0x418, s->serial)
        || s->serial == UINT32_MAX || !group_identity(read, mgr, group, s->serial)
        || !GET(p, 0x10, s->owner) || s->owner != actor || !GET(p, 0, s->behavior)
        || !GET(p, 4, s->bullet) || !GET(p, 8, s->dummy) || !GET(p, 0x1c, s->attack)
        || !GET(p, 0x20, s->which) || !GET(p, 0x24, s->alternate) || !GET(p, 0x2e0, s->node)
        || !GET(p, 0x2e4, s->bits) || !GET(p, 0x5f0, s->pose) || !GET(p, 0x620, s->part)
        || !GET(p, 0x628, s->hand) || !GET(p, 0x62c, s->lock) || !GET(p, 0x630, s->velocity)
        || !GET(p, 0x640, s->units))
        return false;
    if (s->bullet < 0 || s->bullet >= 1000000000 || s->behavior < -1 || s->behavior >= 1000000000)
        return false;
    for (unsigned i = 0; i < 12; i++)
        if (!isfinite(s->pose[i]) || fabs(s->pose[i]) > 1000000)
            return false;
    for (unsigned i = 0; i < 4; i++)
        if (!isfinite(s->velocity[i]) || fabs(s->velocity[i]) > 1000000)
            return false;
    return true;
}

/* When count>0 check the head handle of the group against the entire
   64-bit handle from the selected 0x1920 projectile record. */
static inline bool launch_instance(TandemRead read, const LaunchView *s, uint32_t *count) {
    uintptr_t pool;
    uint64_t key, match, again;
    uint32_t serial;
    if (!GET(s->group, 0x420, *count) || !*count || *count > 128 || !GET(s->group, 0x18, key)
        || (key & 0x3fff) >= CAP_GROUPS || !GET(s->manager, 0, pool) || !valid(pool)
        || !GET(pool, (key & 0x3fff) * SHOT_BYTES + 8, match) || match != key
        || !GET(s->group, 0x18, again) || key != again || !GET(s->group, 0x418, serial)
        || serial != s->serial)
        return false;
    return true;
}

/* The pool index is only a hint. Recheck the full ID and bound the walk even during teardown. */
static inline bool launch_newest(uintptr_t image, TandemRead read, uintptr_t actor, uint32_t serial,
                                 LaunchView *out) {
    uintptr_t mgr, head, b, again, type;
    uint64_t handle, check;
    if (!GET(actor, 0, type) || type != image + AC6_PLAYER_TYPE || !GET(actor, 8, handle)
        || (uint32_t)handle == UINT32_MAX || !GET(image, AC6_BULLET_RVA, mgr)
        || !GET(mgr, 0x28, head))
        return false;
    b = head;
    for (unsigned n = 0; n < LAUNCH_SCAN && valid(b); n++) {
        uint64_t owner;
        uint32_t id;
        if (!GET(b, 0x490, owner) || !GET(b, 0x418, id))
            return false;
        if (owner == handle && (serial == UINT32_MAX || id == serial)) {
            LaunchView a = {0}, c = {0};
            if (!launch_read(read, mgr, b, handle, &a) || a.serial != id
                || !launch_read(read, mgr, b, handle, &c) || memcmp(&a, &c, sizeof(c))
                || !GET(actor, 8, check) || check != handle || !GET(mgr, 0x28, again)
                || again != head || !GET(image, AC6_BULLET_RVA, again) || again != mgr)
                return false;
            *out = c;
            return true;
        }
        uintptr_t next;
        if (!GET(b, 0, next) || next == b)
            return false;
        b = next;
    }
    return false;
}
#endif
