#ifndef TANDEM_WORLD_RECORDS_H
#define TANDEM_WORLD_RECORDS_H
#include "world/world.h"
#include "content/profile.h"
#include "content/actors.h"
#include "content/mechanics.h"
#include <math.h>
#include <string.h>
#include <limits.h>

/* Domain-separated local fingerprints, not authentication tokens. Transport
   authenticates the party and its role. No run-time handle, address, entity
   number, native map ID, method or native serialized bytes go on this channel.
   The small interest packets use ordinals in the local compiled mission roster. */
typedef struct {
    uint32_t map;
    uint16_t first, count;
} WMap;

typedef struct {
    uint16_t mission, mst;
    uint32_t first;
    uint16_t count;
} WRoute;

typedef struct {
    uint16_t entity;
    uint32_t first;
    uint16_t count;
    uint8_t named;
} WSubject;

typedef struct {
    uint16_t index, mst, entity, first;
    uint8_t count, immunity;
    uint16_t floors;
    uint32_t definition;
} WPhaseRule;

typedef struct {
    uint64_t key;
    uint32_t definition;
    uint16_t index, mst, entity, bar;
} WProxy;

typedef struct {
    uint16_t mst, entity;
    uint8_t first, count;
} WGoal;

/* The proof was issued against seed. Repacking a map can change the
   flat lookup index, never the binding between that proof and its actor. */
typedef struct {
    uint16_t index, rank, seed;
    uint64_t calibration;
} WRoster;

/* Authored identity is independent of the live ordinal. Label names a
   placement within its physical map. Proof also binds the authored
   template and local entity in the compiler. Neither selects a body. */
typedef struct {
    uint64_t label, proof;
} WOrigin;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/world.inc"
#include "content/overhauls/armoury/registry.inc"
#include "content/overhauls/armoury/shots.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/world.inc"
#include "content/overhauls/inferno/registry.inc"
#include "content/overhauls/inferno/shots.inc"
#else
#include "content/tables/world/catalog.inc"
#include "content/tables/world/registry.inc"
#define td_shot_keys w_templates
#define TD_SHOT_KEYS TD_COUNT_W_TEMPLATES
#endif
#define W_COUNT(a) (sizeof(a) / sizeof(*(a)))

static inline const WRoute *w_route(int32_t mission) {
    unsigned lo = 0, hi = W_COUNT(w_routes);
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (w_routes[mid].mission < mission)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < W_COUNT(w_routes) && w_routes[lo].mission == mission ? w_routes + lo : NULL;
}

enum {
    W_MAX = W_COUNT(w_slots),
    W_MAPS = W_COUNT(w_maps),
    W_BUCKET_LIMIT = TD_MAP_SEATS,
    /* Catalog lookup only. No change to the per-tick sampling or send budgets. */
    W_HASH = W_MAX < 4096    ? 8192
             : W_MAX < 8192  ? 16384
             : W_MAX < 16384 ? 32768
             : W_MAX < 32768 ? 65536
                             : 131072,
    W_MOTION = 32,
    W_EDGE = 33,
    W_IMPACT = 34,
    W_LIMBS = 35,
    W_ARMOR = 36,
    W_PHASE = 37,
    W_TOTALS = 38,
    W_OBJECTIVE = 39,
    W_LOOKOUT = 40,
    W_NEED = 41,
    W_VERSION = 0x4e50430d,
    W_BURST = 8,
    W_CHARGES = 31,
    W_MOUNTS = 4,
    W_LANES = 46,
    W_CHANGES = 30,
    W_PENDING = 256,
    W_ACTIVE = 1,
    W_HIDDEN = 2,
    W_DEFEAT = 4,
    W_FOCUS = 8,
    W_ACS_KNOWN = 16,
    W_ACS_HELD = 32,
    W_DRAINED = 64,
    W_STEP_REPORT = 128,
    W_SETTLING = 256,
    W_NO_TARGET = 0,
    W_PLAYER = 1,
    W_PARTNER = 2,
    W_MOVER_SHIFT = 9,
    W_MOVER_MASK = 7 << W_MOVER_SHIFT,
    W_WITHDRAWN = 1 << 12, /* confirmed end of the last visible placement, NOT a hide command */
    W_PERIOD = 15,
    W_SCAN = 165,
    W_POSE_MS = 210,
    W_VITAL_MS = 600,
    W_AUTH_MS = 380,
    W_REBIND_MS = 1600
};

/* F9 keys keep the original low 12 index bits, 32-bit incarnation and
   12-bit age. The previously unused high nibble carries the rest of the
   index. Small keys are byte-identical to legacy reports. */
static inline uint64_t w_mark_key(unsigned index, uint32_t life) {
    return ((uint64_t)(index & 0xf000u) << 44) | ((uint64_t)life << 12) | (index & 0xfffu);
}

static inline uint64_t w_mix(uint64_t seed, uint32_t val) {
    return (seed ^ val) * UINT64_C(1099511628211);
}

static inline uint64_t w_tag(unsigned domain, uint32_t a, uint32_t b, uint32_t c) {
    uint64_t h = UINT64_C(14695981039346656037) ^ domain;
    return w_mix(w_mix(w_mix(h, a), b), c);
}

static inline uint64_t w_key(uint32_t map, unsigned index, uint32_t number, uint32_t param) {
    return w_mix(w_tag(1, map, index, number), param);
}

static inline bool w_template(unsigned domain, uint32_t variation, uint32_t behavior,
                              uint32_t projectile) {
    uint64_t key = w_tag(domain, variation, behavior, projectile);
    size_t lo = 0, hi = W_COUNT(td_shot_keys);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (td_shot_keys[mid] < key)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < W_COUNT(td_shot_keys) && td_shot_keys[lo] == key;
}

static inline int w_map(uint32_t id) {
    unsigned lo = 0, hi = W_MAPS;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (w_maps[mid].map < id)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < W_MAPS && w_maps[lo].map == id ? (int)lo : -1;
}

/* Dynamic populations are not the number of authored physical slots.
   Only index within the verified map span; zero is not an ordinary actor. */
static inline bool w_supported_span(unsigned map, uint32_t count) {
    return map < W_MAPS && count && count <= W_BUCKET_LIMIT && w_maps[map].count == count;
}

static inline unsigned w_model(unsigned index) {
    /* The offline compiler also checks the binding in the high bits. */
    return index < W_MAX ? (unsigned)(w_forms[index] & 0x3fffu) : UINT16_MAX;
}

static inline uint64_t w_placement_key(unsigned map, unsigned local) {
    if (map >= W_MAPS || local >= w_maps[map].count)
        return 0;
    unsigned i = w_maps[map].first + local;
    return i < W_MAX ? w_slots[i] : 0;
}

static inline bool w_recent(uint64_t now, uint64_t at, unsigned age) {
    return at && now >= at && now - at <= age;
}

/* Little-endian fixed-width scalars shared by the two x64 builds.
   Embedded generations are checked in both directions, independently
   of transport sequence numbers, including on retransmitted transitions. */
typedef struct {
    uint64_t source, destination;
    uint32_t serial, scene, version;
    uint16_t count, unused;
} WHeader;

typedef struct {
    uint32_t stamp;
    uint16_t rows, state;
} WRow;

typedef struct {
    WRow row;
    uint32_t entries;
} WPart;

typedef struct {
    uint64_t key, focus;
    uint32_t lifetime, health, maximum, base;
    int32_t point[3];          /* host cell-relative thousandths */
    int16_t rotation[4];       /* unit quaternion */
    uint16_t placement, flags; /* stock spawn group, not a transform */
    WRow body;
    float parameter;
    WPart arms[W_MOUNTS];
    uint32_t body_epoch;
} WFrame;

typedef struct {
    uint64_t key;
    uint32_t lifetime, maximum;
    float time;
    uint16_t residual, count;
    WCharge entries[W_CHARGES];
    /* Lock pressure belongs to this body transition, not the normal
       decay queue. Zero denotes the ordinary active charge list. */
    uint32_t total, reaction, frame; /* full host sample, zero in a local gauge */
} WImpact;

/* A motion batch can append one quantized direction per occupied row.
   Row layout and AP/edge validation are identical with or without it.
   The trailer begins after count rows, not after capacity rows. */
typedef struct {
    WHeader header;
    WFrame row[W_BURST];
    uint8_t tail[W_BURST];
} WPacket;

/* Engine-owned damage endpoints: no transform, controller, script opcode,
   component, lock-on target or status field is representable. */
typedef struct {
    uint64_t key;
    uint32_t lifetime, health, maximum, base;
    uint16_t flags, unused;
    uint32_t reserved;
} WObjective;

typedef struct {
    WHeader header;
    WObjective row[W_BURST];
} WObjectives;

typedef struct {
    WHeader header;
    WImpact row[6];
} WImpacts;

typedef struct {
    uint64_t key;
    uint32_t lifetime, maximum;
    WPart action;
    uint16_t lane, back; /* packet serial minus full state serial */
} WLimb;

typedef struct {
    WHeader header;
    WLimb row[W_CHANGES];
} WLimbs;

typedef struct {
    uint64_t key, effects;
    uint32_t lifetime, maximum;
    float capacity, barrier;
    uint8_t fields, floor, immune, unused;
    uint32_t frame; /* associated full host state */
} WArmor;

typedef struct {
    WHeader header;
    WArmor row[W_BURST];
} WArmors;

typedef struct {
    uint64_t damage[2], boss[2];
    uint32_t defeats[2], assists[2], staggers[2], scaled, difficulty;
} WTotals;

typedef struct {
    WHeader header;
    WTotals row;
} WResults;

_Static_assert(sizeof(WHeader) == 32 && sizeof(WFrame) == 120 && sizeof(WPacket) <= 1000
                   && sizeof(WObjective) == 32 && sizeof(WObjectives) <= 1000
                   && sizeof(WImpact) == 160 && sizeof(WImpacts) <= 1000 && sizeof(WLimb) == 32
                   && sizeof(WLimbs) <= 1000 && sizeof(WArmor) == 40 && sizeof(WArmors) <= 1000
                   && sizeof(WTotals) == 64,
               "world wire layout");
_Static_assert(W_COUNT(w_origins) == W_MAX && W_MAX == TD_COUNT_W_ORIGINS, "authored identities");
_Static_assert(W_MAPS <= 256 && W_MAX == TD_COUNT_W_SLOTS && W_MAPS == TD_COUNT_W_MAPS
                   && W_COUNT(td_shot_keys) == TD_SHOT_KEYS
                   && W_COUNT(w_roster) == TD_COUNT_W_ROSTER,
               "regenerate and review first");
_Static_assert(W_COUNT(w_routes) == TD_COUNT_CONTRACTS && W_COUNT(w_subjects) == TD_COUNT_W_SUBJECTS
                   && W_COUNT(w_members) == TD_COUNT_W_MEMBERS,
               "regenerate the campaign subject index");
_Static_assert(W_COUNT(w_phase_rules) == TD_COUNT_W_PHASE_RULES
                   && W_COUNT(w_phase_ids) == TD_COUNT_W_PHASE_IDS
                   && W_COUNT(w_ratios) == TD_COUNT_W_RATIOS,
               "regenerate the authored phase catalog");
_Static_assert(W_COUNT(w_proxies) == TD_COUNT_W_PROXIES && W_COUNT(w_goals) == TD_COUNT_W_GOALS
                   && W_COUNT(w_goal_members) == TD_COUNT_W_GOAL_MEMBERS,
               "regenerate the named objective catalog");
_Static_assert(W_MAX < 65532 && W_COUNT(w_forms) == W_MAX && W_MAX == TD_COUNT_W_FORMS,
               "model index width");
_Static_assert(W_HASH > W_MAX * 2 && (W_HASH & (W_HASH - 1)) == 0, "fingerprint index");

static inline bool w_row_ok(WRow a) {
    return a.rows ? a.rows <= 4096 && a.stamp && a.state != UINT16_MAX : !a.stamp && !a.state;
}

static inline bool w_frame_ok(const WFrame *frame) {
    unsigned mover = (frame->flags & W_MOVER_MASK) >> W_MOVER_SHIFT;
    if (mover > MOVE_STAGED || (mover && !(frame->flags & W_ACTIVE)))
        return false;
    if (!frame->key || !frame->lifetime || !frame->maximum || frame->maximum > 10000000u
        || frame->health > frame->maximum || frame->base > 10000000u
        || frame->flags
               & ~(W_ACTIVE | W_HIDDEN | W_DEFEAT | W_FOCUS | W_ACS_KNOWN | W_ACS_HELD | W_DRAINED
                   | W_SETTLING | W_MOVER_MASK | W_WITHDRAWN)
        || ((frame->flags & W_WITHDRAWN)
            && (frame->flags != (W_DEFEAT | W_WITHDRAWN) || frame->body_epoch))
        || ((frame->flags & W_DRAINED)
            && (frame->flags != W_DRAINED || frame->health || frame->body_epoch))
        || ((frame->flags & W_SETTLING)
            && (frame->flags != (W_DEFEAT | W_SETTLING) || frame->body_epoch))
        || ((frame->flags & W_ACS_KNOWN) && (!(frame->flags & W_ACTIVE) || !frame->body_epoch))
        || ((frame->flags & W_ACS_HELD) && !(frame->flags & W_ACS_KNOWN))
        || (frame->flags & W_DEFEAT && frame->health)
        || ((frame->flags & W_ACTIVE) && (!frame->health || (frame->flags & W_HIDDEN)))
        || (frame->placement & ~0x1fffu) || !!(frame->placement & 1) != !!(frame->flags & W_HIDDEN)
        || (frame->focus && !(frame->flags & W_FOCUS)) || frame->focus == frame->key
        || !w_row_ok(frame->body) || !isfinite(frame->parameter)
        || fabsf(frame->parameter) > 3.141593f || (!!frame->body.rows != !!frame->body_epoch)
        || (!frame->body.rows && frame->parameter != 0.f))
        return false;
    for (unsigned j = 0; j < 3; j++)
        if (frame->point[j] < -100000000 || frame->point[j] > 100000000)
            return false;
    double mag = 0;
    for (unsigned j = 0; j < 4; j++) {
        if (frame->rotation[j] == INT16_MIN)
            return false;
        double x = frame->rotation[j] / 32767.;
        mag += x * x;
    }
    if (fabs(mag - 1.) > .001)
        return false;
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        WPart a = frame->arms[j];
        if (!w_row_ok(a.row) || (!!a.row.rows != !!a.entries)
            || ((frame->flags & (W_DRAINED | W_SETTLING | W_WITHDRAWN)) && a.entries))
            return false;
    }
    return true;
}

static inline bool w_impact_ok(const WImpact *p) {
    if (!p->key || !p->lifetime || !p->maximum || p->maximum > 10000000u || !isfinite(p->time)
        || fabsf(p->time) > 3600.f || p->count > W_CHARGES || p->residual > 8191
        || (p->reaction && p->count))
        return false;
    uint32_t total = p->residual;
    for (unsigned i = 0; i < W_CHARGES; i++) {
        WCharge r = p->entries[i];
        if (i < p->count) {
            if (!r.force || r.force > 8191 || r.centiseconds > 60000)
                return false;
            total += r.force;
        } else if (r.force || r.centiseconds)
            return false;
    }
    return total == p->total;
}
#endif
