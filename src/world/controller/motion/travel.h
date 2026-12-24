#ifndef TANDEM_STATION_TRAVEL_H
#define TANDEM_STATION_TRAVEL_H
/* Apply only the displacement the controller requested but physics did not consume. Never replay a
 * completed movement or substitute a network transform. */
typedef void (*ODBodyRead)(uintptr_t, float *);
typedef void (*ODBodySet)(uintptr_t, const float *);
typedef uintptr_t (*ODLate)(uintptr_t, uintptr_t);

/* translation and turning do not share a consumer. AC6 still consumes
   the +20 angular delta AFTER our late actor callback. Applying it there
   too produces a two-cycle oscillation. Audit the following tick rather
   than touching the actor's rotation. Ignore extremely small steps and
   near-half-turns where the three hypotheses would be ambiguous. */
static void od_heading(ODDock *dock, const ODTravel *previous, const ODTravel *now) {
    if (!previous->serial || previous->actor != now->actor || previous->body != now->body
        || previous->cmd != now->cmd || previous->handle != now->handle
        || previous->revision != now->revision || !w_recent(now->at, previous->at, 60))
        return;
    double turn = previous->turn[1], change = now->angles[1] - previous->angles[1];
    if (!(fabs(turn) > .02 && fabs(turn) < 1.55))
        return;
    unsigned result = 3;
    for (unsigned n = 0; n < 3; n++)
        if (fabs(remainder(change - n * turn, 6.283185307179586)) < .005) {
            result = n;
            break;
        }
    atomic_fetch_add(&dock->heading[result], 1);
}

static void od_heading_report(const Campaign *campaign, unsigned i, ODDock *dock) {
    if (!campaign->report)
        return;
    unsigned zero = atomic_exchange(&dock->heading[0], 0),
             one = atomic_exchange(&dock->heading[1], 0),
             two = atomic_exchange(&dock->heading[2], 0),
             other = atomic_exchange(&dock->heading[3], 0);
    if (zero || one || two || other)
        campaign->report("od.heading", i, zero + 65536LL * one, two + 65536LL * other);
}

static void od_record_step(ODDock *dock, const ODLease *lease, float seconds) {
    TandemRead read = od.read;
    if (lease->body_translation || !lease->serial || atomic_load(&dock->taken) != lease->serial)
        return;
    ODTravel record = {.actor = lease->ref.actor,
                       .body = lease->ref.body,
                       .handle = lease->ref.handle,
                       .cmd = lease->remote,
                       .revision = lease->revision,
                       .serial = lease->serial,
                       .at = w_clock()};
    if (!GET(lease->ref.body, 0x60, record.from) || !GET(lease->remote, 0x130, record.step)
        || !GET(lease->remote, 0x20, record.turn) || od_length(record.step) > 120000)
        return;
    _Alignas(16) float angles[4] = {0};
    ((ODBodyRead)(w_image + 0x8c7a20))(record.body, angles);
    for (unsigned j = 0; j < 3; j++) {
        if (!(fabsf(record.from[j]) < 500000.f && fabsf(angles[j]) < 6.29f
              && fabsf(record.turn[j]) <= 3.16f))
            return;
        record.angles[j] = angles[j];
    }
    if (!od_try(dock)) {
        atomic_fetch_add(&dock->conflict, 1);
        return;
    }
    ODTravel previous = dock->travel;
    bool served = lease->course.interval && ou_serviced(read, record.actor, seconds);
    ou_propose(dock, lease, &record, seconds, served ? steer_clock() : 0);
    dock->travel = record;
    if (atomic_exchange(&dock->moving, true))
        atomic_fetch_add(&dock->overwritten, 1);
    od_drop(dock);
    od_heading(dock, &previous, &record);
}

static unsigned od_separation(const float *a, const float *b) {
    float delta[4] = {0};
    for (unsigned j = 0; j < 3; j++)
        delta[j] = a[j] - b[j];
    return od_length(delta);
}

/* Apply only at the native movement-input boundary. Remember that
   later physics output can appear writable and still be superseded. */
static void od_finish(ODDock *dock, uintptr_t actor, bool engine) {
    ODTravel record = {0};
    ODLease lease;
    if (!atomic_load(&dock->moving) || !od_try(dock))
        return;
    bool have = atomic_exchange(&dock->moving, false);
    if (have)
        record = dock->travel;
    od_drop(dock);
    if (!have || !od_load(dock, &lease) || lease.body_translation || !atomic_load(&dock->engaged)
        || lease.serial != record.serial || lease.serial != od_number(dock)
        || lease.remote != record.cmd || record.revision != lease.revision
        || lease.revision != atomic_load(&w_revision) || record.actor != actor
        || lease.ref.actor != actor || record.handle != lease.ref.handle
        || lease.ref.body != record.body || !w_recent(w_clock(), record.at, 90)
        || w_clock() >= lease.expires)
        return;
    TandemRead read = od.read;
    uintptr_t cmd = 0, thrower = 0, companion = 0;
    /* A reserved map AC also has +3B2, but fails the engine's human
       predicate through +178. Seat validation rechecks the complete
       authored AC identity, not just that byte or an incoming class. */
    uint8_t ac_body = 0;
    if (!od_seat(&lease, &cmd) || cmd != record.cmd || !GET(actor, 0x3b2, ac_body)
        || ac_body != lease.ref.ac || !GET(lease.ref.modules, 0x88, thrower)
        || !w_owned(w_image, read, thrower, 0x3826bd8, actor)
        || ((ODAttached)(w_image + 0x8f5300))(thrower) || !GET(lease.ref.modules, 0x118, companion)
        || !valid(companion)) {
        atomic_fetch_add(&dock->carried, 1);
        return;
    }
    uintptr_t owner = 0;
    if (!GET(companion, 8, owner) || owner != actor) {
        atomic_fetch_add(&dock->carried, 1);
        return;
    }
    _Alignas(16) float present[4], next[4] = {0, 0, 0, 1}, after[4];
    if (!GET(record.body, 0x60, present))
        return;
    for (unsigned j = 0; j < 3; j++)
        next[j] = record.from[j] + record.supplement[j];
    unsigned before = od_length(record.step);
    unsigned left = od_separation(next, present);
    unsigned natural = od_separation(record.from, present);
    if (left > 120000 || natural > 120000 || !w_keep(&lease.ref, read))
        return;
    if (engine)
        atomic_fetch_add(&dock->posted, 1);
    else
        atomic_fetch_add(&dock->late, 1);
    atomic_fetch_add(&dock->input_mm, before);
    atomic_fetch_add(&dock->post_mm, left);
    atomic_fetch_add(&dock->local_mm, natural);
    if (left > 8) {
        ((ODBodySet)(w_image + 0x704ed0))(lease.ref.control, next);
        atomic_fetch_add(&dock->position, 1);
    }
    if (GET(record.body, 0x60, after)) {
        unsigned final = od_separation(next, after);
        /* A fallback can run after the next sample was taken. It is
           still useful for timing but not evidence of a reversal. */
        ou_receipt(dock, &record, present, after, engine && left > 8 && final < 250);
        if (final < 200000)
            atomic_fetch_add(&dock->after_mm, final);
        unsigned applied = od_separation(after, present);
        if (applied < 200000)
            atomic_fetch_add(&dock->net_mm, applied);
    }
}

static uintptr_t od_end_body(uintptr_t actor, uintptr_t args, uintptr_t ret, bool ac) {
    uintptr_t result = ((ODLate)(w_image + (ac ? OQ_LATE : 0x94b1a0)))(actor, args);
    if (ret == w_image + 0x7473e1) {
        ODDock *dock = od_actor(actor);
        if (dock) {
            atomic_fetch_add(&dock->seen, 1);
            od_finish(dock, actor, true);
        }
    }
    return result;
}

static __attribute__((noinline)) uintptr_t od_end_actor(uintptr_t actor, uintptr_t args) {
    return od_end_body(actor, args, (uintptr_t)__builtin_return_address(0), false);
}

static __attribute__((noinline)) uintptr_t oq_end_actor(uintptr_t actor, uintptr_t args) {
    return od_end_body(actor, args, (uintptr_t)__builtin_return_address(0), true);
}
#endif
