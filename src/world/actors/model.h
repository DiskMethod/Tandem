#ifndef TANDEM_WORLD_MODEL_H
#define TANDEM_WORLD_MODEL_H

#include <stdint.h>
#include <stdbool.h>
struct Campaign;

/* A placement, a host lifetime, a local incarnation and a controller
   subscription are four different things. This API is a snapshot of the
   first three. It never dereferences an actor, wakes it, or grants a hit.
   All identifiers are attempt-local except the authored placement. */
typedef enum {
    WORLD_UNKNOWN, /* no accepted host observation */
    WORLD_ACTIVE,  /* living on the host, not necessarily local */
    WORLD_TRANSIT, /* positive while the loader changes its request */
    WORLD_ASLEEP,  /* inactive / hidden, not an elimination */
    WORLD_EMPTY,   /* zero AP; not yet an ending */
    WORLD_ENDED    /* native ending and zero AP, not a script clear */
} WorldState;

typedef enum {
    BODY_UNKNOWN,
    BODY_ABSENT,
    BODY_LOADING,
    BODY_UNBOUND,
    BODY_HIDDEN,
    BODY_STAGED,
    BODY_WAITING,
    BODY_REPLACED,
    BODY_EMPTY,
    BODY_ENDING,
    BODY_PRESENT,
    BODY_MISMATCH, /* sustained, positive local layout conflict */
    BODY_DORMANT,
    BODY_PRELOADED,
    BODY_LEAVING
    /* Append only: a slot may be occupied even when its actor is not active. */
} WorldBody;

_Static_assert(BODY_LEAVING < 16, "world.view local state");

static inline bool world_pending(WorldBody state) {
    return state == BODY_ABSENT || state == BODY_LOADING || state == BODY_UNBOUND
           || state == BODY_UNKNOWN || state == BODY_DORMANT || state == BODY_PRELOADED
           || state == BODY_LEAVING;
}

/* Who may move the body right now? Independent of visibility, health,
   mission lifetime and whether an actor won a bandwidth slot. */
typedef enum {
    MOVE_UNKNOWN,
    MOVE_DRIVE,
    MOVE_SCRIPT,
    MOVE_SUPPORT,
    MOVE_SUSPENDED,
    MOVE_ATTACHMENT,
    MOVE_STAGED
} WorldMotion;

typedef struct {
    uint32_t lifetime, incarnation;
    uint32_t ap, maximum, base, frame;
    uint64_t observed_ms, inspected_ms;
    uint16_t placement;
    WorldState state;
    WorldBody local;
    WorldMotion local_motion, host_motion;
    bool recent;       /* authoritative sample, never a directory heartbeat */
    bool matched;      /* same host generation consumed by this body */
    bool peer_missing; /* host only; a request, not native evidence */
} WorldEntity;

typedef struct {
    uint16_t placements, observed, live, unresolved, ended, projected;
} WorldPopulation;

/* Ordered by the compiled membership of a script subject, not runtime
   indices. Each bit concerns that exact, previously living participant.
   Unknown members are left out of both sets, never counted as dead. */
enum {
    WORLD_COHORT = 256,
    WORLD_GROUP_BITS = 32,
    WORLD_GROUP_WORDS = WORLD_COHORT / WORLD_GROUP_BITS
};

typedef struct {
    uint32_t life[WORLD_COHORT], frame[WORLD_COHORT];
    uint32_t live[WORLD_GROUP_WORDS], ended[WORLD_GROUP_WORDS], confirmed[WORLD_GROUP_WORDS];
    unsigned count;
} WorldCohort;

typedef enum { WORLD_PREPARE = 1, WORLD_ACTIVATION, WORLD_CONDITION, WORLD_RECONCILE } WorldCue;

/* These numbers are on the host's per-attempt serial line, NOT the
   wall clock or the local simulation frame. Only compare them within
   one authored actor and one lifetime. A release can depend on a
   committed body and optionally the preceding armor change. */
/* A newer receipt for a subset of the actor is not evidence about
   fields the game could not sample. On the wire the mask occupies
   the formerly unused byte of the shot or story row. */
enum { WORLD_PHASE_MASK = 15 };

static inline bool world_phase_shape(uint32_t phase, uint8_t fields) {
    return !(fields & ~WORLD_PHASE_MASK) && !!phase == !!fields;
}

static inline bool world_phase_covers(uint32_t phase, uint8_t fields, uint32_t need, uint8_t mask) {
    return phase >= need && (fields & mask) == mask && world_phase_shape(need, mask);
}

typedef struct {
    uint32_t frame, phase;
    uint8_t fields;
} WorldCut;

typedef enum { CUT_EXPIRED, CUT_WAIT, CUT_READY } CutStatus;

typedef struct {
    uint32_t life, frame, edge, phase, ap, maximum;
    uint32_t incarnation; /* local only; never used as a cross-machine ID */
    uint16_t placement;
    uint8_t fields;       /* field classes actually included in this phase receipt */
    uint64_t observed_ms; /* local age only */
} WorldStep;

/* Engine thread only. The first two use committed observations.
   A host can request prompt sampling of an actual firing actor. */
bool world_step(const struct Campaign *, uint16_t entity, uint16_t placement, WorldStep *);
CutStatus world_release_cut(const struct Campaign *, uint64_t source, WorldCut *);
/* Fresh local readback only when a missed live threshold is otherwise
   ready. A step is never evidence about a newly loaded incarnation. */
bool world_step_current(const struct Campaign *, const WorldStep *);

/* Serialized campaign callbacks only. A snapshot can name a dormant or
   absent actor, even when a native handle lookup correctly returns none.
   Group observations are never permission to skip a native condition. */
bool world_entity(const struct Campaign *, uint16_t placement, WorldEntity *);
bool world_population(const struct Campaign *, uint16_t entity, WorldPopulation *);
bool world_cohort(const struct Campaign *, uint16_t entity, WorldCohort *);
void world_interest(const struct Campaign *, uint16_t entity, uint16_t placement, WorldCue);

#endif
