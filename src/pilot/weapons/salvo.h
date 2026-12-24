#ifndef TANDEM_CAMPAIGN_SALVO_H
#define TANDEM_CAMPAIGN_SALVO_H
#include "pilot/weapons/launch.h"
#include "content/profile.h"
#include <math.h>
#include <string.h>

/* One reliable delivery per physical release. Acquired by observing the
   complete live pool keys, not by sampling a button, ammo, animation or
   current projectiles count. There is no wire field for hit, damage, raw
   attack, native serial, lock handle or executable data. A behavior only
   selects a member of the receiver's local, loadout-specific relation. */
enum {
    CS_PILOT = 1,
    CS_PARTNER = 2,
    CS_NPC = 3,
    CS_LOCAL = 0,
    CS_OTHER = 1,
    CS_BATCH = 14,
    CS_QUEUE = 192,
    CS_SERIES = 1048575,
    CS_KEY_BITS = 0x3fff,
    CS_NONE = 0,
    CS_ACTOR = 1,
    CS_FREE = 4,
    CS_GROUND = 5,
    CS_AIM = 1,
    CS_OFFSET = 2,
    CS_WEAPON = 4,
    CS_EXTRA = 8,
    CS_NO_MOUNT = 255,
    CS_VERSION = 0x12032105
};

typedef struct {
    uint64_t actor, target; /* opaque placement key; 1 and 2 are sender and recipient */
    uint64_t order;         /* confirmed NPC actuator entry and row. Matching only. */
    uint32_t serial, series;
    int32_t behavior, dummy;
    uint32_t match; /* check of local authored projectile and behavior */
    int32_t origin[3], muzzle[3], aim[3], joint[3];
    int16_t front[3], up[3], inherit[3], part[2];
    int16_t hand, node, port;
    uint8_t slot, target_kind, flags, phase_fields;
    int32_t bone;

    struct {
        uint32_t frame, phase;
    } cut; /* NPC ordering only, not an attack selector */
} CShot;

static inline WorldCut cs_cut(const CShot *shot) {
    return (WorldCut){
        .frame = shot->cut.frame, .phase = shot->cut.phase, .fields = shot->phase_fields};
}

static inline bool cs_depend(CShot *shot, const WorldCut *cut) {
    if (shot->actor < CS_NPC || !cut->frame || !world_phase_shape(cut->phase, cut->fields))
        return false;
    shot->cut.frame = cut->frame;
    shot->cut.phase = cut->phase;
    shot->phase_fields = cut->fields;
    return true;
}

typedef struct {
    uint64_t to;
    uint32_t version, count;
    CShot v[CS_BATCH];
} CSalvo;

_Static_assert(sizeof(CShot) == 136 && sizeof(CSalvo) == 1920 && offsetof(CSalvo, v) == 16,
               "salvo wire");

static inline size_t cs_bytes(unsigned n) {
    return offsetof(CSalvo, v) + sizeof(CShot) * n;
}

static inline uint32_t cs_tag(int32_t behavior, int32_t bullet) {
    uint32_t value = (uint32_t)behavior * 0x9e3779b1u ^ (uint32_t)bullet * 0x85ebca6bu;
    value ^= value >> 15;
    value *= 0x68bc21ebu;
    value ^= value >> 13;
    return value ? value : 1;
}

static inline bool cs_xyz(int32_t *out, const float *v, const float *origin, double bound) {
    int32_t p[3];
    for (unsigned j = 0; j < 3; j++) {
        double a = (v[j] - (origin ? (double)origin[j] : 0.)) * 1000.;
        if (!isfinite(a) || fabs(a) > bound)
            return false;
        p[j] = (int32_t)llround(a);
    }
    memcpy(out, p, sizeof(p));
    return true;
}

static inline bool cs_valid(const CShot *shot) {
    if (!shot || !shot->serial || !shot->series || shot->series > CS_SERIES || shot->behavior <= 0
        || shot->behavior >= 1000000000 || !shot->match || shot->actor < CS_PILOT
        || shot->actor == CS_PARTNER || shot->actor == UINT64_MAX || shot->target == UINT64_MAX
        || shot->target == shot->actor || shot->dummy < -1 || shot->dummy > 999999
        || shot->bone < -1 || shot->bone > 999999 || shot->node < 0 || shot->node >= 100
        || shot->port < -1 || shot->port > 255 || shot->hand < -6 || shot->hand > 31
        || (shot->slot >= 20 && shot->slot != 255) || shot->target_kind > 5
        || !world_phase_shape(shot->cut.phase, shot->phase_fields)
        || (shot->actor == CS_PILOT && shot->phase_fields) || (shot->flags & ~15u))
        return false;
    if (shot->order
        && (shot->actor < CS_NPC
            || (shot->slot >= 4 && shot->slot != CS_NO_MOUNT && !td_core_action(shot->behavior))
            || !(uint32_t)shot->order || !(uint32_t)(shot->order >> 32)
            || (uint32_t)(shot->order >> 32) == UINT32_MAX))
        return false;
    bool lock = shot->target_kind > 0 && shot->target_kind < 4;
    if (lock != !!shot->target || !!(shot->flags & CS_AIM) != !!shot->target_kind
        || (!lock && ((shot->flags & CS_OFFSET) || shot->bone != -1)))
        return false;
    double nn = 0, uu = 0, dot = 0, dist = 0;
    for (int j = 0; j < 3; j++) {
        double a = shot->front[j], b = shot->up[j];
        nn += a * a;
        uu += b * b;
        dot += a * b;
        double max = shot->actor == CS_PILOT ? 250000. : 4000000.;
        if (fabs((double)shot->origin[j]) > 200000000 || fabs((double)shot->muzzle[j]) > max
            || fabs((double)shot->joint[j]) > (lock ? 2000000 : 0)
            || fabs((double)shot->aim[j]) > (shot->target_kind ? 150000000. : 0)
            || shot->inherit[j] == INT16_MIN || shot->front[j] == INT16_MIN
            || shot->up[j] == INT16_MIN)
            return false;
        dist += (double)shot->muzzle[j] * shot->muzzle[j];
    }
    return nn > 1060000000. && nn < 1085000000. && uu > 1060000000. && uu < 1085000000.
           && fabs(dot) < 9000000.
           && dist <= (shot->actor == CS_PILOT ? 250000. * 250000. : 4000000. * 4000000.);
}

static inline bool cs_salvo(const CSalvo *p, size_t n, bool receiver_host, uint64_t epoch) {
    if (!p || n < offsetof(CSalvo, v) || p->version != CS_VERSION || !p->to || p->to != epoch
        || !p->count || p->count > CS_BATCH || cs_bytes(p->count) != n)
        return false;
    for (unsigned i = 0; i < p->count; i++) {
        const CShot *shot = &p->v[i];
        if (!cs_valid(shot) || (receiver_host && shot->actor != CS_PILOT)
            || ((shot->actor == CS_PILOT) ? (shot->cut.frame || shot->cut.phase) : !shot->cut.frame)
            || (i && p->v[i - 1].serial >= shot->serial))
            return false;
    }
    return true;
}

/* Quantize normalized forward and up; the local result is an orthonormal
   muzzle frame even if the source mesh had a scale or a floating error. */
static inline bool cs_axes(CShot *shot, const float *basis) {
    double front = 0, up = 0, dot = 0;
    for (unsigned j = 0; j < 3; j++) {
        double a = basis[4 * j + 2], b = basis[4 * j + 1];
        front += a * a;
        up += b * b;
        dot += a * b;
    }
    if (!(front > .01 && front < 100 && up > .01 && up < 100
          && fabs(dot) < .005 * sqrt(front * up)))
        return false;
    for (unsigned j = 0; j < 3; j++) {
        shot->front[j] = (int16_t)lround(basis[4 * j + 2] * 32767. / sqrt(front));
        shot->up[j] = (int16_t)lround(basis[4 * j + 1] * 32767. / sqrt(up));
    }
    return true;
}

typedef struct {
    float matrix[12], point[4], velocity[4], joint[4], part[2];
} CTransform;

static inline bool cs_transform(const CShot *shot, const float center[3], CTransform *v) {
    if (!cs_valid(shot))
        return false;
    double f[3], u[3], dot = 0, n = 0, m = 0;
    *v = (CTransform){0};
    for (unsigned j = 0; j < 3; j++) {
        f[j] = shot->front[j] / 32767.;
        u[j] = shot->up[j] / 32767.;
        n += f[j] * f[j];
        dot += u[j] * f[j];
    }
    for (unsigned j = 0; j < 3; j++) {
        u[j] -= f[j] * dot / n;
        m += u[j] * u[j];
    }
    for (unsigned j = 0; j < 3; j++) {
        f[j] /= sqrt(n);
        u[j] /= sqrt(m);
        double pos = center[j] + (shot->origin[j] + (double)shot->muzzle[j]) * .001;
        double aim = center[j] + shot->aim[j] * .001;
        if (!isfinite(pos) || fabs(pos) > 100000 || !isfinite(aim)
            || (shot->target_kind && fabs(aim) > 100000))
            return false;
        v->matrix[4 * j + 3] = (float)pos;
        v->matrix[4 * j + 2] = (float)f[j];
        v->matrix[4 * j + 1] = (float)u[j];
        v->point[j] = (float)aim;
        v->joint[j] = shot->joint[j] * .001f;
        v->velocity[j] = shot->inherit[j] * .1f;
        if (j < 2)
            v->part[j] = shot->part[j] * .001f;
    }
    for (unsigned j = 0; j < 3; j++) {
        unsigned k = (j + 1) % 3, l = (j + 2) % 3;
        v->matrix[4 * j] = (float)(u[k] * f[l] - u[l] * f[k]);
    }
    v->point[3] = v->joint[3] = 1;
    return true;
}
#endif
