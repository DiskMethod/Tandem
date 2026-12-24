/* Read-only animation landmarks; movement and pose are separate observations. */
#include "game/pose.h"
#include "game/reader.h"
#include <math.h>
#include <string.h>

/* The first handle has 16 slots. The independent playback directory has at most 32 groups. */
enum { LAYERS = 32, BANK = 0x39c90, HANDLE_SLOTS = 16, MAX_GROUPS = 32 };

/* Only this private, short-lived comparison contains addresses. */
typedef struct {
    uintptr_t component, modules, act, selector, layers, slots;
    uint64_t body;
    uintptr_t slot[LAYERS], alternate[LAYERS];
    uint32_t handle[LAYERS], key[LAYERS];
    int32_t id[LAYERS], preferred;
    uint32_t index, active, bank;
} Layers;

typedef struct {
    uintptr_t directory, groups, entries, clip, player;
    uint32_t count, group;
    float time;
} Clock;

static bool points(TandemRead read, uintptr_t p, unsigned offset, uintptr_t value) {
    uintptr_t actual;
    return GET(p, offset, actual) && actual == value;
}

static bool snapshot_for(bool npc, uintptr_t image, TandemRead read, uintptr_t actor, Layers *s) {
    memset(s, 0, sizeof(*s));
    if (!points(read, actor, 0, image + (npc ? 0x3833bb8u : AC6_PLAYER_TYPE))
        || !GET(actor, 8, s->body) || !GET(actor, 0x80, s->component)
        || !points(read, s->component, 0, image + (npc ? 0x37dc308u : AC6_PLAYER_COMPONENT))
        || !points(read, s->component, 0x10, actor) || !GET(actor, 0x320, s->modules)
        || !GET(s->modules, 0x28, s->act) || !points(read, s->act, 0, image + 0x37ff2d8)
        || !points(read, s->act, 8, actor) || !GET(s->modules, 0xc8, s->selector)
        || !points(read, s->selector, 0, image + 0x37fc628) || !points(read, s->selector, 8, actor)
        || !GET(s->selector, 0x158, s->preferred) || !GET(s->selector, 0x15c, s->index)
        || !GET(s->component, 0x20, s->layers) || !GET(s->act, BANK, s->bank))
        return false;
    if (s->layers && !GET(s->layers, 0x1608, s->slots))
        return false;

    for (unsigned i = 0; i < LAYERS; ++i) {
        uint32_t bit = UINT32_C(1) << i;
        /* For layers 7 through 29 check the embedded bank first. Stopped entries can retain old
         * IDs, so require the active bit as well. */
        if ((s->bank & bit) && i >= 7 && i <= 29) {
            if (!GET(s->act, BANK + 4 + i * 0x14, s->id[i]) || s->id[i] < 0)
                return false;
        } else {
            s->bank &= ~bit;
            if (!s->slots)
                continue;
            uint32_t h, check;
            uintptr_t entry;
            if (!GET(s->layers, i * 0xb0 + 4, h))
                return false;
            unsigned n = h & 0xffff;
            if (n >= HANDLE_SLOTS)
                continue;
            if (!GET(s->slots, 8 + n * 8, entry))
                return false;
            if (!entry)
                continue;
            if (!GET(entry, 0, check))
                return false;
            if (check != h)
                continue; /* a low-word index is not ownership */
            if (!GET(s->layers, i * 0xb0, s->id[i]))
                return false;
            if (s->id[i] < 0)
                continue;
            if (!GET(entry, 0x3c0, s->key[i]))
                return false;
            if (s->key[i] == UINT32_MAX) {
                /* The alternate animation object can exist without a clock. */
                if (!GET(entry, 0x3b8, s->alternate[i]))
                    return false;
                if (!valid(s->alternate[i]))
                    continue;
            }
            s->slot[i] = entry;
            s->handle[i] = h;
        }
        s->active |= bit;
    }
    return true;
}

static bool snapshot(uintptr_t b, TandemRead read, uintptr_t p, Layers *layers) {
    return snapshot_for(false, b, read, p, layers);
}

bool pose_empty(uintptr_t image, TandemRead read, uintptr_t actor) {
    Layers a, b;
    return valid(image) && read && snapshot(image, read, actor, &a) && !a.active
           && snapshot(image, read, actor, &b) && !memcmp(&a, &b, sizeof(a));
}

/* Resolve time only for the selected layer. An unavailable playback clock
   must not be confused with either a frozen pose or a missing nominal ID. */
static bool clock_view(TandemRead read, const Layers *s, unsigned i, Clock *c) {
    memset(c, 0, sizeof(*c));
    if (s->bank & (UINT32_C(1) << i))
        return GET(s->act, BANK + 0x14 + i * 0x14, c->time);
    uint32_t key = s->key[i], index = key & 0xffff;
    if (key == UINT32_MAX || !GET(s->layers, 0x1600, c->directory)
        || !GET(c->directory, 4, c->count) || !c->count || c->count > MAX_GROUPS
        || !GET(c->directory, 0x10, c->groups) || !valid(c->groups))
        return false;
    for (unsigned j = 0; j < c->count; ++j) {
        uintptr_t group = c->groups + 0x98 * j;
        uint32_t count, check;
        if (!GET(group, 0x18, count))
            return false;
        if (index >= count)
            continue;
        if (!GET(group, 0x10, c->entries))
            return false;
        if (!c->entries)
            continue;
        if (!GET(c->entries, index * 8, c->clip))
            return false;
        if (!c->clip)
            continue;
        if (!GET(c->clip, 0, check))
            return false;
        if (check != key)
            continue;
        c->group = j;
        return GET(c->clip, 8, c->player) && GET(c->player, 0x18, c->time);
    }
    return false;
}

static bool sample_for(bool npc, uintptr_t image, TandemRead read, uintptr_t actor,
                       PoseSample *out) {
    if (!out)
        return false;
    *out = (PoseSample){0};
    Layers a, b;
    if (!valid(image) || !read || !snapshot_for(npc, image, read, actor, &a) || !a.active)
        return false;
    /* Prefer the engine's validated selector; otherwise layer zero or
       the first active layer. This is not a blend-weight ranking. */
    unsigned chosen = a.index;
    if (chosen >= LAYERS || !(a.active & (UINT32_C(1) << chosen)) || a.preferred != a.id[chosen]
        || (a.bank & (UINT32_C(1) << chosen))) {
        chosen = 0;
        while (!(a.active & (UINT32_C(1) << chosen)))
            ++chosen;
    }
    Clock before, after;
    bool timed = clock_view(read, &a, chosen, &before) && isfinite(before.time) && before.time >= 0
                 && clock_view(read, &a, chosen, &after)
                 && !memcmp(&before, &after, sizeof(before));
    if (!snapshot_for(npc, image, read, actor, &b) || memcmp(&a, &b, sizeof(a)))
        return false;

    /* A change hint only. No pointers, slot handles or continuously
       advancing time values enter the fingerprint. */
    uint32_t hash = UINT32_C(2166136261) ^ a.active;
    for (unsigned i = 0; i < LAYERS; ++i)
        if (a.active & (UINT32_C(1) << i))
            hash = (hash ^ (uint32_t)a.id[i]) * UINT32_C(16777619);
    *out = (PoseSample){.layer = (int32_t)chosen,
                        .clip = a.id[chosen],
                        .active = a.active,
                        .fingerprint = hash,
                        .timed = timed,
                        .playback = timed ? before.time : 0};
    return true;
}

bool pose_sample(uintptr_t b, TandemRead read, uintptr_t p, PoseSample *s) {
    return sample_for(false, b, read, p, s);
}

bool od_pose_sample(uintptr_t b, TandemRead read, uintptr_t p, PoseSample *s) {
    return sample_for(true, b, read, p, s);
}
