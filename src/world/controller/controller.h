#ifndef TANDEM_STATION_CONTROLLER_H
#define TANDEM_STATION_CONTROLLER_H
/* AC6 1.9.0.0 controller ownership. Only the actor selector chooses a controller. Do not assign
 * pointers or keep commands across callbacks. */
#include "world/controller/wire.h"
#include "world/controller/drive_result.h"
#include "world/controller/lifetime/roster.h"
#include "world/controller/animation/sequence.h"
#include "world/controller/lifetime/recall.h"
#include "world/controller/animation/cursor.h"
#include "world/controller/motion/airframe.h"
#include "world/controller/lifetime/tenure.h"

enum {
    OD_NET = 0x37dcb98,
    OD_SELECT = 0x949110,
    OD_CHOOSE = 0x704e10,
    OD_TICK = 0x71b2f0,
    OD_CONVERT = 0x71c1c0,
    OD_EXPORT = 0x14e8840,
    OD_REQUEST = 0x98501b,
    OD_COM_PLAN = 0x714ed0,
    OD_NET_PLAN = 0x71bcf0
};

typedef struct {
    uint32_t area;
    float pos[3], rot[3];
    int32_t carrier;
    uint32_t extra[8];
} ODNativePose;

typedef struct {
    uint8_t kind, pad[7];
    uint64_t handle;
    uintptr_t attachment;
    uint64_t pad2;
    float fallback[4], other[4], offset[4];
    uint8_t rest[144];
} ODNativeGoal;

_Static_assert(sizeof(ODNativeGoal) == 224 && offsetof(ODNativeGoal, offset) == 64
                   && sizeof(ODNativePose) == 64 && offsetof(ODNativePose, carrier) == 28,
               "local engine temporaries");
typedef void (*ODSelect)(uintptr_t, uint8_t);
typedef uintptr_t (*ODTick)(uintptr_t, float);
typedef void (*ODChoose)(uintptr_t, uintptr_t);
typedef void (*ODConvert)(uintptr_t, uintptr_t, const ODNativePose *);
typedef void (*ODExport)(ODNativePose *, uintptr_t);
typedef uintptr_t (*ODTarget)(uintptr_t, ODNativeGoal *, uintptr_t);
typedef void (*ODAssign)(uintptr_t, ODNativeGoal *);
typedef void (*ODRelease)(ODNativeGoal *);
typedef void (*ODForActor)(ODNativeGoal *, uint64_t, const float *, uint8_t);
typedef uint8_t (*ODAttached)(uintptr_t);
typedef uint8_t (*ODResolve)(float *, const float *, const uint32_t *);
typedef uintptr_t (*ODLookup)(uintptr_t, const uint64_t *);

typedef struct {
    uintptr_t actor;
    uint64_t handle;
} ODLocal;

typedef struct {
    uintptr_t shoot;
    ODLocal lock[2];
    float point[4][4], offset[4];
    unsigned flags, unresolved;
} ODOutput;

typedef struct {
    WGraph graph;
    unsigned entries, count;
    WRow owner;
    uint64_t valid_before, accepted_at;
    uint32_t native_entry;
} OGLane;

typedef struct {
    atomic_uint armed, other, confirmed, unsolicited, extra, held, invalid;
    atomic_uint kept, returned, masked, conflict;
    atomic_uint_fast64_t unsafe, served;
    atomic_uint late, extended, miss;
} OGPortCounter;

typedef struct {
    OUFrame frame;
    double reference[3];
    uint64_t stamp;
    uint32_t interval, life, area, placement;
} OURequest;

typedef struct {
    uint64_t handle, at, published, first;
    uintptr_t actor, cmd, body;
    uint32_t ticket, interval, revision, life, area, placement;
    uint32_t serial;
    double goal[3];
    float before[3], after[3];
    bool ready, native_turn;
} OUReceipt;

#include "world/controller/motion/settlement.h"

typedef struct {
    uint64_t expires, tenure;
    unsigned revision, index;
    uint32_t incarnation;
    uintptr_t manager, primary, partner, remote;
    WRef ref;
    uint64_t key, partner_id;
    uint32_t serial;
    ODNativePose pose;
    ODLocal lane[2];
    float offset[2][4];
    ODOutput output;
    OGLane lanes[W_MOUNTS];
    ODStride stride;
    bool hold_gait, travel_only, body_translation;
    OFRequest trim;
    OURequest course;
} ODLease;

typedef struct {
    OTRecall memory;
    WRef ref, replacement;
    uintptr_t primary, partner, manager, remote, choice;
    uint64_t key, pilot_id, partner_id, expiry;
    uint32_t region, revision, ticket;
    uint8_t enemy_team, choice_team;
} OTPlan;

typedef struct {
    uint64_t lost, choice, handle, last, first, applied, deadline;
    uint32_t ticket, generation;
    bool closed;
} OTRun;

typedef struct {
    uintptr_t actor, body, cmd;
    uint64_t handle, at;
    uint32_t revision, serial;
    float from[4], step[4], turn[4], angles[4], supplement[4];
    unsigned mark, guidance, sample_age, lead;
} ODTravel;

typedef struct {
    uint64_t when, handle;
    int32_t before, pending, after;
    uint32_t serial, flags, revision;
} OGEdge;

typedef struct {
    atomic_bool busy;
    atomic_uintptr_t motor;
    atomic_uint handoffs;
    uint32_t revision;
    uint64_t expires, key;
    WRef ref;
} OVView;

typedef struct {
    uint64_t handle, sampled, exposed;
    uint32_t source, frame, life, owner, revision, area, placement;
} ODAdmission;

typedef struct {
    uint64_t last;
    float pos[4], q[4];
    double distance, vertical, turn;
    unsigned peak, samples, returns;
} ODPath;

typedef struct {
    OVView view;
    OJTenure identity;
    OLBeat beat[W_MOUNTS];
    atomic_uintptr_t actor, com, remote;
    atomic_bool busy;
    ODLease lease, alternate[2];
    atomic_uint pins[3];
    atomic_uint_fast64_t serial;
    atomic_uint_fast64_t applied_at;
    uint32_t publication;
    atomic_uint engaged, issued, declined;
    atomic_uint selected, switched, surrendered, normal, delegated;
    atomic_uint local_step, remote_step, staged, stopped, invalid, taken;
    atomic_uint conflict, early, missed;
    atomic_uint peak, delta, steps, walk, still, turn;
    atomic_uint intent[2];
    atomic_uint late, flow, carried, advanced, seen, presented, posted;
    atomic_uint input_mm, post_mm, net_mm, after_mm, local_mm;
    atomic_uint position, overwritten, heading[4];
    atomic_uint targets, unbound, stale_aim;
    atomic_uint graphs, fenced, scripted, over, priority, exempt, forced;
    atomic_bool writing;
    unsigned events;
    OGEdge event[16];
    OGPortCounter port[W_MOUNTS];
    OGReceipt latest;
    unsigned ticket;
    atomic_uint recover, input_gap[4], stride_set, stride_failed, spaced, parked;
    atomic_uint batched, atypical, interval;
    OTPlan transfer;
    OFMeter rate;
    OFTracker clock;
    uint64_t observed_clock;
    OTRun observed;
    atomic_uint planner;
    atomic_uint_fast64_t completion;
    atomic_uint outcome[3];
    uint32_t next_plan;
    atomic_bool moving;
    ODTravel travel;
    OUPath cursor;
    OUReceipt previous;
    OUSettlement settlement; /* owner thread, not a worker input */
    ODPath path;
    uint32_t span, mark;
    atomic_uint guided[3];
    ODAdmission admission;
    uint64_t qualify, rest, detailed;
} ODDock;

static struct {
    ORMap map;
    int32_t mission;
    atomic_uint_fast64_t watch[OR_SEATS / 64];
    ORHistory history[OR_SEATS];
    ORVisit active;
    ODDock slot[OR_SEATS];
    ODInbox inbox[OR_SEATS];
    TandemRead read;
    atomic_bool ready;
    uint64_t attempt, party, mark, send, report, detail;
    unsigned down, tx, rx, wait;
    int reason[OR_SEATS], kind[OR_SEATS], raw[OR_SEATS];
    unsigned life[OR_SEATS];
    uint64_t handoff[OR_SEATS];
    bool installed[9];
} od;

/* Workers only see local controller addresses at enrolled seats. Their
   lookup must not grow linearly with the campaign or read the mutable
   world directory. Revocation precedes unpublishing or rebinding. */
static void od_watch(unsigned n, bool present) {
    uint64_t bit = UINT64_C(1) << (n & 63);
    if (present)
        atomic_fetch_or_explicit(&od.watch[n / 64], bit, memory_order_release);
    else
        atomic_fetch_and_explicit(&od.watch[n / 64], ~bit, memory_order_release);
}

static inline ODDock *od_lookup(uintptr_t key, unsigned field) {
    if (!key)
        return NULL;
    for (unsigned w = 0; w < OR_SEATS / 64; w++) {
        uint64_t mask = atomic_load_explicit(&od.watch[w], memory_order_acquire);
        while (mask) {
            unsigned n = 64 * w + (unsigned)__builtin_ctzll(mask);
            ODDock *dock = od.slot + n;
            if (atomic_load_explicit(field == 0   ? &dock->actor
                                     : field == 1 ? &dock->com
                                                  : &dock->remote,
                                     memory_order_acquire)
                == key)
                return dock;
            mask &= mask - 1;
        }
    }
    return NULL;
}

static inline ODDock *od_actor(uintptr_t actor) {
    return od_lookup(actor, 0);
}

static inline ODDock *od_source(uintptr_t m, bool net) {
    return od_lookup(m, net ? 2 : 1);
}

#include "world/behavior/command_pages.h"
#include "world/controller/lifetime/return.h"

static inline bool od_try(ODDock *dock) {
    return !atomic_exchange_explicit(&dock->busy, true, memory_order_acquire);
}

static inline void od_drop(ODDock *dock) {
    atomic_store_explicit(&dock->busy, false, memory_order_release);
}

static inline void ot_cancel(ODDock *);

static void od_revoke(void) {
    for (unsigned w = 0; w < OR_SEATS / 64; w++) {
        uint64_t mask = atomic_load(&od.watch[w]);
        while (mask) {
            unsigned n = w * 64 + (unsigned)__builtin_ctzll(mask);
            mask &= mask - 1;
            ODDock *dock = od.slot + n;
            atomic_store(&dock->serial, 0);
            atomic_store(&dock->engaged, 0);
            atomic_store(&dock->moving, false);
            atomic_store(&dock->recover, 0);
            dock->qualify = 0;
            dock->clock = (OFTracker){0};
            dock->observed_clock = 0;

            ot_cancel(dock);
        }
    }
}

/* A new paired attempt can recycle the same actor address in another
   map slot. Do not let the old dock shadow the newly selected actor. */
static void od_depart(void) {
    od_revoke();
    memset(od.history, 0, sizeof od.history);
    od.active = (ORVisit){0};
    od.map = (ORMap){0};
    od.mission = 0;
    for (unsigned n = 0; n < OR_SEATS / 64; n++)
        atomic_store(&od.watch[n], 0);
    for (unsigned n = 0; n < OR_SEATS; n++) {
        ODDock *dock = od.slot + n;
        atomic_store(&dock->serial, 0);
        atomic_store(&dock->engaged, 0);
        atomic_store(&dock->view.motor, 0);
        atomic_store(&dock->view.handoffs, 0);
        atomic_store(&dock->actor, 0);
        atomic_store(&dock->remote, 0);
        atomic_store(&dock->com, 0);
        atomic_store(&dock->moving, false);
        atomic_store(&dock->taken, 0);
        atomic_store(&dock->recover, 0);
        for (unsigned k = 0; k < 3; k++)
            atomic_store(&dock->guided[k], 0);
        atomic_store(&dock->rate.consumed, 0);
        dock->clock = (OFTracker){0};
        dock->observed_clock = 0;
        atomic_store(&dock->local_step, 0);
        atomic_store(&dock->remote_step, 0);
        atomic_store(&dock->normal, 0);
        atomic_store(&dock->delegated, 0);
        atomic_store(&dock->selected, 0);
        atomic_store(&dock->switched, 0);
        atomic_store(&dock->surrendered, 0);
        atomic_store(&dock->declined, 0);
        atomic_store(&dock->issued, 0);
        atomic_store(&dock->staged, 0);
        atomic_store(&dock->stopped, 0);
        atomic_store(&dock->invalid, 0);
        atomic_store(&dock->graphs, 0);
        atomic_store(&dock->priority, 0);
        atomic_store(&dock->exempt, 0);
        atomic_store(&dock->scripted, 0);
        atomic_store(&dock->fenced, 0);
        atomic_store(&dock->forced, 0);
        atomic_store(&dock->spaced, 0);
        atomic_store(&dock->parked, 0);
        atomic_store(&dock->batched, 0);
        atomic_store(&dock->atypical, 0);
        atomic_store(&dock->interval, 0);
        atomic_store(&dock->stride_set, 0);
        atomic_store(&dock->stride_failed, 0);
        for (unsigned j = 0; j < 4; j++)
            atomic_store(&dock->heading[j], 0);
        for (unsigned j = 0; j < 4; j++)
            atomic_store(&dock->input_gap[j], 0);
        for (unsigned j = 0; j < 3; j++)
            atomic_store(&dock->outcome[j], 0);
        dock->qualify = dock->rest = dock->detailed = 0;
    }
}

/* The actor can refer to its current region, a prior region or neither. Only use the current area's
 * own fallback. */
static bool od_region(TandemRead read, uintptr_t actor, uint32_t expected) {
    uint32_t region[2];
    if (!GET(actor, 0x40, region))
        return false;
    for (unsigned j = 0; j < 2; j++)
        if (region[j] != UINT32_MAX)
            return region[j] == expected;
    _Alignas(16) ODNativePose pose = {0};
    ((ODExport)(w_image + OD_EXPORT))(&pose, actor);
    return pose.area == expected && pose.carrier == -1;
}

/* Keep provenance of a rejected controller even when the following
   update reacquires it. The worker never calls into the reporter. */
/* Controller selection precedes this tick's scheduling band. A skipped update is not proof that the
 * selected owner disappeared. */
static enum DriveResult od_seat_check(const ODLease *lease, uintptr_t *motor, bool between) {
    TandemRead read = od.read;
    const WRef *actor_ref = &lease->ref;
    uintptr_t a, n, plan, slot, attach, system;
    WSlot row;
    WControl control;
    uint64_t h;
    uint32_t mode;
    uint8_t flags, retire, carrier, end;
    int32_t hp;
    if (!actor_ref->actor || actor_ref->actor == lease->primary
        || actor_ref->actor == lease->partner || !GET(w_image, AC6_CHARS_RVA, a)
        || a != lease->manager || !GET(a, 0xa5a0, n) || n != lease->primary
        || !GET(lease->partner, 8, h) || h != lease->partner_id)
        return DRIVE_PARTY_CHANGED;
    if (!GET(actor_ref->slot, 0, row) || row.actor != actor_ref->actor || row.want != 4
        || row.status != 4 || (row.flags & 3) || !oq_class(read, actor_ref)
        || !w_keep(actor_ref, read) || !GET(actor_ref->actor, 0x80, n) || n != actor_ref->control
        || !GET(n, 0, control) || control.actor != actor_ref->actor
        || control.tag != w_image + (actor_ref->ac ? AC6_PLAYER_COMPONENT : W_CAI))
        return DRIVE_SLOT_CHANGED;
    if ((control.command != actor_ref->command && control.command != lease->remote)
        || !GET(n, 0x6b8, slot) || slot)
        return DRIVE_SCRIPT_COMMAND;
    if (!GET(n, 0x118, flags) || (flags & 31) != 15)
        return DRIVE_SCRIPT_FLAGS;
    if (!GET(actor_ref->actor, 0x365, retire) || retire & 0x40 || !GET(actor_ref->actor, 0x366, end)
        || end & 0x27 || !GET(actor_ref->data, 0x278, hp) || hp < 1)
        return DRIVE_BODY_ENDED;
    if (!od_region(read, actor_ref->actor, lease->pose.area))
        return DRIVE_REGION_CHANGED;
    if (!GET(actor_ref->actor, 0x4174, carrier) || carrier)
        return DRIVE_SUPPORTED;
    if (!GET(actor_ref->actor, 0x4278, mode) || mode > 1 || (mode == 1 && !between))
        return DRIVE_SUSPENDED;
    if (!GET(actor_ref->actor, 0x3d0, a) || a != actor_ref->command
        || !GET(actor_ref->actor, actor_ref->ac ? 0x4710 : 0x4700, n) || n != a || !GET(a, 0, n)
        || n != w_image + W_COM || !GET(a, 0x170, n) || n != actor_ref->actor
        || !GET(a, 0x1a0, plan) || !valid(plan) || !GET(plan, 0x2328, system) || !valid(system)
        || !GET(actor_ref->actor, actor_ref->ac ? 0x4718 : 0x4708, n) || n != lease->remote
        || !GET(n, 0, a) || a != w_image + OD_NET || !GET(n, 0x170, a) || a != actor_ref->actor
        || !GET(n, 0x1a0, h) || h != lease->key || !GET(actor_ref->actor, 0xa8, h)
        || h != lease->key || (uint32_t)(h >> 32) == UINT32_MAX
        || !GET(actor_ref->command, 0x1c0, h) || h != lease->key)
        return DRIVE_CONTROLLER_CHANGED;
    if (!GET(actor_ref->modules, 0xf8, attach) || !valid(attach)
        || !GET(actor_ref->modules, 0x68, n) || n != actor_ref->body
        || !w_owned(w_image, read, n, AC6_PHYSICS_TYPE, actor_ref->actor))
        return DRIVE_PHYSICS_CHANGED;
    if (((ODAttached)(w_image + 0x8e52a0))(attach))
        return DRIVE_ATTACHED;
    *motor = control.command;
    return DRIVE_OK;
}

static bool od_seat(const ODLease *lease, uintptr_t *motor) {
    return !od_seat_check(lease, motor, false);
}

static void od_select_body(uintptr_t actor, uint8_t force, uintptr_t caller, bool ac) {
    ODDock *dock = od_actor(actor);
    if (dock && caller == w_image + OD_REQUEST) {
        ODLease lease;
        uintptr_t motor = 0;
        atomic_fetch_add(&dock->selected, 1);
        if (od_load(dock, &lease) && lease.ref.actor == actor && lease.ref.ac == (unsigned)ac
            && !od_seat_check(&lease, &motor, true)) {
            if (motor != lease.remote) {
                ((ODChoose)(w_image + OD_CHOOSE))(lease.ref.control, lease.remote);
                atomic_fetch_add(&dock->switched, 1);
                atomic_store(&dock->recover, lease.serial);
            }
            ov_selected(dock, &lease);
            atomic_store(&dock->engaged, lease.serial);
            return;
        }
        if (atomic_exchange(&dock->engaged, 0))
            atomic_fetch_add(&dock->surrendered, 1);
        if (od_number(dock))
            atomic_fetch_add(&dock->declined, 1);
    }
    ((ODSelect)(w_image + (ac ? OQ_SELECTOR : OD_SELECT)))(actor, force);
}

static __attribute__((noinline)) void od_choose(uintptr_t actor, uint8_t force) {
    od_select_body(actor, force, (uintptr_t)__builtin_return_address(0), false);
}

static __attribute__((noinline)) void oq_choose(uintptr_t actor, uint8_t force) {
    od_select_body(actor, force, (uintptr_t)__builtin_return_address(0), true);
}

#include "world/controller/combat/retarget.h"

static __attribute__((noinline)) uintptr_t od_normal(uintptr_t cmd, float step) {
    ODDock *dock = od_source(cmd, false);
    if (dock) {
        atomic_fetch_add(&dock->normal, 1);
        if ((uintptr_t)__builtin_return_address(0) == w_image + OT_PLAN_RETURN && step > 0
            && step < .20f && atomic_load(&od.ready))
            ot_apply(dock, cmd);
    }
    return ((ODTick)(w_image + OD_COM_PLAN))(cmd, step);
}

static uintptr_t od_delegate(uintptr_t cmd, float step) {
    ODDock *dock = od_source(cmd, true);
    if (dock)
        atomic_fetch_add(&dock->delegated, 1);
    return ((ODTick)(w_image + OD_NET_PLAN))(cmd, step);
}

static bool od_resolved(const ODLease *lease) {
    for (unsigned j = 0; j < 4; j++) {
        const ODLocal *p = j < 2 ? &lease->lane[j] : &lease->output.lock[j - 2];
        if (!p->actor)
            continue;
        uint64_t id;
        TandemRead read = od.read;
        if (p->actor == lease->ref.actor || !GET(p->actor, 8, id) || id != p->handle
            || ((ODLookup)(w_image + 0x97f220))(lease->manager, &p->handle) != p->actor)
            return false;
    }
    return true;
}

/* Native construction on the receiving machine binds *local* handles,
   computes a local fallback anchor, and carries the relative aim point.
   Assignment and release remain the game's own operations. */
static void od_deliver_aim(const ODLease *lease, unsigned j) {
    _Alignas(16) ODNativeGoal g = {0};
    if (lease->lane[j].actor) {
        _Alignas(16) float offset[4];
        memcpy(offset, lease->offset[j], sizeof offset);
        ((ODForActor)(w_image + 0x683d90))(&g, lease->lane[j].handle, offset, 0);
    } else
        ((ODRelease)(w_image + 0x684570))(&g);
    ((ODAssign)(w_image + 0x682a00))(lease->remote + 0x200u + 224u * j, &g);
    ((ODRelease)(w_image + 0x6829c0))(&g);
}

static unsigned od_length(const float a[4]) {
    double v = (double)a[0] * a[0] + (double)a[1] * a[1] + (double)a[2] * a[2];
    return v < 1.e10 ? (unsigned)llround(sqrt(v) * 1000.) : UINT32_MAX;
}

#include "world/controller/execution.h"
#include "world/controller/scheduling/observe_step.h"
#include "world/controller/motion/travel.h"
#include "world/controller/animation/graph.h"
#include "world/controller/motion/gait.h"

static bool od_deliver(const ODLease *lease, ODDock *dock) {
    TandemRead read = od.read;
    _Alignas(16) float pos[4] = {0}, cur[4] = {0}, delta[4] = {0};
    const ODNativePose *p = &lease->pose;
    if (!((ODResolve)(w_image + 0xb2f520))(pos, p->pos, &p->area)
        || !GET(lease->ref.body, 0x60, cur))
        return false;
    for (unsigned j = 0; j < 3; j++)
        delta[j] = pos[j] - cur[j];
    if (od_length(delta) > 120000 || !od_resolved(lease)
        || lease->revision != atomic_load(&w_revision) || lease->serial != od_number(dock)
        || w_clock() >= lease->expires)
        return false;
    if (!lease->travel_only) {
        for (unsigned j = 0; j < 2; j++)
            od_deliver_aim(lease, j);
        od_execute(lease, dock);
    }
    ((ODConvert)(w_image + OD_CONVERT))(lease->remote, lease->ref.control, p);
    /* Only the validated local controller for the chosen actor may accept this step. */
    *(uint8_t *)(lease->remote + 0x1f9) = 1;
    *(float *)(lease->remote + 0x1f4) = 0.f;
    atomic_fetch_add(&dock->staged, 1);
    return true;
}

/* Serviced frames include the scheduler's divisor. A long actor step need not mean the entire game
 * stalled. */
static bool od_step_clock(const ODLease *lease, ODDock *dock, float dt) {
    if (dt < .20f)
        return true;
    TandemRead read = od.read;
    int32_t period;
    float accumulated;
    bool batched = GET(lease->ref.actor, 0x188, period) && period > 1 && period <= 120
                   && GET(lease->ref.actor, 0x180, accumulated) && accumulated == dt
                   && dt / period <= .10f;
    atomic_store(&dock->interval, (unsigned)lroundf(dt * 1000000.f));
    if (!batched) {
        atomic_fetch_add(&dock->atypical, 1);
        return false;
    }
    atomic_fetch_add(&dock->batched, 1);
    return true;
}

static __attribute__((noinline)) uintptr_t od_tick(uintptr_t cmd, float dt) {
    ODDock *dock = od_source(cmd, true);
    if (!dock || (uintptr_t)__builtin_return_address(0) != w_image + WD_INPUT_RET
        || !(dt > 0 && dt <= 12.f))
        return ((ODTick)(w_image + OD_TICK))(cmd, dt);
    ODLease lease;
    uintptr_t current = 0;
    atomic_fetch_add(&dock->remote_step, 1);
    bool live = od_load(dock, &lease) && cmd == lease.remote && od_seat(&lease, &current)
                && current == cmd && od_step_clock(&lease, dock, dt);
    if (live) {
        if (atomic_load(&dock->taken) != lease.serial) {
            if (od_deliver(&lease, dock)) {
                atomic_store(&dock->taken, lease.serial);
                atomic_store(&dock->applied_at, w_clock());
            } else
                atomic_fetch_add(&dock->invalid, 1);
        }
    } else
        atomic_fetch_add(&dock->stopped, 1);
    uintptr_t result = ((ODTick)(w_image + OD_TICK))(cmd, dt);
    if (live) {
        od_record_step(dock, &lease, dt);
        od_stride_set(dock, &lease);
        TandemRead read = od.read;
        float v[4], direction[4], rot[4];
        if (GET(cmd, 0x130, v) && GET(cmd, 0x10, direction) && GET(cmd, 0x20, rot)) {
            unsigned mm = od_length(v);
            if (mm > atomic_load(&dock->peak))
                atomic_store(&dock->peak, mm);
            if (mm > 5)
                atomic_fetch_add(&dock->steps, 1);
            if (mm < 500000)
                atomic_fetch_add(&dock->delta, mm);
            if (od_length(direction) > 20)
                atomic_fetch_add(&dock->walk, 1);
            if (fabsf(rot[1]) > .002f)
                atomic_fetch_add(&dock->turn, 1);
        }
    }
    return result;
}

static const struct {
    uint32_t entry, original;
    void *local;
} od_vcalls[] = {{ENEMY_TYPE + 0x718, OD_SELECT, (void *)od_choose},
                 {OD_NET + 0x50, OD_TICK, (void *)od_tick},
                 {W_COM + 0x40, OD_COM_PLAN, (void *)od_normal},
                 {OD_NET + 0x40, OD_NET_PLAN, (void *)od_delegate},
                 {ENEMY_TYPE + 0xc8, 0x94b190, (void *)og_dispatch},
                 {ENEMY_TYPE + 0xd0, 0x94b1a0, (void *)od_end_actor},
                 {AC6_PLAYER_TYPE + 0x718, OQ_SELECTOR, (void *)oq_choose},
                 {AC6_PLAYER_TYPE + 0xc8, OQ_EARLY, (void *)oq_dispatch},
                 {AC6_PLAYER_TYPE + 0xd0, OQ_LATE, (void *)oq_end_actor}};

_Static_assert(W_COUNT(od_vcalls) == W_COUNT(od.installed), "dispatch list");

static const struct {
    uint32_t rva;
    uint64_t a, b;
} od_contract[] = {{0xb6c330, 0x83485708245c8948ULL, 0xfab60f018b4820ecULL},
                   {0xb69090, 0x00818b4828ec8348ULL, 0x0575c08548000047ULL},
                   {0xb73040, 0x83485708245c8948ULL, 0xd98b48fa8b4820ecULL},
                   {0xb73090, 0x5c8b48ffbe322be9ULL, 0xc35f20c483483024ULL},
                   {0x7417b0, 0x03b2b98028ec8348ULL, 0x00302444c7000000ULL},
                   {0xb72260, 0x40ec834857565540ULL, 0x4800000320818b48ULL},
                   {0x7060c1, 0x202474280f4050ffULL, 0x40ccc35b30c48348ULL},
                   {0x5fcf80, 0x8418b4c28ec8348ULL, 0x533fe810c18348ULL},
                   {0x6022d0, 0x58d48fffd98b0e9ULL, 0x2444894803525ea4ULL},
                   {0x5f4250, 0x14c41c6004c7980ULL, 0x75000000001041c7ULL},
                   {0x602380, 0x4c51ebffff1ecbe8ULL, 0x894c0482c25a058bULL},
                   {0x5f77e0, 0x7d894c05dd22dbe9ULL, 0x45c7480f7d894c07ULL},
                   {0x5f4590, 0xf005041c6c0570fULL, 0x72004c41c610412fULL},
                   {0x523c2c, 0x4c8b48000d934fe8ULL, 0x8242e8cc33485024ULL},
                   {0x52fe90, 0x4856415755c48b48ULL, 0x8148fffffea8a88dULL},
                   {0x715599, 0x894890ffe100d2e8ULL, 0x28246c8948282474ULL},
                   {0x9852ec, 0xfff741992024448bULL, 0xa5b8878bd233ca8bULL},
                   {0x985309, 0xc05b0fc76e0f4166ULL, 0x43110ff3c6590ff3ULL},
                   {0x74330b, 0x8b4800004278bb89ULL, 0x5f20c4834830245cULL},
                   {0x7113e0, 0x0f048b30e905280fULL, 0x30de0d280f104111ULL},
                   {0x711f10, 0x5541544155c48b48ULL, 0xa1688d4857415641ULL},
                   {0x712af3, 0x48000000d0b6110fULL, 0x8548000001708e8bULL},
                   {0x7126d2, 0x48000000e083110fULL, 0x48000001e0248c8bULL},
                   {0x71bead, 0x110fd98b4802280fULL, 0x2444c70000013081ULL},
                   {0x71bf89, 0x4c8b48ffff5f82e8ULL, 0xfee5e8cc33486024ULL},
                   {0x716155, 0x558d48ffffbdb6e8ULL, 0xffc8bae8ce8b49d0ULL},
                   {0x716161, 0x558d48ffffc8bae8ULL, 0xffc48ee8ce8b49e0ULL},
                   {0x71616d, 0x014fe9ffffc48ee8ULL, 0x000220968d490000ULL},
                   {0x80fc65, 0x00055b850ff68445ULL, 0x0552840fed844500ULL},
                   {0x7e0443, 0x480301c1de058d48ULL, 0xffffff2443c70389ULL},
                   {0x7e05a5, 0x480301c07c058d48ULL, 0xffffff2443c70389ULL},
                   {0x80fbfe, 0xce8b485876b60f44ULL, 0xce8b48fffd0db5e8ULL},
                   {0x94b190, 0x95850fffe0ae3be9ULL, 0xff8f4cc0e9ff8f4bULL},
                   {0x74736b, 0x4890000000c890ffULL, 0x247c894828245c89ULL},
                   {0x755fd0, 0x5541544157565540ULL, 0x246c8d4857415641ULL},
                   {0x706130, 0xec81485641c48b48ULL, 0x8840c74800000090ULL},
                   {0x7ebd20, 0xec83485641c48b48ULL, 0xfffffea840c74870ULL},
                   {0x80f8c0, 0x5441575655c48b48ULL, 0x8d48574156415541ULL},
                   {0x8102a7, 0x0f0000000531bf80ULL, 0xed84450000012585ULL},
                   {0x809ea4, 0x00000002d1be8041ULL, 0xc65474ff84406b75ULL},
                   {0x809e6f, 0x412e7c00047e8341ULL, 0x2444110f0446100fULL},
                   {0x810288, 0x100f197c00147f83ULL, 0x0001cd87c7661447ULL},
                   {0x743e10, 0x2f0fc18b4cc0570fULL, 0x00102444c77f72c8ULL},
                   {0x980060, 0x8b4820ec83485340ULL, 0xff3ee80352b60fdaULL},
                   {0x94b1a0, 0xd68b49ffe0b11be9ULL, 0x01d475e9e9c88b48ULL},
                   {0x7473db, 0x4890000000d090ffULL, 0x247c894828245c89ULL},
                   {0x7562c0, 0x83485708245c8948ULL, 0x0000036a81f620ecULL},
                   {0x704ed0, 0x8b4820ec83485340ULL, 0x888b48d98b481041ULL},
                   {0x704990, 0x20888b4810418b48ULL, 0xe968498b48000003ULL},
                   {0x8c7a20, 0x280f70ec83485340ULL, 0x2d280fda8b485061ULL},
                   {0x8f5300, 0x0fc9854810498b48ULL, 0xc3c03200001e5385ULL},
                   {0x71b74d, 0xf3000002f0818948ULL, 0x110ff3302444110fULL},
                   {0x713df0, 0x8348572024748948ULL, 0x68c14f058b4860ecULL},
                   {0x71b7d9, 0x8b00000c80828948ULL, 0x244489000000cc86ULL},
                   {0x71b8d1, 0x2444280f40104883ULL, 0x0000043080110f30ULL},
                   {0x71b70d, 0x0f000001e080110fULL, 0x8b48000000c496b6ULL},
                   {0x71b68d, 0x8b000003d087110fULL, 0x244489000000cc86ULL},
                   {0x71b852, 0x8b000001c080110fULL, 0x244489000000cc86ULL},
                   {0x7456e0, 0x48c3000001b09188ULL, 0xf82464ff0824648dULL},
                   {0x985015, 0x894c0000071890ffULL, 0x8d480873110ff333ULL},
                   {0x706d5a, 0xcf8b4814eb5050ffULL, 0x078b4800009af9e8ULL},
                   {0x949110, 0x8b4820ec83485340ULL, 0x7d2ee82175d284d9ULL},
                   {0x704e10, 0x8b4850ec83485340ULL, 0xc433480469b13305ULL},
                   {0x71b2f0, 0x4856415755c48b48ULL, 0x8148ffffff28a88dULL},
                   {0x71c1c0, 0x5520588948c48b48ULL, 0x8148a1688d485756ULL},
                   {0x71b540, 0xc701000001f987c6ULL, 0x000000000001f487ULL},
                   {0x14e8840, 0x83485718245c8948ULL, 0x8b76ff058b4860ecULL},
                   {0x8e52a0, 0x83485708245c8948ULL, 0xff3240d98b4820ecULL},
                   {0xb2f520, 0x83485710245c8948ULL, 0x270a1f058b4850ecULL},
                   {0xb2f5e0, 0x83485710245c8948ULL, 0x27095f058b4840ecULL},
                   {0x97f220, 0xfffee7e828ec8348ULL, 0x8b480874c08548ffULL},
                   {0x71bcf0, 0x8b4830ec83485340ULL, 0x74290f0000017089ULL},
                   {0x714ed0, 0x4d00000170818b4cULL, 0x8de900000080808bULL},
                   {0x6829c0, 0xc74830ec83485340ULL, 0x48fffffffe202444ULL},
                   {0x682a00, 0x83485708245c8948ULL, 0xd98b4802b60f20ecULL},
                   {0x713d10, 0x01c3f605cd5066e9ULL, 0x40d9b689b9495141ULL},
                   {0x713c30, 0x000210ec81485740ULL, 0xfffe282444c74800ULL},
                   {0x683d90, 0x5655531024548948ULL, 0x0090ec8148564157ULL},
                   {0x684570, 0x83485308244c8948ULL, 0xfe282444c74830ecULL}};

static void od_stop(void) {
    od_revoke();
    atomic_store(&od.ready, false);
    for (unsigned j = W_COUNT(od_vcalls); j--;)
        if (od.installed[j]
            && campaign_slot(w_image, od_vcalls[j].entry, od_vcalls[j].original, od_vcalls[j].local,
                             false))
            od.installed[j] = false;
}

static void od_install(uintptr_t image, TandemRead read) {
    if (atomic_load(&od.ready))
        return;
    for (unsigned j = 0; j < W_COUNT(od_contract); j++) {
        uint64_t v[2];
        if (!GET(image, od_contract[j].rva, v) || v[0] != od_contract[j].a
            || v[1] != od_contract[j].b)
            return;
    }
    od.read = read;
    for (unsigned j = 0; j < W_COUNT(od_vcalls); j++) {
        if (!OQ_ACTIVE && od_vcalls[j].entry >= AC6_PLAYER_TYPE
            && od_vcalls[j].entry <= AC6_PLAYER_TYPE + 0x718)
            continue;
        if (od.installed[j]
            || !campaign_slot(image, od_vcalls[j].entry, od_vcalls[j].original, od_vcalls[j].local,
                              true)) {
            od_stop();
            return;
        }
        od.installed[j] = true;
    }
    atomic_store_explicit(&od.ready, true, memory_order_release);
}
#endif
