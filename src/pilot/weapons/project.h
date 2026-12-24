#ifndef TANDEM_CAMPAIGN_PROJECT_H
#define TANDEM_CAMPAIGN_PROJECT_H
#include "pilot/weapons/salvo.h"
#include "pilot/streams/fire_abi.h"

/* Native AC6 ReceiveGroup. The only game records instantiated here are
   local temporaries. Match one verified owner and validated authored row
   BEFORE the call, a full expansion AFTER it. No peer record is copied to
   an internal game buffer. Pointers/handles originate in the local map. */
typedef struct {
    NrBinding binding;
    CTransform local;
    LaunchPermit auth;
    uint64_t target;
    uint32_t series, kind;
    int32_t bone;
    bool component, weapon, extra;
} ShotLocal;

static inline bool cs_projection_code(uintptr_t image, TandemRead read) {
    static const struct {
        uint32_t rva;
        uint64_t a, b;
    } list[] = {

#include "pilot/streams/shot_entries.inc"
    };
    for (unsigned j = 0; j < sizeof(list) / sizeof(*list); j++) {
        uint64_t data[2];
        if (!GET(image, list[j].rva, data) || data[0] != list[j].a || data[1] != list[j].b)
            return false;
    }
    return true;
}

static inline enum NrFireStep cs_project(const ShotLocal *job, uint32_t *out) {
    const NrBinding *id = &job->binding;
    uintptr_t b = id->image;
    if (!out || !b || !job->series || job->series > CS_SERIES || job->kind > 5)
        return NF_NONE;
    *out = UINT32_MAX;
    if (!nr_subject(b, id->actor, id->owner))
        return NF_OWNER;
    const LaunchPermit *p = &job->auth;
    const CTransform *g = &job->local;
    _Alignas(16) NrLocal source = {0};
    _Alignas(16) NrPoint point = {0};
    _Alignas(16) NrNative ref = {0}, msg = {0};
    _Alignas(16) NrResolved expansion = {0};
    _Alignas(16) float aim[4];
    uint32_t tag = nr_source_tag(job->series);
    uint64_t owner = UINT64_MAX;
    bool is_lock = job->kind > 0 && job->kind < 4;
    if (is_lock && (job->target == UINT64_MAX || !job->target || job->target == id->owner))
        return NF_TARGET;
    enum NrFireStep step = NF_SOURCE;
    ((void (*)(NrLocal *))(b + 0x675530))(&source);
    if (source.actor != UINT64_MAX || source.target != UINT64_MAX || source.resource
        || source.attack != -1 || source.which || source.alternate != -1 || source.slot != 255)
        goto done;
    source.actor = id->owner;
    source.behavior = p->behavior;
    source.projectile = p->projectile;
    source.muzzle = p->dummy;
    source.hand = p->lock;
    source.node = p->node;
    source.slot = p->hand == 255 ? 0 : p->hand;
    source.port = p->port;
    source.multi = 1;
    source.flags = 8u | (job->weapon ? 1u : 0) | (job->extra ? 2u : 0);
    memcpy(source.pose, g->matrix, sizeof(source.pose));
    memcpy(source.part, g->part, sizeof(source.part));
    memcpy((uint8_t *)&source + 0x90, g->velocity, 16);
    if (job->kind >= 4) {
        memcpy(aim, g->point, sizeof(aim));
        ((void (*)(NrPoint *, const float *))(b + 0x6841d0))(&point, aim);
        if (job->kind == 5 && point.data[0] == 4)
            point.data[0] = 5;
    } else {
        ((void (*)(NrPoint *))(b + 0x684570))(&point);
        if (is_lock && !point.data[0] && !nr_q(point.data + 0x10)) {
            point.data[0] = (uint8_t)job->kind;
            memcpy(point.data + 8, &job->target, 8);
            memcpy(point.data + 0x20, g->joint, 16);
            memcpy(point.data + 0x60, &job->bone, 4);
        }
    }
    step = NF_TARGET;
    if (point.data[0] != job->kind)
        goto clear_point;
    ((void (*)(NrNative *))(b + 0x675a80))(&ref);
    ((void (*)(NrNative *, const NrLocal *, const NrPoint *, uint32_t, const void *))(
        b + 0x675850))(&msg, &source, &point, tag, ref.data + 0x80);
    uint8_t *m = msg.data;
    /* Resolve the two-part target key locally. If the companion flag is set, use the target's own
     * component. No remote pointer is a valid input. */
    if (is_lock && job->component)
        m[9] = 1;
    step = NF_LOOKUP;
    if (m[8] != job->kind || nr_j(m + 0x28) != tag || nr_j(m + 0x30) != (uint32_t)p->projectile
        || nr_j(m + 0xc4) == UINT32_MAX || (job->kind >= 4 && nr_j(m + 0xc4) != nr_j(m + 0x18)))
        goto clear_msg;
    step = NF_OWNER;
    if (((uintptr_t (*)(const void *))(b + 0x114ee10))(m) != id->actor
        || ((uint64_t *(*)(const void *, uint64_t *, uint8_t))(b + 0x114f020))(m, &owner, 0)
               != &owner
        || owner != id->owner)
        goto clear_msg;
    step = NF_VALID;
    if (!((uint8_t (*)(const NrNative *))(b + 0x677320))(&msg))
        goto clear_msg;
    step = NF_EXPAND;
    NrResolved *r =
        ((NrResolved * (*)(NrResolved *, const NrNative *))(b + 0x674b20))(&expansion, &msg);
    const uint8_t *q = expansion.data;
    if (r != &expansion || nr_q(q + 0x10) != owner || nr_j(q) != (uint32_t)p->behavior
        || nr_j(q + 4) != (uint32_t)p->projectile || nr_j(q + 8) != (uint32_t)p->dummy
        || nr_j(q + 0x1c) != UINT32_MAX || nr_j(q + 0x20) || nr_j(q + 0x24) != UINT32_MAX
        || nr_j(q + 0x2e0) != (uint32_t)source.node || q[0x628] != source.slot
        || nr_j(q + 0x62c) != (uint32_t)p->lock || nr_j(q + 0x640) != (uint32_t)p->port
        || nr_j(q + 0x644) != tag || q[0x2ea])
        goto clear_expansion;
    step = NF_GEOMETRY;
    if (!nr_match_floats(q + 0x5f0, g->matrix, 12) || q[0x120] != job->kind
        || (job->kind >= 4 && memcmp(q + 0x184, point.data + 0x64, 16))
        || (is_lock && (nr_q(q + 0x128) != job->target || (job->component && !nr_q(q + 0x130)))))
        goto clear_expansion;
    if (!id->dispatch) {
        step = NF_PREVIEW;
        goto clear_expansion;
    }
    step = NF_REMOTE;
    if (id->manager) {
        uint32_t prior = id->previous;
        uint32_t *result = ((uint32_t *(*)(uintptr_t, uint32_t *, const NrResolved *, uint32_t *,
                                           uint8_t, int32_t, int32_t))(b + 0x6a9ba0))(
            id->manager, out, &expansion, id->reuse ? &prior : NULL, 1, -1, -1);
        if (result == out && *out != UINT32_MAX)
            step = NF_ACCEPTED;
    }
clear_expansion:
    ((void (*)(NrResolved *))(b + 0x675d70))(&expansion);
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
