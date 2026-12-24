#ifndef TANDEM_STATION_GRAPH_H
#define TANDEM_STATION_GRAPH_H
#include "world/controller/combat/mounts.h"

/* On offline map NPCs, *both* the engine's AI selector and the
   action graph ask about local control, separately. Choosing a native
   replica command does not take the ordinary graph chooser out of play.
   The graph's own no-autoselect control is scoped to this one dispatch.
   Pending AC6/script commands and the normal animation update may run.
   A separate local priority chooser precedes ordinary row selection: a
   motion command alone, or guarding just +531, doesn't suppress it. */
static inline unsigned og_ord(int32_t row) {
    return row >= -1 && row < 4096 ? (unsigned)(row + 1) : 8191;
}

static inline void og_record(ODDock *dock, const OGEdge *ev, uint8_t prior) {
    /* Single nonblocking transfer to the serial reporting boundary.
       No calls into transport, logging or catalog lookup on workers. */
    if (atomic_exchange_explicit(&dock->writing, true, memory_order_acquire)) {
        atomic_fetch_add(&dock->over, 1);
        return;
    }
    if (og_recordable(!!(ev->flags & 16), prior != 0, ev->pending, ev->before, ev->after)) {
        if (!++dock->ticket)
            ++dock->ticket;
        dock->latest = (OGReceipt){.handle = ev->handle,
                                   .revision = ev->revision,
                                   .number = dock->ticket,
                                   .ordinal = ev->after,
                                   .at = ev->when,
                                   .local = ev->pending < 0 && !(ev->flags & 2)};
    }
    if (dock->events < W_COUNT(dock->event))
        dock->event[dock->events++] = *ev;
    else
        atomic_fetch_add(&dock->over, 1);
    atomic_store_explicit(&dock->writing, false, memory_order_release);
}

static inline OGReceipt og_read(const WRef *actor_ref, int ordinal) {
    ODDock *dock = od_actor(actor_ref->actor);
    if (ordinal < 0 || !dock
        || atomic_exchange_explicit(&dock->writing, true, memory_order_acquire))
        return (OGReceipt){0};
    OGReceipt copy = dock->latest;
    atomic_store_explicit(&dock->writing, false, memory_order_release);
    if (!og_ticket(&copy, actor_ref->handle, atomic_load(&w_revision), ordinal))
        return (OGReceipt){0};
    return copy;
}

static bool og_host_pulse(const WRef *actor_ref, TandemRead read, uint8_t pulse, WTrack *track) {
    int32_t index;
    OGReceipt e = GET(actor_ref->act, 0x30, index) ? og_read(actor_ref, index) : (OGReceipt){0};
    /* A busy graph mailbox is not a second attack. If we already
       exported a row or pulse through the ordinary poll, absorb a
       late receipt for that same instant. A new native entry after
       that poll counts even if row and pulse are identical. */
    if (e.number && e.at && e.at <= track->graph_floor) {
        track->graph_seen = e.number;
        return false;
    }
    bool changed = og_count(e.number, track->graph_seen, pulse, track->pulse);
    if (e.number)
        track->graph_seen = e.number;
    return changed;
}

static bool og_echo(const Campaign *campaign, unsigned i, int row, WTrack *track) {
    OGReceipt e = og_read(&track->ref, row);
    bool recent = og_recent_choice(e, track->graph_seen, w_clock());
    if (e.number)
        track->graph_seen = e.number;
    if (recent && campaign->report)
        campaign->report("og.adopt", i, row, e.number);
    return recent;
}

static inline void og_drain(const Campaign *campaign, unsigned i, ODDock *dock) {
    if (!campaign->report || atomic_exchange_explicit(&dock->writing, true, memory_order_acquire))
        return;
    OGEdge items[W_COUNT(dock->event)];
    unsigned count = dock->events;
    dock->events = 0;
    memcpy(items, dock->event, count * sizeof(*items));
    atomic_store_explicit(&dock->writing, false, memory_order_release);
    for (unsigned j = 0; j < count; j++) {
        const OGEdge *v = items + j;
        if (v->handle != w_track(i)->ref.handle || v->revision != atomic_load(&w_revision))
            continue;
        uint64_t code = ((uint64_t)v->flags << 39) | ((uint64_t)og_ord(v->after) << 26)
                        | (og_ord(v->pending) << 13) | og_ord(v->before);
        uint64_t now = w_clock(), age = now >= v->when ? now - v->when : 0;
        campaign->report("og.edge", i, (int64_t)code,
                         (int64_t)v->serial + ((int64_t)(age < 65536 ? age : 65535) << 32));
    }
}

static inline void og_counts(const Campaign *campaign, unsigned i, ODDock *dock) {
    og_ports(campaign, i, dock);
    unsigned polls = atomic_exchange(&dock->graphs, 0), lock = atomic_exchange(&dock->fenced, 0);
    campaign->report("og.guard", i, polls, lock);
    unsigned priority = atomic_exchange(&dock->priority, 0),
             exempt = atomic_exchange(&dock->exempt, 0);
    if (priority || exempt)
        campaign->report("og.primary", i, priority, exempt);
    unsigned offered = atomic_exchange(&dock->forced, 0);
    if (offered)
        campaign->report("og.higher", i, offered, 0);
    unsigned scripted = atomic_exchange(&dock->scripted, 0),
             other = atomic_exchange(&dock->over, 0);
    if (scripted || other)
        campaign->report("og.other", i, scripted, other);
}

static bool og_check(TandemRead read, uintptr_t actor, uintptr_t act, uint64_t handle) {
    uintptr_t m, n;
    uint64_t check;
    return GET(actor, 0, n) && (n == w_image + ENEMY_TYPE || oq_reserved(read, actor))
           && GET(actor, 8, check) && check == handle && GET(actor, 0x320, m) && GET(m, 0x28, n)
           && n == act && w_owned(w_image, read, act, W_ACTION, actor);
}

/* Require a valid local action table and pending ordinal even when the current transition does not
 * use the priority evaluator. */
static bool og_context(TandemRead read, uintptr_t modules, uintptr_t context, uintptr_t actor) {
    uintptr_t current;
    return GET(modules, 0xc8, current) && current == context
           && w_owned(w_image, read, current, 0x37fc628, actor);
}

static bool og_quiet(TandemRead read, uintptr_t context) {
    int32_t select, special;
    uint8_t choose;
    return GET(context, 0x24, select) && select < 0 && GET(context, 0x90, choose) && !choose
           && GET(context, 0x94, special) && special < 0;
}

#include "world/controller/scheduling/tempo_scope.h"

static uintptr_t og_actor_dispatch(uintptr_t actor, uintptr_t args, uintptr_t caller, bool ac) {
    ODLate stock = (ODLate)(w_image + (ac ? OQ_EARLY : 0x94b190));
    ODDock *dock = od_actor(actor);
    TandemRead read = od.read;
    uintptr_t m, act, executor, cmd, context = 0;
    uint64_t handle;
    int32_t pair[2], out[2];
    uint8_t control[2], stop = 0, priority = 0, pulse = 0, prior = 0;
    if (!dock || caller != w_image + 0x747371 || !atomic_load(&od.ready)
        || !atomic_load(&w_live_lease) || !GET(actor, 8, handle) || !GET(actor, 0x320, m)
        || !GET(m, 0x28, act) || !og_check(read, actor, act, handle) || !GET(actor, 0x80, executor)
        || !GET(executor, 0x58, cmd) || !GET(act, 0x30, pair) || !GET(act, 0x550, control)
        || !GET(act, 0x58, prior))
        return stock(actor, args);
    bool external = cmd == atomic_load(&dock->remote);
    OGEdge e = {.before = pair[0],
                .pending = pair[1],
                .handle = handle,
                .revision = atomic_load(&w_revision),
                .serial = od_number(dock)};
    atomic_fetch_add(&dock->graphs, 1);
    if (GET(m, 0xc8, context) && valid(context)) {
        GET(context, 0x51, stop);
        GET(context, 0x58, priority);
    }
    ODLease lease;
    uintptr_t current;
    bool use = external && !stop && !control[0] && !control[1] && pair[0] >= 0 && pair[0] < 4096
               && pair[1] >= -1 && pair[1] < 4096 && od_load(dock, &lease)
               && lease.ref.ac == (unsigned)ac && lease.ref.actor == actor
               && lease.ref.handle == handle && lease.ref.act == act && lease.ref.modules == m
               && lease.remote == cmd && od_seat(&lease, &current) && current == cmd;
    bool primary = use && !priority && og_context(read, m, context, actor);
    if (primary && !og_quiet(read, context)) {
        atomic_fetch_add(&dock->forced, 1);
        primary = false;
    }
    if (primary) {
        atomic_fetch_add(&dock->priority, 1);
        *(volatile uint8_t *)(context + 0x58) = 1;
    } else if (use)
        atomic_fetch_add(&dock->exempt, 1);
    if (use) {
        *(volatile uint8_t *)(act + 0x551) = 1;
        atomic_fetch_add(&dock->fenced, 1);
    }
    OGPort ports[W_MOUNTS] = {0};
    if (use)
        for (unsigned j = 0; j < W_MOUNTS; j++)
            (void)og_port(dock, &lease, j, &ports[j]);
    float scale = primary && pair[1] < 0 ? of_open(dock, &lease, args, context, pair[0]) : 0.f;
    uintptr_t result = stock(actor, args);
    of_close(dock, actor, act, handle, scale, scale ? lease.tenure : 0);
    if (!og_check(read, actor, act, handle))
        return result;
    if (primary && og_context(read, m, context, actor)
        && *(volatile uint8_t *)(context + 0x58) == 1)
        *(volatile uint8_t *)(context + 0x58) = 0;
    if (use && *(volatile uint8_t *)(act + 0x551) == 1)
        *(volatile uint8_t *)(act + 0x551) = 0;
    if (use)
        for (unsigned j = 0; j < W_MOUNTS; j++)
            og_port_close(dock, ports + j);
    if (GET(act, 0x30, out) && GET(act, 0x58, pulse)
        && (pulse || pair[1] != -1 || pair[0] != out[0])) {
        e.after = out[0];
        e.when = w_clock();
        e.flags = (primary ? 256u : 0) | (external ? 1u : 0) | (use ? 2u : 0) | (stop ? 4u : 0)
                  | (priority ? 8u : 0) | (pulse ? 16u : 0) | (control[0] ? 32u : 0)
                  | (control[1] ? 64u : 0) | (out[1] >= 0 ? 128u : 0);
        if (use && (out[0] != pair[0] || pulse) && pair[1] != out[0])
            atomic_fetch_add(&dock->scripted, 1);
        og_record(dock, &e, prior);
    }
    return result;
}

static __attribute__((noinline)) uintptr_t og_dispatch(uintptr_t actor, uintptr_t args) {
    return og_actor_dispatch(actor, args, (uintptr_t)__builtin_return_address(0), false);
}

static __attribute__((noinline)) uintptr_t oq_dispatch(uintptr_t actor, uintptr_t args) {
    return og_actor_dispatch(actor, args, (uintptr_t)__builtin_return_address(0), true);
}
#endif
