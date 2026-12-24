/* Track the update frame and validate seat ownership before handing it to the campaign. */
#include "game/reader.h"
#include "content/overhauls/common/layout.h"
#include <string.h>

enum {
    WORLD_TYPE = 0x38a0140,
    CALLBACK_LIMIT = 32,
    MAP_CALLBACK = 0x3a5cf38,
    TEST_CALLBACK = 0x3a5e710,
    MAP_TYPE = 0x3a5cfa0,
    TEST_TYPE = 0x3a5e718,
    CHILD_TYPE = 0x3a5cf30,
    MAP_TABLE = 0x4e19b00,
    TEST_TABLE = 0x4e1a088,
    UPDATE_RVA = 0x127d390,
    SERVICE_RVA = 0x4e130f8,
    SERVICE_TYPE = 0x3890f40,
    PUBLISHER_TYPE = 0x3899328,
    HELPER_TYPE = 0x38cfe48
};

typedef struct {
    uint32_t current, next;
    uint8_t again, debug, override;
} Phase;

typedef struct {
    uintptr_t count, callbacks[CALLBACK_LIMIT], types[CALLBACK_LIMIT];
    uintptr_t map, test, shared[2], helper, service, publisher, published;
    uintptr_t first, end, limit, result;
    Phase parent, child;
    enum StepRoute route;
    enum StepPhase phase;
    enum StepReceipt receipt;
} Route;

typedef struct {
    uintptr_t manager, source, local, base, states;
    uint8_t flags[16];
    enum StepProfile profile;
    enum StepPool pool;
} Profiles;

typedef struct {
    uintptr_t session, roster;
    int32_t count, limit;
    uint32_t active;
    enum StepCapacity capacity;
} Capacity;

static bool points(TandemRead read, uintptr_t p, size_t offset, uintptr_t expected) {
    uintptr_t value;
    return GET(p, offset, value) && value == expected;
}

static bool owner(TandemRead read, uintptr_t callback, unsigned offset, uintptr_t *out) {
    return !*out && GET(callback, 8, *out) && valid(*out) && callback == *out + offset;
}

static bool phase(TandemRead read, uintptr_t step, Phase *p) {
    return GET(step, 0x48, p->current) && GET(step, 0x4c, p->next) && GET(step, 0x50, p->again)
           && GET(step, 0x69, p->debug) && (!p->debug || GET(step, 0xa8, p->override));
}

static bool steady(const Phase *p, unsigned index) {
    return p->current == index && p->next == index && !p->again && !p->override;
}

/* The local-relative branch appends even a null result. Never chase the
   appended pointer. Only the separate player-slot census can identify it. */
static enum StepReceipt receipt(TandemRead read, Route *v, const BodyIdentity *body) {
    if (!GET(v->test, 0x100, v->first) || !GET(v->test, 0x108, v->end)
        || !GET(v->test, 0x110, v->limit))
        return RECEIPT_UNKNOWN;
    if (!v->first && !v->end && !v->limit)
        return RECEIPT_EMPTY;
    if (!valid(v->first) || !valid(v->limit) || v->first > v->end || v->end > v->limit
        || ((v->first | v->end | v->limit) & 7) || v->limit - v->first > 64 * 8)
        return RECEIPT_UNKNOWN;
    if (v->first == v->end)
        return RECEIPT_EMPTY;
    if (v->end - v->first > 8)
        return RECEIPT_MULTIPLE;
    if (!GET(v->first, 0, v->result))
        return RECEIPT_UNKNOWN;
    if (!v->result)
        return RECEIPT_NULL;
    if (!valid(v->result))
        return RECEIPT_UNKNOWN;
    if (v->result != body->actor)
        return RECEIPT_OTHER;
    uintptr_t slot = body->rows + (body->handle & 0xfffff) * 16;
    uintptr_t table;
    if (!points(read, slot, 0, body->actor) || !points(read, body->actor, 0x10, slot)
        || !points(read, body->actor, 8, body->handle) || !GET(body->actor, 0x320, table)
        || !points(read, table, 0x68, body->physics))
        return RECEIPT_UNKNOWN;
    return RECEIPT_BODY;
}

static bool published(uintptr_t image, TandemRead read, Route *v) {
    return GET(v->test, 0xc8, v->helper) && points(read, v->helper, 0, image + HELPER_TYPE)
           && GET(image, SERVICE_RVA, v->service)
           && points(read, v->service, 0, image + SERVICE_TYPE)
           && GET(v->service, 0x48, v->publisher)
           && points(read, v->publisher, 0, image + PUBLISHER_TYPE)
           && GET(v->publisher, 0x48, v->published) && v->published == v->helper;
}

static bool update_identity(uintptr_t image, TandemRead read) {
    if (points(read, image, TEST_TABLE, image + UPDATE_RVA))
        return true;
    extern bool pair_owns_update(uintptr_t image, TandemRead read);
    return pair_owns_update(image, read);
}

static void route_view(uintptr_t image, TandemRead read, const TandemIdentity *self,
                       const BodyIdentity *body, Route *v) {
    uintptr_t world = self->world;
    if (!points(read, world, 0, image + WORLD_TYPE) || !points(read, world, 0x18, self->maps)
        || !GET(world, 0x3c8, v->count) || v->count > CALLBACK_LIMIT)
        return;
    uintptr_t array = (world + 0x2c0 + 7) & ~(uintptr_t)7;
    for (unsigned i = 0; i < v->count; ++i) {
        if (!GET(array, i * 8, v->callbacks[i]) || !GET(v->callbacks[i], 0, v->types[i])
            || !valid(v->types[i]))
            return;
        if (v->types[i] == image + MAP_CALLBACK && !owner(read, v->callbacks[i], 0x2a0, &v->map))
            return;
        if (v->types[i] == image + TEST_CALLBACK && !owner(read, v->callbacks[i], 0xd0, &v->test))
            return;
    }
    if (!v->test) {
        v->route = ROUTE_ABSENT;
        return;
    }
    if (!v->map || !points(read, v->map, 0, image + MAP_TYPE)
        || !points(read, v->map, 0x10, image + MAP_TABLE) || !points(read, v->map, 0xb8, self->maps)
        || !points(read, v->map, 0x108, world) || !points(read, v->map, 0x130, image + CHILD_TYPE)
        || !points(read, v->map, 0x138, v->test) || !points(read, v->test, 0, image + TEST_TYPE)
        || !points(read, v->test, 0x10, image + TEST_TABLE) || !update_identity(image, read))
        return;
    for (unsigned i = 0; i < 2; ++i) {
        if (!GET(world, 0x20 + 0x20 * i, v->shared[i]) || (v->shared[i] && !valid(v->shared[i]))
            || !points(read, v->map, 0x100 + 16 * i, v->shared[i])
            || !points(read, v->test, 0xb8 + 8 * i, v->shared[i]))
            return;
    }
    v->route = published(image, read, v) ? ROUTE_PUBLISHED : ROUTE_REGISTERED;
    if (phase(read, v->map, &v->parent) && phase(read, v->test, &v->child))
        v->phase = !steady(&v->parent, 0x11) || !steady(&v->child, 0)
                       ? PHASE_TRANSITION
                       : (v->shared[0] && v->shared[1] ? PHASE_UPDATE : PHASE_UNKNOWN);
    v->receipt = receipt(read, v, body);
}

/* Mirror the engine's FIRST zero state byte, not any free entry of our
   choosing. Compute ranges only: no profile payload or identifier reads.
   A spare is neither reserved nor initialized by this observation. */
static enum StepPool pool_view(TandemRead read, Profiles *p) {
    const unsigned stride = 0x16a0;
    if (!p->manager)
        return POOL_MISSING;
    if (!GET(p->manager, 0x10, p->base) || !GET(p->manager, 0x18, p->states))
        return POOL_UNKNOWN;
    if (!p->base || !p->states)
        return POOL_MISSING;
    if (!valid(p->base) || !valid(p->base + sizeof(p->flags) * stride - 1)
        || !GET(p->states, 0, p->flags))
        return POOL_UNKNOWN;
    for (unsigned i = 0; i < sizeof(p->flags); ++i) {
        if (p->flags[i])
            continue;
        if (!valid(p->local) || !valid(p->source))
            return POOL_UNKNOWN;
        uintptr_t first = p->base + i * stride;
        return (first < p->local + stride && p->local < first + stride)
                       || (first < p->source + stride && p->source < first + stride)
                   ? POOL_ALIAS
                   : POOL_SPARE;
    }
    return POOL_FULL;
}

static void inputs(uintptr_t image, TandemRead read, uintptr_t flow, const TandemIdentity *self,
                   Profiles *p, Capacity *c) {
    if (GET(image, AC6_PROFILES_RVA, p->manager)
        && (!p->manager || GET(p->manager, 8, p->source))) {
        if (!p->source)
            p->profile = PROFILE_MISSING;
        else if (valid(p->source) && GET(self->actor, 0x4700, p->local) && valid(p->local))
            p->profile = p->source == p->local ? PROFILE_SHARED : PROFILE_DISTINCT;
        p->pool = pool_view(read, p);
    }
    if (!GET(image, AC6_SESSION_RVA, c->session) || !GET(c->session, 8, c->active)
        || !GET(c->session, 0x160, c->limit) || !GET(flow, 0xe88, c->roster)
        || !GET(c->roster, 0x18, c->count) || c->limit < 0 || c->limit > 9 || c->count < 0
        || c->count > 9)
        return;
    c->capacity = c->count < c->limit ? CAPACITY_ROOM : CAPACITY_BLOCKED;
}

/* AC6's runtime PARAM *index* is sorted; the on-disk directory is not.
   Read only the two known keys and the authored assembly reference. */
enum { REPOSITORY = 0x4e27300 };

typedef struct {
    uintptr_t file, resource, data;
    uint32_t bytes, count, key, index;
    uint16_t rows, format;
    uint64_t offset;

    struct {
        uint32_t key, index;
    } path[10];
} Lookup;

typedef struct {
    uintptr_t repo;
    Lookup mission, assembly;
    uint32_t reference;
    enum StepAssembly verdict;
} Template;

static enum StepAssembly lookup(TandemRead read, uintptr_t repo, unsigned type, uint32_t id,
                                unsigned count, unsigned size, unsigned stride, Lookup *v) {
    uintptr_t table = repo + 0x48 * type;
    uint32_t files;
    if (!valid(repo) || !GET(table, 0x80, files) || files < 1 || files > 8
        || !GET(table, 0x88, v->file) || !GET(v->file, 0x80, v->resource)
        || !GET(v->resource, 0x80, v->data) || !valid(v->data) || !GET(v->data - 16, 0, v->bytes)
        || !GET(v->data - 16, 4, v->count) || !GET(v->data, 10, v->rows)
        || !GET(v->data, 0x2d, v->format))
        return ASSEMBLY_UNKNOWN;
    /* Match this layout before following any index or offset. */
    unsigned padded = (size + 15u) & ~15u;
    if (v->format != 0x0785 || v->bytes < size || v->bytes > padded || v->rows != count
        || v->count != count || count > 1023)
        return ASSEMBLY_UNKNOWN;
    unsigned lo = 0, hi = count;
    for (unsigned i = 0; lo < hi && i < 10; ++i) {
        unsigned mid = lo + (hi - lo - 1) / 2;
        if (!GET(v->data, padded + 8 * mid, v->path[i]))
            return ASSEMBLY_UNKNOWN;
        if (v->path[i].key < id)
            lo = mid + 1;
        else if (v->path[i].key > id)
            hi = mid;
        else {
            v->index = v->path[i].index;
            if (v->index >= count)
                return ASSEMBLY_UNKNOWN;
            unsigned at = 64 + 24 * v->index;
            if (!GET(v->data, at, v->key) || !GET(v->data, at + 8, v->offset))
                return ASSEMBLY_UNKNOWN;
            if (v->key != id || v->offset != 64 + 24 * count + v->index * stride
                || v->offset + stride > size)
                return ASSEMBLY_MISMATCH;
            return ASSEMBLY_MATCHED;
        }
    }
    return lo == hi ? ASSEMBLY_MISMATCH : ASSEMBLY_UNKNOWN;
}

static void template_view(uintptr_t image, TandemRead read, Template *v) {
    if (!GET(image, REPOSITORY, v->repo))
        return;
    /* Armoury leaves the opening assembly unassigned. Its first training
       AC is a complete, indexed seed for the empty seat. This never starts
       a training mission or substitutes that design for the other pilot. */
    v->verdict = lookup(read, v->repo, 0x91, TD_SEED_MISSION, TD_MISSIONS, TD_MISSION_BYTES, 352,
                        &v->mission);
    if (v->verdict != ASSEMBLY_MATCHED)
        return;
    if (!GET(v->mission.data, v->mission.offset + 284, v->reference)) {
        v->verdict = ASSEMBLY_UNKNOWN;
        return;
    }
    v->verdict = v->reference != TD_SEED_AC ? ASSEMBLY_MISMATCH
                                            : lookup(read, v->repo, 0x24, TD_SEED_AC, TD_CHARACTERS,
                                                     TD_CHARACTER_BYTES, 404, &v->assembly);
}

StepSample step_sample(uintptr_t image, TandemRead read, uintptr_t flow, const TandemIdentity *self,
                       const BodyIdentity *body, const WorldSample *world,
                       enum SelectionGate gate) {
    StepSample s = {0};
    Template templates[2];
    memset(templates, 0, sizeof(templates));
    Route routes[2];
    Profiles profiles[2];
    Capacity caps[2];
    memset(routes, 0, sizeof(routes));
    memset(profiles, 0, sizeof(profiles));
    memset(caps, 0, sizeof(caps));
    /* Registration increments the count before publishing the pointer.
       Compare the entire list, including unrelated callback identities. */
    for (unsigned i = 0; i < 2; ++i) {
        if (!points(read, image, AC6_WORLD_RVA, self->world)
            || !points(read, image, AC6_CHARS_RVA, self->manager)
            || !points(read, self->manager, 0xa5a0, self->actor))
            return s;
        route_view(image, read, self, body, &routes[i]);
        inputs(image, read, flow, self, &profiles[i], &caps[i]);
        if (self->mission == 2010 && self->replay == 0)
            template_view(image, read, &templates[i]);
    }
    if (!memcmp(templates, templates + 1, sizeof(*templates)))
        s.assembly = templates->verdict;
    const Route *r = routes;
    if (!memcmp(r, r + 1, sizeof(*r))) {
        s.route = r->route;
        s.phase = r->phase;
        s.receipt = r->receipt;
    }
    if (!memcmp(profiles, profiles + 1, sizeof(*profiles))) {
        s.profile = profiles->profile;
        s.pool = profiles->pool;
    }
    /* The count is cached. Do not report spare capacity when a known
       discrepancy exists, even if the signed comparison alone passes. */
    const Capacity *c = caps;
    if (!memcmp(c, c + 1, sizeof(*c)) && points(read, image, AC6_FLOW_RVA, flow)
        && gate != GATE_UNKNOWN && (gate == GATE_INACTIVE) == !c->active
        && ((world->roster == ROWS_EMPTY && c->count == 0)
            || (world->roster == ROWS_SOLO && c->count == 1)
            || (world->roster == ROWS_PAIR && c->count == 2)))
        s.capacity = c->capacity;
    return s;
}

#include "game/seat_binding.h"

typedef struct {
    enum SeatCheck result;
    const char *reason;
} PinStatus;

static bool director_state(uintptr_t image, TandemRead read, uintptr_t *remo, uintptr_t *director,
                           uint32_t *clip) {
    return GET(image, 0x4e17a80, *remo) && points(read, *remo, 0, image + 0x3a38fe0)
           && GET(*remo, 8, *director) && points(read, *director, 0, image + 0x3a3e818)
           && GET(*director, 0x150, *clip);
}

bool guest_movie_active(uintptr_t image, TandemRead read, const GuestSeat *seat) {
    uintptr_t remo, director;
    uint32_t clip;
    return director_state(image, read, &remo, &director, &clip) && seat->remo == remo
           && seat->director == director && (clip & 1);
}

/* Stronger than the passive labels. A profile is eligible only at the
   original object's first unused entry, before either tester has used it.
   Only the first passive read lacks an independently supplied frame step. */
static PinStatus pin_once(uintptr_t image, TandemRead read, const TandemIdentity *self,
                          const uintptr_t *step, GuestSeat *seat, const GuestSeat *held,
                          uint32_t expected, bool pair) {
    Route route = {0};
    Profiles profiles = {0};
    Capacity cap = {0};
    Template t = {0};
    uint32_t phase_index, used, local_id, free_id;
    uint8_t finish, main_profile, guest_profile;
    uintptr_t begin, end, remo, director;
    uint32_t clip;
    if (!GET(image, AC6_FLOW_RVA, seat->flow) || !valid(seat->flow)
        || !points(read, image, AC6_WORLD_RVA, self->world)
        || !points(read, image, AC6_CHARS_RVA, self->manager)
        || !points(read, self->manager, 0xa5a0, self->actor)
        || !GET(self->actor, 8, seat->local_handle))
        return (PinStatus){SEAT_CHANGED, "pilot-changed"};
    route_view(image, read, self, &(BodyIdentity){0}, &route);
    if (route.route == ROUTE_UNKNOWN)
        return (PinStatus){SEAT_ROUTE, "step-unknown"};
    if (route.route == ROUTE_ABSENT)
        return (PinStatus){SEAT_ROUTE, "step-absent"};
    if (route.route != ROUTE_PUBLISHED)
        return (PinStatus){SEAT_ROUTE, "step-unpublished"};
    if (route.phase != PHASE_UPDATE || (step && route.test != *step))
        return (PinStatus){SEAT_ROUTE, "step-phase"};
    if (route.receipt != RECEIPT_EMPTY)
        return (PinStatus){SEAT_ROUTE, "step-receipt"};
    if (!GET(route.map, 0x140, finish))
        return (PinStatus){SEAT_ROUTE, "finish-unreadable"};
    if (finish)
        return (PinStatus){SEAT_ROUTE, "finish-request"};
    if (!GET(route.test, 0xf0, used) || used)
        return (PinStatus){SEAT_ROUTE, "step-counter"};
    if (!director_state(image, read, &remo, &director, &clip))
        return (PinStatus){SEAT_ROUTE, "remo-unavailable"};
    if (clip & 1)
        return (PinStatus){SEAT_ROUTE, "remo-active"};
    if (!points(read, image, GUEST_STEP_TABLE + 8, image + GUEST_LABEL))
        return (PinStatus){SEAT_ROUTE, "step-label"};
    if (!GET(image, 0x4e15530, seat->settings) || !valid(seat->settings))
        return (PinStatus){SEAT_ROUTE, "settings-unavailable"};
    inputs(image, read, seat->flow, self, &profiles, &cap);
    if (cap.active)
        return (PinStatus){SEAT_SESSION, "session-active"};
    if (pair ? (cap.count != 2 || cap.limit < 2 || cap.limit > 9)
             : (cap.capacity != CAPACITY_ROOM || cap.count != 1))
        return (PinStatus){SEAT_SESSION, "roster-capacity"};
    if (!GET(cap.session, 0x10, phase_index) || phase_index)
        return (PinStatus){SEAT_SESSION, "session-phase"};
    if (!GET(cap.session, 0x68, begin) || !GET(cap.session, 0x70, end) || begin != end)
        return (PinStatus){SEAT_SESSION, "session-records"};
    if (profiles.profile != PROFILE_SHARED)
        return (PinStatus){SEAT_POOL, "profile-source"};
    if (!held && profiles.pool != POOL_SPARE)
        return (PinStatus){SEAT_POOL, "pool-unavailable"};
    if (!valid(profiles.base) || (profiles.base & 15) || !valid(profiles.states))
        return (PinStatus){SEAT_POOL, "pool-layout"};
    if (!points(read, profiles.local, 0, image + GUEST_PROFILE))
        return (PinStatus){SEAT_POOL, "primary-type"};
    if (!GET(profiles.local, 0x1418, main_profile) || main_profile != 1)
        return (PinStatus){SEAT_POOL, "primary-profile"};
    if (!GET(profiles.local, 8, local_id) || local_id == 1)
        return (PinStatus){SEAT_POOL, "primary-number"};
    if (!points(read, profiles.base - 8, 0, 16))
        return (PinStatus){SEAT_POOL, "profile-count"};
    if (!points(read, profiles.base - 16, 0, profiles.base - 16))
        return (PinStatus){SEAT_POOL, "profile-header"};
    /* Case 2's initial counter supplies guest ID 1. Never allocate it if
       another pool record already has this number, even with stale flags. */
    uintptr_t chosen = held ? held->index : 16;
    if (held && (chosen >= 16 || profiles.flags[chosen] != 1))
        return (PinStatus){SEAT_POOL, "pool-state"};
    for (unsigned i = 0; i < 16; ++i) {
        uintptr_t record = profiles.base + i * GUEST_STRIDE;
        uint32_t number;
        if (!GET(record, 8, number))
            return (PinStatus){SEAT_POOL, "pool-unreadable"};
        if (number == 1 && (!held || i != chosen))
            return (PinStatus){SEAT_POOL, "guest-number-used"};
        if (!profiles.flags[i] && chosen == 16)
            chosen = i;
    }
    uint8_t auxiliary;
    if (chosen >= 16 || !GET(profiles.manager, 0x149 + chosen, auxiliary) || auxiliary)
        return (PinStatus){SEAT_POOL, "pool-auxiliary"};
    memcpy(seat->pool_state, profiles.flags, 16);
    if (held)
        seat->pool_state[chosen] = 0; /* the single change that we own */
    seat->slot = profiles.base + chosen * GUEST_STRIDE;
    if (!points(read, seat->slot, 0, image + GUEST_PROFILE))
        return (PinStatus){SEAT_POOL, "guest-type"};
    if (!points(read, seat->slot, 0x230, image + 0x3745970))
        return (PinStatus){SEAT_POOL, "guest-layout"};
    if (!points(read, seat->slot, 0xdf0, seat->slot))
        return (PinStatus){SEAT_POOL, "guest-self"};
    if (!points(read, seat->slot, 0x1518, UINT64_MAX)
        || !points(read, seat->slot, 0x1520, UINT64_MAX))
        return (PinStatus){SEAT_POOL, "guest-sentinels"};
    if (!GET(seat->slot, 0x1418, guest_profile) || guest_profile)
        return (PinStatus){SEAT_POOL, "guest-profile"};
    if (!GET(seat->slot, 8, free_id) || free_id != expected)
        return (PinStatus){SEAT_POOL, "guest-number"};
    template_view(image, read, &t);
    if (t.verdict != ASSEMBLY_MATCHED)
        return (PinStatus){SEAT_TEMPLATE, "assembly-unavailable"};
    seat->director = director;
    seat->remo = remo;
    seat->repository = t.repo;
    seat->mission_data = t.mission.data;
    seat->assembly_file = t.assembly.file;
    seat->map_service = route.shared[0];
    seat->world = self->world;
    seat->maps = self->maps;
    seat->record = self->record;
    seat->manager = self->manager;
    seat->actor = self->actor;
    seat->physics = self->physics;
    seat->map = route.map;
    seat->step = route.test;
    seat->helper = route.helper;
    seat->roster = cap.roster;
    seat->session = cap.session;
    seat->owner = profiles.manager;
    seat->primary = profiles.local;
    seat->primary_id = local_id;
    seat->base = profiles.base;
    seat->flags = profiles.states;
    seat->index = chosen;
    seat->assembly = t.assembly.data + t.assembly.offset;
    return (PinStatus){SEAT_READY, "candidate"};
}

static PinStatus checked_pin(uintptr_t image, TandemRead read, const TandemIdentity *self,
                             const uintptr_t *step, GuestSeat *out) {
    GuestSeat a = {0}, b = {0};
    PinStatus status = pin_once(image, read, self, step, &a, NULL, UINT32_MAX, false);
    if (status.result != SEAT_READY)
        return status;
    if (pin_once(image, read, self, &a.step, &b, NULL, UINT32_MAX, false).result != SEAT_READY
        || memcmp(&a, &b, sizeof(a)))
        return (PinStatus){SEAT_CHANGED, "context-changed"};
    if (out)
        *out = a;
    return status;
}

const char *guest_seat_reason(uintptr_t image, TandemRead read, const TandemIdentity *self) {
    if (!self || self->mission != 2010 || self->replay != 0 || !valid(self->physics))
        return "outside-mission";
    return checked_pin(image, read, self, NULL, NULL).reason;
}

enum SeatCheck guest_find_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                               uintptr_t step, GuestSeat *out) {
    return checked_pin(image, read, self, &step, out).result;
}

bool guest_recheck_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                        const GuestSeat *proof, uint32_t expected_number) {
    GuestSeat seat = {0};
    return pin_once(image, read, self, &proof->step, &seat, proof, expected_number, false).result
               == SEAT_READY
           && !memcmp(&seat, proof, sizeof(seat));
}

bool guest_pair_valid(uintptr_t image, TandemRead read, const TandemIdentity *self,
                      const GuestSeat *proof) {
    GuestSeat seat = {0};
    return pin_once(image, read, self, &proof->step, &seat, proof, 1, true).result == SEAT_READY
           && !memcmp(&seat, proof, sizeof(seat));
}

/* Do not reset, release or re-equip the pilot just because the map changed.
   Same-profile carry requires an intact owned reservation and a fresh copy
   of all *current* map fields. The caller proves prior map teardown. */
enum SeatCheck guest_carried_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                                  uintptr_t step, const GuestSeat *profile, GuestSeat *pin) {
    if (!profile || !profile->slot || profile->index >= 16 || profile->slot == profile->primary
        || self->mission < 1 || self->replay < 0)
        return SEAT_POOL;
    GuestSeat seat = {0};
    PinStatus a = pin_once(image, read, self, step ? &step : NULL, &seat, profile, 1, false);
    if (a.result != SEAT_READY)
        return a.result;
    if (profile->slot != seat.slot || profile->owner != seat.owner || profile->base != seat.base
        || profile->flags != seat.flags || profile->primary != seat.primary
        || profile->primary_id != seat.primary_id || profile->index != seat.index
        || memcmp(profile->pool_state, seat.pool_state, sizeof(seat.pool_state)))
        return SEAT_POOL;
    uintptr_t queue;
    uint32_t pending;
    if (!GET(image, 0x4f30b20, queue) || !valid(queue) || !GET(queue, 0x60, pending) || pending
        || !points(read, image, 0x4f30b20, queue)
        || !guest_recheck_seat(image, read, self, &seat, 1))
        return SEAT_CHANGED;
    *pin = seat;
    return SEAT_READY;
}
