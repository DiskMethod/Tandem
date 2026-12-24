#ifndef TANDEM_STATE_H
#define TANDEM_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Observations only. Missing data must not turn into a negative result. */
typedef bool (*TandemRead)(uintptr_t address, void *dst, size_t bytes);

enum { UNKNOWN = -1 };

/* SHA-256-locked retail build. These are module-relative, not absolute. */
#define AC6_FLAGS_RVA 0x4e13070u
#define AC6_FLOW_RVA 0x4e140b0u
#define AC6_SELECTION 0x18u
#define AC6_WORLD_RVA 0x4e139a8u
#define AC6_BULLET_RVA 0x4e09a00u
#define AC6_CHARS_RVA 0x4e0f598u
#define AC6_SESSION_RVA 0x4e224f8u
#define AC6_PROFILES_RVA 0x4e03a08u
#define AC6_NUMBERED_TYPE 0x3adfb50u
#define AC6_KEYED_TYPE 0x3adfd28u
#define AC6_NETWORK_CONTROLLER 0x37ddab0u
#define AC6_PLAYER_COMPONENT 0x37e0ca0u
#define AC6_PLAYER_TYPE 0x38a9858u
#define AC6_PLAYER_BUCKET_TYPE 0x382be48u
#define AC6_PHYSICS_TYPE 0x3821ed8u
#define AC6_TREE_TYPE 0x38a20a0u
#define AC6_LIST_TYPE 0x38a1a28u
#define AC6_FREE_PREFILTER 0xebfu

/* Stable ordering only within this implementation. The wire format uses IDs. */
static const uint32_t watched[] = {3000, 3001, 3002, 3003, 3004, 3005, 3006, 3007, 3008, 3009, 3102,
                                   3134, 3135, 3400, 3401, 3402, 3403, 3435, 3436, 3437, 3440, 3441,
                                   3442, 5001, 5002, 5003, 5004, 6000, 6001, 6002, 6522};
#define WATCH_COUNT (sizeof(watched) / sizeof(watched[0]))

/* Local evidence, not a remote player ID or proof of ownership. */
enum SecondaryStatus {
    SECONDARY_UNKNOWN,
    SECONDARY_NONE,
    SECONDARY_UNRESOLVED,
    SECONDARY_AMBIGUOUS,
    SECONDARY_FILTERED,
    SECONDARY_CANDIDATE
};

enum Binding { BIND_NONE, BIND_NUMBERED, BIND_KEYED, BIND_SLOT };

enum ControlShape {
    CONTROL_UNKNOWN,
    CONTROL_OTHER,
    CONTROL_OVERRIDE,
    CONTROL_INCOMPLETE,
    CONTROL_LINKED,
    CONTROL_NUMBERED
};

enum SelectionGate {
    GATE_UNKNOWN,
    GATE_INACTIVE,
    GATE_PREPARING,
    GATE_IDLE,
    GATE_PENDING,
    GATE_READY
};

enum Occupancy { SLOTS_UNKNOWN, SLOTS_SOLO, SLOTS_PAIR, SLOTS_MULTIPLE, SLOTS_RETIRING };

enum RosterCount { ROWS_UNKNOWN, ROWS_EMPTY, ROWS_SOLO, ROWS_PAIR, ROWS_OTHER };

enum WorkList { PASS_UNKNOWN, PASS_MAIN, PASS_ALT1, PASS_ALT2 };

/* All local. In particular "published" is an association established by
   an update path, NOT a measurement of ongoing execution or a safe point. */
enum StepRoute { ROUTE_UNKNOWN, ROUTE_ABSENT, ROUTE_REGISTERED, ROUTE_PUBLISHED };

enum StepPhase { PHASE_UNKNOWN, PHASE_TRANSITION, PHASE_UPDATE };

enum StepProfile { PROFILE_UNKNOWN, PROFILE_MISSING, PROFILE_SHARED, PROFILE_DISTINCT };

enum StepCapacity { CAPACITY_UNKNOWN, CAPACITY_BLOCKED, CAPACITY_ROOM };

enum StepReceipt {
    RECEIPT_UNKNOWN,
    RECEIPT_EMPTY,
    RECEIPT_NULL,
    RECEIPT_OTHER,
    RECEIPT_BODY,
    RECEIPT_MULTIPLE
};

enum StepPool { POOL_UNKNOWN, POOL_MISSING, POOL_FULL, POOL_ALIAS, POOL_SPARE };

enum StepAssembly { ASSEMBLY_UNKNOWN, ASSEMBLY_MISMATCH, ASSEMBLY_MATCHED };

typedef struct {
    enum StepRoute route;
    enum StepPhase phase;
    enum StepProfile profile;
    enum StepCapacity capacity;
    enum StepReceipt receipt;
    enum StepPool pool;
    enum StepAssembly assembly;
} StepSample;

/* Two independent lifetime measurements. A work-list hit is evidence
   of a link at sampling time, never proof of controller execution. */
typedef struct {
    enum Occupancy slots;
    enum RosterCount roster;
    enum WorkList primary, second;
    uint64_t body, cycle;
} WorldSample;

typedef struct {
    uintptr_t rows, actor, physics;
    uint64_t handle;
} BodyIdentity;

typedef struct {
    uint64_t epoch;    /* Local observation continuity, not a peer's attempt ID. */
    int32_t mission;   /* -1 when not observable */
    int32_t selection; /* Pending/selected ID; never substitute for mission. */
    int8_t free_hint;  /* input to f328; NOT the result of f328 */
    int8_t replay;     /* inferred from the prefilter + the map exclusions */
    int8_t flags[WATCH_COUNT];
    bool positioned;
    int32_t xyz1000[3]; /* thousandths of a game unit, not assumed meters */
    enum SecondaryStatus secondary;
    enum Binding binding;
    enum SelectionGate gate;
    enum ControlShape controller;
    uint64_t track;
    int32_t candidate_xyz[3];
    WorldSample world;
    StepSample step;
} TandemState;

/* Zero-initialize once per observer run. Addresses are private to this
   sampler: neither the public snapshot nor the trace contains them. */
typedef struct {
    uintptr_t world, maps, record, manager, actor, physics;
    int32_t mission;
    int8_t replay;
} TandemIdentity;

typedef struct {
    /* Private lifetimes used to reject torn or replaced associations.
       No user IDs, descriptor payload, names or connection data. */
    uintptr_t descriptor, session, profiles, base, first, end, record, readiness;
    uint32_t active, phase;
    enum Binding kind;
    int32_t slot;
} BindingIdentity;

typedef struct {
    uintptr_t local_control, local_effective, local_component;
    uintptr_t control, component, effective, motion, action;
    enum ControlShape shape;
} ControlIdentity;

typedef struct {
    uintptr_t roster, rows, actor, physics, data;
    uint64_t handle;
    uint32_t data_id;
    int32_t entry;
    BindingIdentity binding;
    ControlIdentity controller;
} CandidateIdentity;

typedef struct {
    TandemIdentity last;
    uint64_t epoch, last_ms;
    bool interrupted;
    bool primary_tag_race; /* last read only; no addresses on the wire */
    CandidateIdentity candidate;
    uint64_t track;
    BodyIdentity resident;
    uint64_t bodies;
} TandemContinuity;

void observe(uintptr_t image, TandemRead read, uint64_t now_ms, TandemContinuity *continuity,
             TandemState *out);
#endif
