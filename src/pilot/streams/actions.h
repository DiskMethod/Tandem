#ifndef TANDEM_NATIVE_PLAYER_ACTIONS_H
#define TANDEM_NATIVE_PLAYER_ACTIONS_H

/* Local observations only. The caller verifies the current game and actor lifetime. */
#include "game/reader.h"
#include <math.h>
#include <string.h>

typedef struct {
    int32_t row, pending, clip;
    uint32_t rows, state, pulse, valid;
    /* On arm/part only: entry-helper increments. Compare in one
       uninterrupted actor lifetime; this is NOT an attack count. */
    uint32_t entries;
} NativeActionRow;

typedef struct {
    NativeActionRow arm;  /* Character's part graph: left, right or shoulder. */
    NativeActionRow root; /* Attachment's own root. May have no graph. */
    NativeActionRow part; /* Attachment's own part zero, NOT character part zero. */
    uint32_t mapped, ambiguous;
    /* Positive observations: owner-checked +1e8, non-null +190 chain.
       Not evidence that a clip actually played. */
    uint32_t context, player;
} NativeMount;

typedef struct {
    NativeActionRow body;
    NativeMount blade, rifle, rack;
    float parameter, delay;
    uint32_t gate, variables;
    /* Bits 0..4 = body, character part, parts root, parts slot, extra.
       Vectors: 0 immediate, 1 periodic, 2 last received; not counters.
       Check sync_known before interpreting a zero bit in sync_mask. */
    uint32_t sync_mask[3], sync_known[3];
} NativeActions;

/* The private, short-lived comparison is the only object with addresses. */
typedef struct {
    uintptr_t view, header, data;
} TandemActionView;

typedef struct {
    uintptr_t groups, item, module, context, model, binding, player;
    TandemActionView root, part, arm;
} TandemMountIdentity;

typedef struct {
    uintptr_t modules, act, sync, equipment, model;
    uint64_t handle;
    TandemActionView body;
    TandemMountIdentity mounts[3];
    NativeActions sample;
} TandemActionSnapshot;

static inline bool tandem_action_owner(uintptr_t image, TandemRead read, uintptr_t p,
                                       uintptr_t actor, unsigned table) {
    uintptr_t pair[2];
    return GET(p, 0, pair) && pair[0] == image + table && pair[1] == actor;
}

/* Indexed by verified attachment identity, NOT equipment or bullet IDs.
   A match identifies this one runtime row/clip pair, not the unique item. */
static inline int32_t tandem_action_clip(TandemRead read, const TandemActionView *id,
                                         unsigned attachment, unsigned rows, unsigned row,
                                         uint16_t state, unsigned pos) {
    static const struct {
        uint32_t rows, start, count, anchored;
        uint16_t states[12], slots[12];
        int32_t clips[12];
    } shapes[] = {{9,
                   0xb74,
                   8,
                   8,
                   {0, 1, 2, 3, 4, 5, 6, 7},
                   {0, 1, 2, 3, 4, 5, 6, 7},
                   {0, 40100, 40101, 40102, 40000, 40110, 40111, 40112}},
                  {8,
                   0xb20,
                   22,
                   5,
                   {0, 1, 4, 5, 6},
                   {0, 1, 5, 6, 7},
                   {800000, 800210, 800410, 800411, 800412}},
                  {15,
                   0x15b0,
                   11,
                   12,
                   {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12},
                   {0, 1, 2, 3, 5, 4, 4, 6, 7, 8, 9, 10},
                   {800000, 800110, 800010, 800310, 800120, 800020, 800020, 800210, 800320, 800410,
                    800411, 800412}}};

    if (!attachment || attachment > 3)
        return -1;
    unsigned which = attachment - 1;
    uint16_t index;
    uint32_t table[2];
    int32_t actual;
    if (shapes[which].rows != rows || row >= shapes[which].anchored
        || shapes[which].states[row] != state || !GET(id->header, 8, table)
        || table[0] != shapes[which].start || table[1] != shapes[which].count
        || !GET(id->data, pos + 0x10, index) || index != shapes[which].slots[row]
        || !GET(id->data, table[0] + index * 0x60u, actual) || actual != shapes[which].clips[row])
        return -1;
    return actual;
}

/* Read row ordinals independently from authored state IDs. A matching
   part/clip reference is NOT a measurement of a visible particle effect. */
static inline bool tandem_action_row(TandemRead read, uintptr_t object, bool body,
                                     unsigned pulse_at, unsigned attachment, TandemActionView *id,
                                     NativeActionRow *row) {
    int32_t state[2];
    uint32_t bounds[2], entries = 0;

    struct {
        uintptr_t header;
        uint32_t version, unused;
        uintptr_t data;
    } graph;

    _Static_assert(sizeof(graph) == 24, "64-bit view");
    uint8_t pulse = 0;
    /* Three layouts: character body, attachment root, any part. */
    unsigned at = body ? (pulse_at ? 0x68u : 0x38u) : 0x18u;
    if (!GET(object, body ? 0x10u : 0u, state) || !GET(object, at, id->view)
        || !GET(id->view, body ? 8u : 0u, graph) || graph.version != 0x3000c
        || !GET(graph.header, 0, bounds) || bounds[0] != (body ? 0x100u : 0x60u) || !bounds[1]
        || bounds[1] > 1000 || state[0] < 0 || state[0] >= (int32_t)bounds[1] || state[1] < -1
        || state[1] >= (int32_t)bounds[1]
        || (pulse_at && (!GET(object, pulse_at, pulse) || pulse > 1))
        || (!body && !GET(object, pulse_at ? 0x170u : 0x150u, entries)))
        return false;
    id->header = graph.header;
    id->data = graph.data;
    unsigned pos = bounds[0] + 0xa0u * (unsigned)state[0];
    uint16_t authored;
    if (!GET(id->data, pos, authored))
        return false;
    int32_t clip =
        tandem_action_clip(read, id, attachment, bounds[1], (unsigned)state[0], authored, pos);
    *row = (NativeActionRow){state[0], state[1], clip, bounds[1], authored, pulse, 1, entries};
    return true;
}

static inline void tandem_action_bank(TandemRead read, uintptr_t sync, unsigned index,
                                      NativeActions *out) {
    static const unsigned bases[3] = {0x18, 0xb8, 0x198};
    static const unsigned widths[5] = {8, 4, 4, 4, 6};
    uintptr_t v[5][4];
    if (!GET(sync, bases[index], v))
        return;
    for (unsigned i = 0; i < 5; i++) {
        uintptr_t lo = v[i][1], end = v[i][2], cap = v[i][3];
        if (lo || end || cap) {
            if (!valid(lo) || !valid(end) || !valid(cap) || end < lo || cap < end
                || (end - lo) % widths[i] || (cap - lo) % widths[i] || (end - lo) / widths[i] > 63)
                continue;
        }
        out->sync_known[index] |= 1u << i;
        if (end != lo)
            out->sync_mask[index] |= 1u << i;
    }
}

static inline void tandem_action_mounts(uintptr_t image, TandemRead read, uintptr_t actor,
                                        TandemActionSnapshot *snap) {
    NativeActions *out = &snap->sample;
    NativeMount *arms[] = {&out->blade, &out->rifle, &out->rack};
    uintptr_t vt, model, groups[33];
    if (!GET(actor, 0x47f8, snap->equipment) || !GET(actor, 0x58, snap->model)
        || !valid(snap->model) || !GET(snap->equipment, 0, vt) || vt != image + 0x39f8b10
        || !GET(snap->equipment, 8, model) || model != snap->model
        || !GET(snap->equipment, 0xa8, groups))
        return;

    /* Follow the bounded, fixed equipment array only, not the second
       dynamically sized list visited by the game. Entries are selected by
       their OWN index, not by assumptions about array position. */
    for (unsigned g = 0; g < 33; g++) {
        if (!groups[g])
            continue;
        uintptr_t items[16];
        uint32_t count;
        if (!GET(groups[g], 0x88, count) || count > 16
            || (count && !field(read, groups[g], 8, items, count * sizeof(*items))))
            return;
        for (unsigned j = 0; j < count; j++) {
            uintptr_t item = items[j], part;
            uint32_t code, verified;
            if (!item)
                continue;
            if (!GET(item, 0x170, code))
                return;
            unsigned k = code == 6 ? 0u : code == 10 ? 1u : code == 11 ? 2u : 3u;
            if (k == 3)
                continue;
            NativeMount *arm = arms[k];
            TandemMountIdentity *id = &snap->mounts[k];
            if (!GET(item, 0x1e0, part) || !part)
                continue;
            if (!tandem_action_owner(image, read, part, actor, 0x3802300)
                || !GET(part, 0x30, verified) || verified != code
                || (id->module && id->module != part)) {
                arm->ambiguous = 1;
                continue;
            }
            id->groups = groups[g];
            id->item = item;
            id->module = part;
        }
    }
    for (unsigned k = 0; k < 3; k++) {
        NativeMount *m = arms[k];
        TandemMountIdentity *id = &snap->mounts[k];
        uintptr_t p = id->module;
        if (!p || m->ambiguous)
            continue;
        m->mapped = 1;
        if (GET(id->item, 0x1e8, id->context) && id->context != p
            && tandem_action_owner(image, read, id->context, actor, 0x37fc628))
            m->context = 1;
        if (GET(id->item, 0x190, id->model) && GET(id->model, 0, id->binding)
            && GET(id->binding, 0, id->player) && valid(id->player))
            m->player = 1;
        tandem_action_row(read, p + 0x40, true, 0, 0, &id->root, &m->root);
        uint32_t selector;
        uint8_t index;
        if (GET(p, 0x1330 + 0x15c, selector) && selector == ((unsigned[]){6, 10, 11})[k]
            && GET(p, 0x1330 + 0x68, index) && index == 0)
            tandem_action_row(read, p + 0x1330, false, 0, k + 1, &id->part, &m->part);
    }
}

static inline bool tandem_action_read(uintptr_t image, TandemRead read, uintptr_t actor,
                                      TandemActionSnapshot *s) {
    NativeActions *out = &s->sample;
    uintptr_t vt;
    uint8_t gate[2];
    if (!GET(actor, 0, vt) || vt != image + AC6_PLAYER_TYPE || !GET(actor, 8, s->handle)
        || !GET(actor, 0x320, s->modules) || !GET(s->modules, 0x28, s->act)
        || !GET(s->modules, 0x30, s->sync)
        || !tandem_action_owner(image, read, s->act, actor, 0x37ff2d8)
        || !tandem_action_owner(image, read, s->sync, actor, 0x37ff820)
        || !GET(s->sync, 0x238, gate) || gate[0] > 1 || gate[1] > 1
        || !GET(s->sync, 0x10, out->delay) || !isfinite(out->delay)
        || !GET(s->act, 0x1c4, out->parameter) || !isfinite(out->parameter)
        || !tandem_action_row(read, s->act + 0x20, true, 0x38, 0, &s->body, &out->body))
        return false;
    out->gate = gate[0];
    out->variables = gate[1];
    NativeMount *arms[] = {&out->blade, &out->rifle, &out->rack};
    for (unsigned i = 0; i < 3; i++) {
        unsigned slot = i == 2 ? 3 : i;
        uintptr_t part = s->act + 0x2700u + 0x1340u * slot;
        uint8_t index;
        tandem_action_bank(read, s->sync, i, out);
        if (GET(part, 0x88, index) && index == slot)
            tandem_action_row(read, part, false, 0x18b, 0, &s->mounts[i].arm, &arms[i]->arm);
    }
    tandem_action_mounts(image, read, actor, s);
    return true;
}

/* False means unavailable/torn, not idle. Optional attachment data may
   be absent even when an ordinary body observation is available. */
static inline bool native_actions(uintptr_t image, TandemRead read, uintptr_t actor,
                                  NativeActions *out) {
    if (!out)
        return false;
    *out = (NativeActions){0};
    TandemActionSnapshot a, b;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    if (!read || !valid(image) || !valid(actor) || !tandem_action_read(image, read, actor, &a)
        || !tandem_action_read(image, read, actor, &b) || memcmp(&a, &b, sizeof(a)))
        return false;
    *out = b.sample;
    return true;
}
#endif
