/* Passive view of the game's own state. No gameplay functions are called. */
#include "game/reader.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
extern bool player_inputs(uintptr_t, const ControlIdentity *, uintptr_t, uintptr_t);

/* Both map and flag lookups use ordered trees. Never execute a game vtable. */
static uintptr_t tree(uintptr_t sentinel, uint32_t wanted, TandemRead read) {
    uintptr_t node;
    if (!GET(sentinel, 8, node))
        return 0;
    for (unsigned i = 0; i < 48 && node != sentinel; ++i) {
        uint8_t end;
        uint32_t key;
        if (!GET(node, 0x19, end) || end || !GET(node, 0x20, key))
            return 0;
        if (key == wanted)
            return node;
        uintptr_t next;
        if (!GET(node, key < wanted ? 0x10 : 0, next) || next == node)
            return 0;
        node = next;
    }
    return 0;
}

static uintptr_t flag_block(uintptr_t manager, uint32_t width, uint32_t category, TandemRead read) {
    uintptr_t sentinel, node, block;
    uint32_t kind;
    if (!GET(manager, 0x38, sentinel))
        return 0;
    node = tree(sentinel, category, read);
    if (!GET(node, 0x28, kind))
        return 0;
    if (kind == 1) {
        uint32_t slot, slots, stride;
        if (!GET(node, 0x30, slot) || !GET(manager, 0x24, slots) || slot >= slots
            || !GET(manager, 0x20, stride) || stride < (width + 7) / 8 || !GET(manager, 0x28, block)
            || !valid(block))
            return 0;
        uint64_t displacement = (uint64_t)stride * slot;
        return displacement <= UINT32_MAX ? block + displacement : 0;
    }
    if (kind == 2 && GET(node, 0x30, block))
        return block;
    return 0;
}

int tandem_flag(uintptr_t image, TandemRead read, uint32_t id) {
    uintptr_t manager, again, block;
    uint32_t width, check;
    uint8_t a, b;
    if (!GET(image, AC6_FLAGS_RVA, manager) || !GET(manager, 0x1c, width) || !width
        || width > 1000000)
        return UNKNOWN;
    uint32_t category = id / width, bit = id % width;
    block = flag_block(manager, width, category, read);
    if (!GET(block, bit / 8, a) || !GET(manager, 0x1c, check) || width != check
        || flag_block(manager, width, category, read) != block || !GET(block, bit / 8, b) || a != b
        || !GET(image, AC6_FLAGS_RVA, again) || manager != again)
        return UNKNOWN;
    return (a >> (7 - bit % 8)) & 1;
}

static void observe_flags(uintptr_t manager, TandemRead read, int8_t *flags) {
    uint32_t width;
    if (!GET(manager, 0x1c, width) || !width || width > 1000000)
        return;
    uint32_t last = UINT32_MAX;
    uintptr_t block = 0;
    for (size_t i = 0; i < WATCH_COUNT; ++i) {
        uint32_t category = watched[i] / width, bit = watched[i] % width;
        if (last != category) {
            last = category;
            block = flag_block(manager, width, category, read);
        }
        uint8_t byte;
        if (GET(block, bit / 8, byte))
            flags[i] = (int8_t)((byte >> (7 - bit % 8)) & 1);
    }
}

static uintptr_t map_record(uintptr_t image, uintptr_t maps, uint32_t key, TandemRead read) {
    uint32_t area = key >> 24;
    /* Other families have additional normalization. Never guess on those. */
    if (key == UINT32_MAX || (area >= 60 && area < 90))
        return 0;
    int32_t count;
    if (!GET(maps, 0x38, count) || count <= 0 || count > 256)
        return 0;
    for (int i = 0; i < count; i++) {
        uintptr_t entry, type;
        uint8_t tag;
        if (!GET(maps, 0x40 + 8 * i, entry) || !GET(entry, 11, tag))
            return 0;
        if (tag != area)
            continue;
        if (!GET(entry, 0, type))
            return 0;
        if (type == image + AC6_TREE_TYPE) {
            uintptr_t head, record;
            if (!GET(entry, 0x40, head))
                return 0;
            uintptr_t item = tree(head, key, read);
            return GET(item, 0x28, record) ? record : 0;
        }
        if (type == image + AC6_LIST_TYPE) {
            int32_t size;
            uintptr_t rows;
            if (!GET(entry, 0x40, size) || size <= 0 || size > 256 || !GET(entry, 0x48, rows)
                || !valid(rows))
                return 0;
            for (int j = 0; j < size; j++) {
                uintptr_t row = rows + 0xb0 * j;
                uint32_t stored;
                if (!GET(row, 8, stored))
                    return 0;
                if (stored == key)
                    return row;
            }
        }
        return 0;
    }
    return 0;
}

static bool read_position(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t *body,
                          int32_t result[3], bool *tag_race) {
    uintptr_t part, owner, table, physics, verify;
    float xyz[3], delta;
    uint32_t tag, adjusted_tag, again, adjusted_again;
    if (!GET(actor, 0, verify) || verify != image + AC6_PLAYER_TYPE || !GET(actor, 0x80, part)
        || !GET(part, 0x10, owner) || owner != actor || !GET(owner, 0x320, table)
        || !GET(table, 0x68, physics) || !GET(physics, 0, verify)
        || verify != image + AC6_PHYSICS_TYPE || !GET(physics, 0x310, tag)
        || !GET(physics, 0x60, xyz) || !GET(physics, 0x6ec, adjusted_tag))
        return false;
    if (tag == adjusted_tag) {
        if (!GET(physics, 0x6f0, delta))
            return false;
        xyz[1] += delta;
    }
    if (!GET(physics, 0x310, again) || !GET(physics, 0x6ec, adjusted_again)
        || !GET(physics, 0, verify) || verify != image + AC6_PHYSICS_TYPE || !GET(actor, 0, verify)
        || verify != image + AC6_PLAYER_TYPE || !GET(table, 0x68, verify) || verify != physics
        || !GET(part, 0x10, verify) || verify != actor || !GET(actor, 0x80, verify)
        || verify != part || !GET(actor, 0x320, verify) || verify != table)
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (!isfinite(xyz[i]) || fabsf(xyz[i]) > 1000000.0f)
            return false;
    }
    if (tag != again || adjusted_tag != adjusted_again) {
        if (tag_race) {
            *tag_race = true;
            *body = physics; /* only for comparing the failed read's identity */
        }
        return false;
    }
    for (unsigned i = 0; i < 3; ++i)
        result[i] = (int32_t)(xyz[i] * 1000.0f);
    *body = physics;
    return true;
}

bool actor_position(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t *body,
                    int32_t result[3]) {
    return read_position(image, read, actor, body, result, NULL);
}

/* Compare two independent collections: 32-byte tagged roster records and
   16-byte character slots. Roster order is NOT slot order. Only the CHR
   handle family whose layout was checked in this build is understood. */
typedef struct {
    CandidateIdentity id;
    uintptr_t manager;
    uint64_t local_handle;
    uint32_t key;
    uint8_t enabled;
} RosterView;

static bool same_body(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t physics) {
    uintptr_t table, body, type;
    return GET(actor, 0, type) && type == image + AC6_PLAYER_TYPE && GET(actor, 0x320, table)
           && GET(table, 0x68, body) && body == physics && GET(body, 0, type)
           && type == image + AC6_PHYSICS_TYPE;
}

/* A keyed association and a numbered player use different constructors.
   A slot match is a structural cross-check, NOT proof of human input.
   Only read table bounds, the slot index and state bytes. Do not read
   the opaque key, profile names, or any network/account identifiers. */
static bool session_bounds(uintptr_t session, TandemRead read, uintptr_t *first, uintptr_t *end) {
    /* The native profile lookup accepts 0..15. Sixteen session records
       is our inspection cap, not a claim about the vector's capacity. */
    return GET(session, 0x68, *first) && GET(session, 0x70, *end) && *first <= *end
           && (*end - *first) % 0x110 == 0 && *end - *first <= 16 * 0x110u
           && ((!*first && !*end) || (valid(*first) && valid(*end)));
}

/* Report progress through the game's selection conditions even when no
   character was found. A ready row can be consumed between two samples. */
static enum SelectionGate selection_gate(uintptr_t image, TandemRead read) {
    uintptr_t session, first, end;
    uint32_t active, phase;
    if (!GET(image, AC6_SESSION_RVA, session) || !GET(session, 8, active))
        return GATE_UNKNOWN;
    if (!active)
        return GATE_INACTIVE;
    if (!GET(session, 0x10, phase))
        return GATE_UNKNOWN;
    if (phase != 6)
        return GATE_PREPARING;
    if (!session_bounds(session, read, &first, &end))
        return GATE_UNKNOWN;
    enum SelectionGate gate = GATE_IDLE;
    for (uintptr_t row = first; row < end; row += 0x110) {
        uint8_t pending, ready;
        int32_t slot;
        uintptr_t profiles, states;
        if (!GET(row, 0xeb, pending))
            return GATE_UNKNOWN;
        if (!pending)
            continue;
        gate = GATE_PENDING;
        if (!GET(row, 0xd0, slot))
            return GATE_UNKNOWN;
        if (slot == -1)
            continue;
        if (slot < 0 || slot >= 16 || !GET(image, AC6_PROFILES_RVA, profiles)
            || !GET(profiles, 0x18, states) || !GET(states, (unsigned)slot, ready))
            return GATE_UNKNOWN;
        if (ready == 0xf)
            return GATE_READY;
    }
    return gate;
}

static enum SecondaryStatus classify_binding(uintptr_t image, TandemRead read,
                                             CandidateIdentity *id) {
    BindingIdentity *b = &id->binding;
    uintptr_t branch, table;
    b->slot = -1;
    if (!GET(id->actor, 0x4738, b->descriptor) || !valid(b->descriptor))
        return SECONDARY_UNRESOLVED;
    if (id->entry >= 0) {
        if (!GET(id->actor, 0x4728, branch) || branch != b->descriptor)
            return SECONDARY_UNRESOLVED;
        b->kind = BIND_NUMBERED;
        return SECONDARY_CANDIDATE;
    }
    if (id->entry != -1)
        return SECONDARY_FILTERED;
    if (!GET(id->actor, 0x4730, branch) || branch != b->descriptor || !GET(branch, 0, table)
        || table != image + AC6_KEYED_TYPE)
        return SECONDARY_UNRESOLVED;
    b->kind = BIND_KEYED;

    if (!GET(image, AC6_SESSION_RVA, b->session))
        return SECONDARY_UNKNOWN;
    if (!b->session)
        return SECONDARY_CANDIDATE;
    if (!GET(b->session, 8, b->active) || !GET(b->session, 0x10, b->phase))
        return SECONDARY_UNKNOWN;
    if (!b->active || b->phase != 6)
        return SECONDARY_CANDIDATE;

    if (!session_bounds(b->session, read, &b->first, &b->end))
        return SECONDARY_UNKNOWN;
    if (b->first == b->end)
        return SECONDARY_UNRESOLVED;
    if (!GET(image, AC6_PROFILES_RVA, b->profiles) || !GET(b->profiles, 0x10, b->base)
        || !valid(b->base) || !GET(b->profiles, 0x18, b->readiness) || !valid(b->readiness))
        return SECONDARY_UNKNOWN;

    for (uintptr_t row = b->first; row < b->end; row += 0x110) {
        int32_t slot;
        if (!GET(row, 0xd0, slot))
            return SECONDARY_UNKNOWN;
        if (slot == -1)
            continue;
        if (slot < 0 || slot >= 16)
            return SECONDARY_UNKNOWN;
        if (b->base + (uintptr_t)slot * 0x16a0 != id->data)
            continue;
        if (b->record)
            return SECONDARY_AMBIGUOUS;
        b->record = row;
        b->slot = slot;
    }
    if (!b->record)
        return SECONDARY_UNRESOLVED;
    uint8_t ready, pending, local, removing;
    if (!GET(b->readiness, (unsigned)b->slot, ready) || !GET(b->record, 0xeb, pending)
        || !GET(b->record, 0xea, local) || !GET(b->record, 0xed, removing))
        return SECONDARY_UNKNOWN;
    if (ready != 0xf || pending || local || removing)
        return SECONDARY_FILTERED;
    b->kind = BIND_SLOT;
    return SECONDARY_CANDIDATE;
}

static bool same_binding(const BindingIdentity *a, const BindingIdentity *b) {
    return a->descriptor == b->descriptor && a->session == b->session && a->active == b->active
           && a->phase == b->phase && a->profiles == b->profiles && a->base == b->base
           && a->first == b->first && a->end == b->end && a->record == b->record
           && a->readiness == b->readiness && a->kind == b->kind && a->slot == b->slot;
}

/* The controller in PlayerIns is not necessarily the one that runs.
   Model the observed selection order; don't call game vtables or fetch
   the descriptor's payload. This is topology only, not proof of input. */
static bool effective_control(uintptr_t image, TandemRead read, uintptr_t actor,
                              uintptr_t *component, uintptr_t *effective) {
    uintptr_t owner, type;
    if (!GET(actor, 0x80, *component) || !GET(*component, 0, type)
        || type != image + AC6_PLAYER_COMPONENT || !GET(*component, 0x10, owner) || owner != actor
        || !GET(*component, 0x6b8, *effective))
        return false;
    if (!*effective && !GET(*component, 0x58, *effective))
        return false;
    return valid(*effective);
}

/* These are separate allocations in the verified constructor. A pointer
   into another object's backlink can otherwise look exactly like a helper. */
static bool separate(uintptr_t a, size_t n, uintptr_t b, size_t m) {
    return a < b ? b - a >= n : a - b >= m;
}

static enum ControlShape control_shape(uintptr_t image, TandemRead read, uintptr_t local,
                                       uintptr_t actor, ControlIdentity *c) {
    uintptr_t type, owner, container, motion_owner, action_owner;
    if (!GET(actor, 0x4710, c->control) || !GET(c->control, 0, type))
        return CONTROL_UNKNOWN;
    if (type != image + AC6_NETWORK_CONTROLLER)
        return CONTROL_OTHER;
    if (!GET(local, 0x4710, c->local_control) || !valid(c->local_control)
        || !effective_control(image, read, actor, &c->component, &c->effective)
        || !effective_control(image, read, local, &c->local_component, &c->local_effective))
        return CONTROL_UNKNOWN;
    if (c->control != c->effective || c->control == c->local_effective
        || c->control == c->local_control || c->local_control != c->local_effective)
        return CONTROL_OVERRIDE;
    if (!GET(c->local_control, 0x170, owner) || owner != local || !GET(c->control, 0x170, owner)
        || owner != actor || !GET(c->control, 0x1c8, container) || container != actor + 0x4720
        || !GET(c->control, 0x1a0, c->motion) || !GET(c->motion, 0x28, motion_owner)
        || !GET(c->control, 0x1b0, c->action) || !GET(c->action, 0, action_owner)
        || !separate(c->motion, 0x70, c->action, 8) || !separate(c->control, 0x3a0, c->motion, 0x70)
        || !separate(c->control, 0x3a0, c->action, 8)
        || ((motion_owner != container || action_owner != container)
            && !player_inputs(actor, c, motion_owner, action_owner)))
        return CONTROL_INCOMPLETE;
    return CONTROL_LINKED;
}

static bool same_control(const ControlIdentity *a, const ControlIdentity *b) {
    return a->shape == b->shape && a->control == b->control && a->component == b->component
           && a->local_control == b->local_control && a->local_component == b->local_component
           && a->effective == b->effective && a->local_effective == b->local_effective
           && a->motion == b->motion && a->action == b->action;
}

static enum SecondaryStatus roster_view(uintptr_t image, uintptr_t flow, TandemRead read,
                                        const TandemIdentity *self, RosterView *v) {
    uintptr_t verify, directory;
    uint32_t count;
    if (!GET(image, AC6_CHARS_RVA, v->manager) || v->manager != self->manager
        || !GET(v->manager, 0xa5a0, verify) || verify != self->actor
        || !GET(self->actor, 8, v->local_handle) || !GET(flow, 0xe88, v->id.roster)
        || !valid(v->id.roster))
        return SECONDARY_UNKNOWN;

    unsigned locals = 0, candidates = 0;
    uint64_t handles[9];
    for (unsigned i = 0; i < 9; ++i) {
        uint32_t tag;
        size_t offset = 0x20 + 0x20 * i;
        if (!GET(v->id.roster, offset, handles[i]))
            return SECONDARY_UNKNOWN;
        if ((uint32_t)handles[i] == UINT32_MAX)
            continue;
        if (!GET(v->id.roster, offset + 8, tag))
            return SECONDARY_UNKNOWN;
        for (unsigned j = 0; j < i; ++j)
            if (handles[i] == handles[j])
                return SECONDARY_AMBIGUOUS;
        if (tag == 0) {
            if (handles[i] != v->local_handle)
                return SECONDARY_UNRESOLVED;
            ++locals;
        } else if (tag == 1) {
            v->id.handle = handles[i];
            ++candidates;
        } else if (tag != 2)
            return SECONDARY_UNKNOWN;
    }
    if (locals != 1)
        return SECONDARY_UNRESOLVED;
    if (candidates > 1)
        return SECONDARY_AMBIGUOUS;

    uintptr_t bucket = v->manager + 0x6538;
    if (!GET(bucket, 0, verify) || verify != image + AC6_PLAYER_BUCKET_TYPE
        || !GET(bucket, 0x10, count) || count != 9 || !GET(bucket, 8, v->key) || v->key > 255
        || !GET(bucket, 0x18, v->id.rows) || !valid(v->id.rows)
        || !GET(v->manager, 0xa588, directory) || !GET(directory, v->key * 8u, verify)
        || verify != bucket)
        return SECONDARY_UNKNOWN;

    uint64_t prefix = UINT64_C(0xffffffff10000000) | ((uint64_t)v->key << 20);
    if (v->local_handle != prefix || !GET(v->id.rows, 0, verify) || verify != self->actor
        || !GET(self->actor, 0x10, verify) || verify != v->id.rows)
        return SECONDARY_UNRESOLVED;
    if (!candidates)
        return SECONDARY_NONE;

    uint32_t slot = (uint32_t)(v->id.handle & 0xfffff);
    if (!slot || slot >= 9 || v->id.handle != (prefix | slot)
        || !GET(v->id.rows, slot * 0x10u, v->id.actor) || v->id.actor == self->actor
        || !GET(v->id.actor, 0, verify) || verify != image + AC6_PLAYER_TYPE
        || !GET(v->id.actor, 0x10, verify) || verify != v->id.rows + slot * 0x10u
        || !GET(v->id.actor, 8, verify) || verify != v->id.handle)
        return SECONDARY_UNRESOLVED;
    /* Refuse a second slot pointing at either pilot or copying its ID. */
    for (unsigned i = 1; i < 9; i++) {
        if (i == slot)
            continue;
        uintptr_t other;
        if (!GET(v->id.rows, i * 0x10u, other))
            return SECONDARY_UNKNOWN;
        if (!other)
            continue;
        if (!GET(other, 8, verify))
            return SECONDARY_UNKNOWN;
        if (verify == v->local_handle || verify == v->id.handle)
            return SECONDARY_AMBIGUOUS;
    }
    /* Additional filter from the manager's own nonlocal iteration; this
       doesn't establish the meaning of the data ID or network ownership. */
    if (!GET(v->id.actor, 0x3b2, v->enabled) || !GET(v->id.actor, 0x4700, v->id.data)
        || !GET(v->id.data, 8, v->id.data_id) || !GET(v->id.actor, 0x4740, v->id.entry))
        return SECONDARY_UNKNOWN;
    /* Keep the nonlocal ownership checks and distinguish keyed and numbered construction before
     * testing the final index. */
    if (!v->enabled || v->id.data_id - 10000000u <= 39u)
        return SECONDARY_FILTERED;
    enum SecondaryStatus status = classify_binding(image, read, &v->id);
    if (status == SECONDARY_CANDIDATE && v->id.binding.kind == BIND_SLOT)
        v->id.controller.shape =
            control_shape(image, read, self->actor, v->id.actor, &v->id.controller);
    if (status == SECONDARY_CANDIDATE && v->id.binding.kind == BIND_NUMBERED
        && GET(v->id.binding.descriptor, 0, verify) && verify == image + AC6_NUMBERED_TYPE) {
        ControlIdentity *ctrl = &v->id.controller;
        ctrl->shape = control_shape(image, read, self->actor, v->id.actor, ctrl);
        if (ctrl->shape == CONTROL_LINKED)
            ctrl->shape = CONTROL_NUMBERED;
    }
    return status;
}

static enum SecondaryStatus candidate_position(uintptr_t image, uintptr_t flow, TandemRead read,
                                               const TandemIdentity *self, CandidateIdentity *id,
                                               int32_t result[3], BodyIdentity *body,
                                               WorldSample *world) {
    RosterView before = {0}, after = {0};
    enum SecondaryStatus status = roster_view(image, flow, read, self, &before);
    /* Bracket the independent census with association checks. Even a
       roster miss must not prevent us from seeing a lingering body. */
    *world = world_sample(image, read, flow, self, body);
    if (status != SECONDARY_CANDIDATE && status != SECONDARY_NONE)
        return status;
    uintptr_t physics = 0;
    if (status == SECONDARY_CANDIDATE
        && (!actor_position(image, read, before.id.actor, &physics, result)
            || physics == self->physics))
        return SECONDARY_UNRESOLVED;
    if (roster_view(image, flow, read, self, &after) != status || before.manager != after.manager
        || before.local_handle != after.local_handle || before.id.roster != after.id.roster
        || before.id.rows != after.id.rows || before.id.handle != after.id.handle
        || before.id.actor != after.id.actor || before.id.data != after.id.data
        || before.id.data_id != after.id.data_id
        || !same_control(&before.id.controller, &after.id.controller)
        || before.id.entry != after.id.entry || !same_binding(&before.id.binding, &after.id.binding)
        || before.enabled != after.enabled || before.key != after.key)
        return SECONDARY_UNKNOWN;
    *id = before.id;
    id->physics = physics;
    return status;
}

/* Same cell the native motion writer uses, which can differ from the
   mission descriptor during a rebase or an in-mission map transfer. */
bool campaign_cell(uintptr_t image, TandemRead read, const TandemIdentity *identity, uint32_t *id,
                   float *center) {
    uintptr_t world, maps;
    uint32_t key, again;
    if (!GET(image, AC6_WORLD_RVA, world) || world != identity->world || !GET(world, 0x18, maps)
        || maps != identity->maps || !GET(world, 0x28, key))
        return false;
    uintptr_t row = map_record(image, maps, key, read);
    uint8_t ready;
    float a[3], b[3];
    if (!row || !GET(row, 0xa1, ready) || !ready || !GET(row, 0x60, a) || !GET(world, 0x28, again)
        || again != key || map_record(image, maps, key, read) != row || !GET(row, 0x60, b)
        || memcmp(a, b, sizeof(a)))
        return false;
    for (int i = 0; i < 3; i++)
        if (!isfinite(a[i]) || fabsf(a[i]) > 1000000)
            return false;
    memcpy(center, a, sizeof(a));
    *id = key;
    return true;
}

static void observe_mission(uintptr_t image, uintptr_t flow, TandemRead read,
                            TandemIdentity *identity, CandidateIdentity *candidate,
                            BodyIdentity *body, TandemState *out, TandemContinuity *history) {
    uintptr_t world, maps, verify;
    uint32_t key, other, check;
    if (!GET(image, AC6_WORLD_RVA, world) || !GET(world, 0x18, maps) || !GET(world, 0x2c, key)
        || !GET(world, 0x28, other))
        return;
    uintptr_t live = map_record(image, maps, key, read);
    int32_t id;
    if (!GET(live, 0x48, id) || id < 1 || id >= 100000)
        return;
    int8_t replay = UNKNOWN;
    uintptr_t context = 0;
    uint32_t mode_map = UINT32_MAX;
    if (out->free_hint == 0)
        replay = 0;
    if (out->free_hint == 1) {
        context = map_record(image, maps, other, read);
        if (GET(context, 8, mode_map) && mode_map != UINT32_MAX)
            replay = (mode_map != 0xa0000 && mode_map != 0x140000 && mode_map != 0x1e0000);
    }
    uintptr_t manager;
    bool raced = false;
    bool positioned =
        replay != UNKNOWN && GET(image, AC6_CHARS_RVA, manager)
        && GET(manager, 0xa5a0, identity->actor)
        && read_position(image, read, identity->actor, &identity->physics, out->xyz1000, &raced);
    if (positioned) {
        identity->manager = manager;
        identity->world = world;
        identity->maps = maps;
        identity->mission = id;
        identity->replay = replay;
        out->secondary = candidate_position(image, flow, read, identity, candidate,
                                            out->candidate_xyz, body, &out->world);
        out->step = step_sample(image, read, flow, identity, body, &out->world, out->gate);
        if (out->secondary == SECONDARY_CANDIDATE
            && !same_body(image, read, candidate->actor, candidate->physics))
            out->secondary = SECONDARY_UNKNOWN;
        /* A second set of reads that disagrees with the candidate must
           never lend the candidate the other body's evidence. */
        if (out->secondary == SECONDARY_CANDIDATE
            && (out->world.roster == ROWS_EMPTY || out->world.roster == ROWS_SOLO
                || out->world.slots == SLOTS_SOLO || out->world.slots == SLOTS_RETIRING
                || (out->world.slots == SLOTS_PAIR
                    && (body->actor != candidate->actor || body->rows != candidate->rows
                        || body->physics != candidate->physics
                        || body->handle != candidate->handle))))
            out->secondary = SECONDARY_UNKNOWN;
        positioned = same_body(image, read, identity->actor, identity->physics)
                     && GET(manager, 0xa5a0, verify) && verify == identity->actor
                     && GET(image, AC6_CHARS_RVA, verify) && verify == manager;
    }
    /* Guard against a world switch halfway through a read. */
    int32_t second_id;
    if (!GET(image, AC6_WORLD_RVA, verify) || verify != world || !GET(world, 0x18, verify)
        || verify != maps || !GET(world, 0x2c, check) || check != key || !GET(world, 0x28, check)
        || check != other || map_record(image, maps, key, read) != live
        || !GET(live, 0x48, second_id) || second_id != id)
        return;
    if (replay != UNKNOWN && out->free_hint == 1
        && (map_record(image, maps, other, read) != context || !GET(context, 8, check)
            || check != mode_map))
        replay = UNKNOWN;
    identity->record = live;
    out->mission = id;
    out->replay = replay;
    out->positioned = positioned;
    /* Distinguish a torn height sample from a missing actor or a load.
       This is not a valid position, and does not undo an interruption. */
    const TandemIdentity *old = &history->last;
    history->primary_tag_race =
        raced && world == old->world && maps == old->maps && live == old->record
        && manager == old->manager && identity->actor == old->actor
        && identity->physics == old->physics && id == old->mission && replay == old->replay
        && GET(manager, 0xa5a0, verify) && verify == old->actor && GET(image, AC6_CHARS_RVA, verify)
        && verify == manager;
}

/* Count intervals of coherent telemetry. A gap is not proof of a retry:
   it only means positions must not be interpolated across that boundary.
   A worker suspended past the link's 3 s freshness limit also loses continuity. */
static void mark_epoch(TandemContinuity *history, TandemIdentity current, uint64_t now_ms,
                       TandemState *out) {
    if (!history->epoch)
        history->epoch = 1;
    if (!out->positioned || out->mission == UNKNOWN || out->replay == UNKNOWN) {
        out->positioned = false;
        history->interrupted = true;
    } else {
        current.mission = out->mission;
        current.replay = out->replay;
        const TandemIdentity *prev = &history->last;
        if (prev->world
            && (history->interrupted || now_ms - history->last_ms > 3000
                || prev->world != current.world || prev->maps != current.maps
                || prev->record != current.record || prev->manager != current.manager
                || prev->actor != current.actor || prev->physics != current.physics
                || prev->mission != current.mission || prev->replay != current.replay)) {
            if (history->epoch != UINT64_MAX)
                ++history->epoch;
        }
        history->last = current;
        history->last_ms = now_ms;
        history->interrupted = false;
    }
    out->epoch = history->epoch;
}

void observe(uintptr_t image, TandemRead read, uint64_t now_ms, TandemContinuity *continuity,
             TandemState *out) {
    TandemIdentity identity = {0};
    memset(out, 0xff, sizeof(*out));
    out->positioned = false;
    out->secondary = SECONDARY_UNKNOWN;
    out->track = 0;
    out->binding = BIND_NONE;
    out->controller = CONTROL_UNKNOWN;
    out->gate = selection_gate(image, read);
    CandidateIdentity candidate = {0};
    BodyIdentity resident = {0};
    out->world = (WorldSample){0};
    out->step = (StepSample){0};
    uintptr_t flags, flow = 0, again;
    if (GET(image, AC6_FLAGS_RVA, flags) && valid(flags)) {
        observe_flags(flags, read, out->flags);
        if (!GET(image, AC6_FLAGS_RVA, again) || flags != again)
            memset(out->flags, 0xff, sizeof(out->flags));
    }
    uint8_t prefilter;
    int32_t selected;
    if (GET(image, AC6_FLOW_RVA, flow) && GET(flow, AC6_SELECTION, selected)
        && GET(flow, AC6_FREE_PREFILTER, prefilter) && GET(image, AC6_FLOW_RVA, again)
        && flow == again) {
        if (prefilter <= 1)
            out->free_hint = (int8_t)prefilter;
        if (selected > 0 && selected < 100000)
            out->selection = selected;
    }
    continuity->primary_tag_race = false;
    observe_mission(image, flow, read, &identity, &candidate, &resident, out, continuity);
    uint8_t verify_mode;
    int32_t verify_selection;
    if ((out->free_hint != UNKNOWN || out->selection != UNKNOWN)
        && (!GET(image, AC6_FLOW_RVA, again) || again != flow
            || !GET(flow, AC6_FREE_PREFILTER, verify_mode) || verify_mode != prefilter
            || !GET(flow, AC6_SELECTION, verify_selection) || verify_selection != selected)) {
        out->selection = out->free_hint = out->replay = UNKNOWN;
    }
    uint64_t previous_epoch = continuity->epoch;
    if (out->gate != selection_gate(image, read)) {
        out->gate = GATE_UNKNOWN;
        out->step.capacity = CAPACITY_UNKNOWN;
        out->secondary = SECONDARY_UNKNOWN;
    }
    mark_epoch(continuity, identity, now_ms, out);
    if (!out->positioned) {
        out->secondary = SECONDARY_UNKNOWN;
        out->world = (WorldSample){0};
        out->step = (StepSample){0};
    }
    if (out->world.slots == SLOTS_PAIR) {
        /* Body continuity is deliberately independent of the roster and
           session. Neither a roster reset nor a lost task block frees a body. */
        const BodyIdentity *last = &continuity->resident;
        if (previous_epoch != out->epoch || last->actor != resident.actor
            || last->physics != resident.physics || last->rows != resident.rows
            || last->handle != resident.handle)
            ++continuity->bodies;
        out->world.body = continuity->bodies;
        continuity->resident = resident;
    } else
        continuity->resident = (BodyIdentity){0};
    if (out->secondary == SECONDARY_CANDIDATE) {
        const CandidateIdentity *last = &continuity->candidate;
        if (previous_epoch != out->epoch || last->actor != candidate.actor
            || last->physics != candidate.physics || last->data != candidate.data
            || last->data_id != candidate.data_id || last->entry != candidate.entry
            || last->roster != candidate.roster || last->rows != candidate.rows
            || !same_control(&last->controller, &candidate.controller)
            || last->handle != candidate.handle
            || !same_binding(&last->binding, &candidate.binding))
            ++continuity->track;
        out->binding = candidate.binding.kind;
        out->controller = candidate.controller.shape;
        continuity->candidate = candidate;
        out->track = continuity->track;
    } else {
        continuity->candidate = (CandidateIdentity){0};
        memset(out->candidate_xyz, 0, sizeof(out->candidate_xyz));
    }
}
