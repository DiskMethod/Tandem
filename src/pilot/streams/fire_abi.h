#ifndef TANDEM_NR2_FIRE_ABI
#define TANDEM_NR2_FIRE_ABI
/* Local-only network-projectile projection, not AC6's local weapon path.
   A peer can never supply this object, the owner, a target, behavior/damage
   data, a group handle or the reuse pointer. No session objects are needed. */
#include "pilot/streams/fire_stream.h"
#include "pilot/streams/fire_status.h"
#include <string.h>

typedef struct {
    uint64_t actor;
    int32_t behavior, attack, which, projectile, alternate, muzzle;
    uint64_t target;
    int32_t hand, multi, node;
    uint32_t flags;
    unsigned char reserved[8];
    float pose[12];
    uintptr_t resource;
    float part[2];
    uint8_t slot, pad[63];
    int32_t port, range, tail[2];
} NrLocal;

typedef struct {
    uint8_t data[0xd0];
} NrNative;

typedef struct {
    uint8_t data[0xe0];
} NrPoint;

typedef struct {
    uint8_t data[0x720];
} NrResolved;

_Static_assert(sizeof(NrLocal) == 0xd0 && offsetof(NrLocal, projectile) == 0x14
                   && offsetof(NrLocal, pose) == 0x40 && offsetof(NrLocal, resource) == 0x70
                   && offsetof(NrLocal, slot) == 0x80 && offsetof(NrLocal, port) == 0xc0,
               "local source");

typedef struct {
    uintptr_t image, actor, manager;
    uint64_t owner;
    uint32_t previous;
    uint8_t dispatch, reuse;
} NrBinding;

static inline uint32_t nr_source_tag(uint32_t ordinal) {
    /* Session-local correlation only. Valid low pool bits, no special class
       bits. This is not the local group's key and not a pointer or player. */
    return (ordinal & 1023u) | (((ordinal >> 10) + 1u) << 14);
}

static inline uint32_t nr_j(const uint8_t *p) {
    uint32_t n;
    memcpy(&n, p, sizeof(n));
    return n;
}

static inline uint64_t nr_q(const uint8_t *p) {
    uint64_t n;
    memcpy(&n, p, sizeof(n));
    return n;
}

static inline bool nr_match_floats(const uint8_t *p, const float *v, unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        float f;
        memcpy(&f, p + i * 4, sizeof(f));
        if (!(fabsf(f - v[i]) <= .025f))
            return false;
    }
    return true;
}

static inline bool nr_subject(uintptr_t image, uintptr_t actor, uint64_t handle) {
    _Alignas(16) uint64_t mapped = UINT64_MAX, result = UINT64_MAX;
    if (!actor || !image || (uint32_t)handle == UINT32_MAX)
        return false;
    uint64_t *ptr = ((uint64_t *(*)(uint64_t *, uint64_t))(image + 0x114ecd0))(&mapped, handle);
    return ptr == &mapped && mapped != UINT64_MAX
           && ((uintptr_t (*)(const uint64_t *))(image + 0x114ee10))(&mapped) == actor
           && ((uint64_t *(*)(const uint64_t *, uint64_t *, uint8_t))(image + 0x114f020))(
                  &mapped, &result, 0)
                  == &result
           && result == handle;
}

/* All entry sites are signature-checked separately. The caller supplies an
   already validated and rebased geometry for a sole owned guest. The default
   path is PREVIEW: no game group is allocated. All native temporaries and
   target references have exactly one matching destruction on all paths. */
static inline enum NrFireStep nr_project(const NrBinding *id, const NrGeometry *g, uint32_t *out) {
    if (!id || !out || !g || !g->series || g->series > 1048575 || g->mount < NR_RIFLE
        || g->mount > NR_LAST_PORT || g->aim > NR_POINT || (!g->aim && g->mount != NR_RIFLE))
        return NF_NONE;
    uintptr_t b = id->image;
    *out = UINT32_MAX;
    if (!nr_subject(b, id->actor, id->owner))
        return NF_OWNER;
    _Alignas(16) NrLocal source = {0};
    _Alignas(16) NrNative ref = {0}, msg = {0};
    _Alignas(16) NrPoint point = {0};
    _Alignas(16) NrResolved resolved = {0};
    _Alignas(16) float aim[4];
    unsigned rack = g->mount != NR_RIFLE, port = rack ? g->mount - NR_RACK : 0, hand = rack ? 3 : 1;
    enum NrFireStep step = NF_SOURCE;

    ((void (*)(NrLocal *))(b + 0x675530))(&source);
    if (source.actor != UINT64_MAX || source.target != UINT64_MAX || source.resource
        || source.attack != -1 || source.which || source.alternate != -1 || source.slot != 255)
        goto done;
    source.actor = id->owner;
    source.behavior = rack ? 130210000 : 110110000;
    source.projectile = rack ? 30210000 : 10110000;
    source.muzzle = rack ? 11300 + (int32_t)port : 10300;
    source.hand = (int32_t)hand;
    source.multi = 1;
    source.node = 2;
    source.slot = (uint8_t)hand;
    source.port = (int32_t)port;
    /* Pilot release: group bits 2e4 and 2ea on, 2e5..2e9 off.
       Keep authored active-weapon resolution, no artificial target handle. */
    source.flags = 9;
    memcpy(source.pose, g->pose, sizeof(source.pose));
    memcpy(aim, g->point, sizeof(aim));
    if (g->aim)
        ((void (*)(NrPoint *, const float *))(b + 0x6841d0))(&point, aim);
    else
        ((void (*)(NrPoint *))(b + 0x684570))(&point);
    step = NF_TARGET;
    if (point.data[0] != (g->aim ? 4 : 0))
        goto clear_point;
    /* Construct a private native metadata holder for this projection.
       No local-fire submission, input emulation or global queue changes. */
    ((void (*)(NrNative *))(b + 0x675a80))(&ref);
    uint32_t tag = nr_source_tag(g->series);
    ((void (*)(NrNative *, const NrLocal *, const NrPoint *, uint32_t, const void *))(
        b + 0x675850))(&msg, &source, &point, tag, ref.data + 0x80);
    const uint8_t *p = msg.data;
    step = NF_LOOKUP;
    if (p[8] != point.data[0] || nr_j(p + 0x28) != tag
        || nr_j(p + 0x30) != (uint32_t)source.projectile || nr_j(p + 0xc4) == UINT32_MAX
        || (g->aim && nr_j(p + 0xc4) != nr_j(p + 0x18)))
        goto clear_msg;
    step = NF_OWNER;
    uint64_t local = UINT64_MAX;
    if (((uintptr_t (*)(const void *))(b + 0x114ee10))(p) != id->actor
        || ((uint64_t *(*)(const void *, uint64_t *, uint8_t))(b + 0x114f020))(p, &local, 0)
               != &local
        || local != id->owner)
        goto clear_msg;
    step = NF_VALID;
    if (!((uint8_t (*)(const NrNative *))(b + 0x677320))(&msg))
        goto clear_msg;

    /* Use the remote weapon graph with the sender's aim point. A second local lock would change the
     * direction. */
    step = NF_EXPAND;
    NrResolved *r =
        ((NrResolved * (*)(NrResolved *, const NrNative *))(b + 0x674b20))(&resolved, &msg);
    const uint8_t *q = resolved.data;
    if (r != &resolved || nr_q(q + 0x10) != id->owner || nr_j(q) != (uint32_t)source.behavior
        || nr_j(q + 4) != (uint32_t)source.projectile || nr_j(q + 8) != (uint32_t)source.muzzle
        || nr_j(q + 0x1c) != UINT32_MAX || nr_j(q + 0x20) || nr_j(q + 0x24) != UINT32_MAX
        || q[0x628] != hand || nr_j(q + 0x62c) != hand || nr_j(q + 0x640) != port
        || nr_j(q + 0x644) != tag || q[0x2ea])
        goto clear_expansion;
    step = NF_GEOMETRY;
    if (!nr_match_floats(q + 0x5f0, source.pose, 12) || q[0x120] != point.data[0]
        || (g->aim && memcmp(q + 0x184, point.data + 0x64, 16)))
        goto clear_expansion;
    if (!id->dispatch) {
        step = NF_PREVIEW;
        goto clear_expansion;
    }

    /* Only for a separately verified local manager. Never call the local
       attack dispatcher, never write ammo, lock, bullet, HP or hit records. */
    step = NF_REMOTE;
    if (!id->manager)
        goto clear_expansion;
    uint32_t prior = id->previous;
    uint32_t *result = ((uint32_t *(*)(uintptr_t, uint32_t *, const NrResolved *, uint32_t *,
                                       uint8_t, int32_t, int32_t))(b + 0x6a9ba0))(
        id->manager, out, &resolved, id->reuse ? &prior : NULL, 1, -1, -1);
    if (result == out && *out != UINT32_MAX)
        step = NF_ACCEPTED;

clear_expansion:
    ((void (*)(NrResolved *))(b + 0x675d70))(&resolved);
clear_msg:
    ((void (*)(NrNative *, NrNative *))(b + 0x6a2c00))(&msg, &msg + 1);
    ((void (*)(NrNative *, NrNative *))(b + 0x6a2c00))(&ref, &ref + 1);
clear_point:
    ((void (*)(NrPoint *))(b + 0x6829c0))(&point);
done:
    ((void (*)(NrLocal *))(b + 0x675e40))(&source);
    return step;
}
#endif
