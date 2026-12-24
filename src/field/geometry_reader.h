#ifndef TANDEM_FIELD_GEOMETRY_READER_H
#define TANDEM_FIELD_GEOMETRY_READER_H
#include "field/geometry_bridge.h"
#include "content/profile.h"

/* No remote IDs. An ordinal belongs to one mission-local projection of
   the pinned tables. Trailing rows with event=0 are observation ONLY. */
typedef struct {
    uint16_t event;
    uint8_t slot, pc, length, verb, mode, source;
    uint32_t operand, subject, cell, model;
} GeometryRule;

typedef struct {
    uint16_t mission, map, first;
    uint8_t count, actions;
} GeometryArea;

#include "content/tables/field/geometry.inc"

enum {
    G_PARTS = 31,
    G_CELLS = 0x4e142c8,
    G_ACTIVE = 0x38bf7d8,
    G_SWITCH = 0x4cb6d74,
    G_LEASE = 330,
    G_LOOKBACK = 700,
    G_PENDING = 6500
};

_Static_assert(sizeof geometry_areas / sizeof *geometry_areas < 255, "geometry ticket");
_Static_assert(sizeof geometry_rules / sizeof *geometry_rules == TD_COUNT_GEOMETRY_RULES,
               "geometry coverage");

typedef struct {
    _Atomic(uint64_t) first, stamp, order, refused;
} GeometryTrace;

static struct {
    _Atomic(uint64_t) live, expires;
    _Atomic(unsigned) writers;
    GeometryTrace row[G_PARTS];
} parts;

static const GeometryArea *geometry_area(int32_t id) {
    for (unsigned i = 0; i < sizeof geometry_areas / sizeof *geometry_areas; i++)
        if (geometry_areas[i].mission == id)
            return geometry_areas + i;
    return NULL;
}

static uint32_t geometry_bit(unsigned i) {
    return UINT32_C(1) << i;
}

/* Require a straight-line event, a valid dispatch mask and known operands. At most one exact
 * four-byte constructor substitution is allowed. */
static bool geometry_arguments(const GeometryVisit *v, const GeometryRule *r, bool before) {
    const GeometryCursor *c = &v->cursor;
    TandemRead read = v->read;
    uintptr_t data;
    uint64_t rec[3], base, operands;
    uint32_t length, a[2], current[2];

    struct {
        uint32_t bank, index;
        uint64_t size, offset;
    } op;

    if (c->step != 1 || c->asset != c->script || !valid(c->asset) || !valid(c->instruction)
        || !GET(c->record, 0, rec) || rec[0] != r->event || rec[1] != r->length
        || !GET(c->asset, 8, data) || !GET(data, 12, length) || length < 144 || length > 0x1000000
        || !GET(data, 0x28, base) || base < 144 || base >= length || rec[2] >= length
        || base + rec[2] + rec[1] * 32 > length
        || data + base + rec[2] + c->pc * 32 != c->instruction
        || !GET(c->instruction, (r->pc - c->pc) * 32u, op) || op.bank != 2005 || op.index != r->verb
        || op.size != 8 || !GET(data, 0x78, operands) || operands < 144 || operands >= length
        || op.offset >= length || operands + op.offset + 8 > length
        || !GET(data, operands + op.offset, a))
        return false;
    if (r->source != 255
        && (c->bytes > 4096 || c->bytes < r->source + 4u || !GET(c->parameters, r->source, a[0])))
        return false;
    if (before && c->pc == r->pc) {
        /* With no temporary, dispatch uses the constant operand. A parameter buffer alone does not
         * identify the target. */
        if (c->args) {
            if (!GET(c->args, 0, current) || memcmp(current, a, sizeof a))
                return false;
        } else if (r->source != 255)
            return false;
    }
    return a[0] == r->operand && a[1] == r->mode;
}

bool field_geometry_enter(GeometryVisit *v, TandemRead read, uintptr_t image, unsigned map,
                          uintptr_t event) {
    uint64_t ticket = atomic_load(&parts.live);
    if (!ticket || !read || (ticket & 255) >= sizeof geometry_areas / sizeof *geometry_areas)
        return false;
    const GeometryArea *area = geometry_areas + (ticket & 255);
    uint32_t base = (210000u + map) * 10000u, raw;
    uint16_t slot;
    if (map != area->map || !area->actions || !GET(event, 0x28, raw) || raw <= base
        || raw - base >= 10000 || !GET(event, 0x2c, slot) || slot > 255)
        return false;
    const GeometryRule *rules = geometry_rules + area->first;
    unsigned i = 0;
    while (i < area->actions && (rules[i].event != raw - base || rules[i].slot != slot))
        i++;
    if (i == area->actions || !GET(event, 0xc0, v->cursor) || v->cursor.pc >= rules[i].length
        || !stock_same(read, event, 0, image + 0x387cfd0) || !GET(event, 0x88, v->cell)
        || v->cell != (0x01000000u | (map / 100) << 16 | (map % 100) << 8)
        || !GET(event, 0x184, v->mask) || campaign_millis() >= atomic_load(&parts.expires)
        || ticket != atomic_load(&parts.live))
        return false;
    while (i < area->actions && rules[i].event == raw - base && rules[i].slot == slot
           && rules[i].pc < v->cursor.pc)
        ++i;
    if (i == area->actions || rules[i].event != raw - base || rules[i].slot != slot)
        return false;
    atomic_fetch_add(&parts.writers, 1);
    v->ticket = ticket;
    v->read = read;
    v->image = image;
    v->event = raw;
    v->slot = slot;
    v->first = area->first;
    v->proof = 0;
    v->start = i;
    while (i < area->actions && rules[i].event == raw - base && rules[i].slot == slot) {
        if (geometry_arguments(v, rules + i, true))
            v->proof |= geometry_bit(i);
        ++i;
    }
    v->end = i;
    return true;
}

void field_geometry_leave(const GeometryVisit *v, uintptr_t event, bool exclusive) {
    TandemRead read = v->read;
    const GeometryRule *rules = geometry_rules + v->first;
    const GeometryCursor *c = &v->cursor;
    GeometryCursor end;
    uint64_t now = campaign_millis();
    uint32_t raw, cell, pc;
    uint16_t slot;
    uint8_t mask[32], executed;
    bool cursor = GET(event, 0xc0, end);
    bool straight =
        cursor && exclusive && now < atomic_load(&parts.expires) && atomic_load(&parts.writers) == 1
        && end.pc > c->pc && end.pc <= rules[v->start].length && end.record == c->record
        && end.script == c->script && end.parameters == c->parameters && end.bytes == c->bytes
        && stock_same(read, event, 0, v->image + 0x387cfd0) && GET(event, 0x28, raw)
        && raw == v->event && GET(event, 0x2c, slot) && slot == v->slot && GET(event, 0x60, pc)
        && pc == end.pc && GET(event, 0x68, executed) && executed == 1 && GET(event, 0x88, cell)
        && cell == v->cell && GET(event, 0x184, mask) && !memcmp(v->mask, mask, sizeof mask);
    /* An idle visit still waiting on its original condition is NOT a
       dispatch. A rewind, second invocation or torn read vetoes a retry. */
    if (!cursor || end.pc != c->pc)
        for (unsigned i = v->start; i < v->end; i++) {
            const GeometryRule *r = rules + i;
            if ((straight && r->pc >= end.pc) || atomic_load(&parts.live) != v->ticket)
                break;
            GeometryTrace *t = parts.row + i;
            unsigned why = atomic_exchange(&t->first, v->ticket) == v->ticket                  ? 1
                           : !straight                                                         ? 2
                           : !(v->mask[r->pc / 8] & (1u << (r->pc % 8)))                       ? 3
                           : !(v->proof & geometry_bit(i)) || !geometry_arguments(v, r, false) ? 4
                                                                                               : 0;
            if (why)
                atomic_store(&t->refused, (v->ticket << 8) | why);
            else {
                atomic_store(&t->stamp, now);
                atomic_store(&t->order, v->ticket);
            }
        }
    atomic_fetch_sub(&parts.writers, 1);
}

/* Accept only a unique named static placement in its own cell. AC6 resolves it independently before
 * a retry. */
typedef struct {
    uintptr_t manager, area, source, table, slot, asset, desc;
    uint64_t handle;
    uint32_t generation;
} GeometryOwner;

typedef struct {
    GeometryOwner owner;
    uint32_t dirty;
    uint8_t state, view, retiring, stage, can_break, flags, blocked, queue, busy;
} GeometrySample;

enum GeometryStatus {
    G_UNKNOWN = 1,
    G_CELL,
    G_NAME,
    G_SLOT,
    G_ROLE,
    G_CONTENT,
    G_TORN,
    G_LOADING,
    G_DISABLED,
    G_LOCKED,
    G_BUSY,
    G_QUEUED,
    G_READY,
    G_BROKEN
};

/* Both trees are ordered red/black maps with an explicit end sentinel.
   A named event key compares (entity, 0, signed -1). */
static uintptr_t geometry_node(TandemRead read, uintptr_t head, uint32_t target, bool named) {
    uintptr_t p;
    if (!GET(head, 8, p))
        return 0;
    for (unsigned depth = 0; depth < 48 && p != head; depth++) {
        uint8_t end;
        uint32_t id, local;
        int16_t slot;
        if (!GET(p, 0x19, end) || end || !GET(p, 0x20, id))
            return 0;
        bool right = id < target;
        if (id == target) {
            if (!named)
                return p;
            if (!GET(p, 0x24, local) || !GET(p, 0x28, slot))
                return 0;
            if (!local && slot == -1)
                return p;
            right = !local && slot < -1;
        }
        if (!GET(p, right ? 16 : 0, p))
            return 0;
    }
    return 0;
}

static enum GeometryStatus geometry_find(const Campaign *campaign, uint32_t cell, uint32_t subject,
                                         uint32_t expected, GeometryOwner *out) {
    TandemRead read = campaign->read;
    GeometryOwner a = {0};
    uintptr_t cells, deck, node, list, tail;
    uint8_t ready, kind;
    uint32_t model, key;
    if (!GET(campaign->image, G_CELLS, a.manager) || !GET(a.manager, 0x20, cells))
        return G_UNKNOWN;
    deck = geometry_node(read, cells, cell, false);
    /* Bind the source as well as the slot handle: a masked handle may omit generation bits. */
    if (!deck || !GET(deck, 0x28, a.area) || !GET(a.area, 0, key) || key != cell
        || !GET(a.area, 8, a.source) || !GET(a.source, 0x38, a.generation)
        || !GET(a.area, 0x1a0, ready) || !ready || !GET(a.area, 0x158, a.table))
        return G_CELL;
    node = geometry_node(read, a.table, subject, true);
    if (!node || !GET(node, 0x30, a.handle) || a.handle >> 32 != cell)
        return G_NAME;
    uint32_t type = (uint32_t)a.handle >> 28, index = (uint32_t)a.handle & 0xfffffu;
    if ((type != 6 && type != 8) || index >= 20000 || !GET(a.area, 0x1e8, list)
        || !GET(a.area, 0x1f0, tail) || !valid(list) || tail <= list || (tail - list) % 8
        || (tail - list) / 8 > 20000 || index >= (tail - list) / 8)
        return G_SLOT;
    a.slot = list + index * 8u;
    if (!GET(a.slot, 0, a.asset) || !stock_same(read, a.asset, 8, a.handle)
        || !stock_same(read, a.asset, 16, a.area) || !GET(a.asset, 0x18, a.desc)
        || !GET(a.desc, 0xd, kind))
        return G_ROLE;
    if (!GET(a.asset, 0x20, model) || model == UINT32_MAX || model % 1000000 != expected)
        return G_CONTENT;
    if (!stock_same(read, a.slot, 0, a.asset) || !stock_same(read, a.area, 0x1e8, list)
        || !stock_same(read, node, 0x30, a.handle) || !stock_same(read, a.area, 0x158, a.table)
        || !stock_same(read, deck, 0x28, a.area) || !stock_same(read, a.area, 8, a.source)
        || !GET(a.source, 0x38, key) || key != a.generation
        || !stock_same(read, campaign->image, G_CELLS, a.manager))
        return G_TORN;
    *out = a;
    return G_READY;
}

static enum GeometryStatus geometry_read(const Campaign *campaign, const GeometryRule *r,
                                         GeometrySample *out) {
    TandemRead read = campaign->read;
    GeometryOwner a;
    uint8_t kind;
    enum GeometryStatus status = geometry_find(campaign, r->cell, r->subject, r->model, &a);
    if (status != G_READY)
        return status;
    if (!stock_same(read, a.asset, 0, campaign->image + G_ACTIVE) || !GET(a.desc, 0xd, kind)
        || kind == 1)
        return G_ROLE;
    GeometrySample s = {.owner = a};
    if (!GET(a.asset, 0x3d0, s.state) || !GET(a.asset, 0x3d3, s.view)
        || !GET(a.asset, 0x3d4, s.retiring) || !GET(a.asset, 0x3d5, s.stage)
        || !GET(a.asset, 0x574, s.dirty) || !GET(a.asset, 0x582, s.can_break)
        || !GET(a.asset, 0x583, s.flags) || !GET(a.asset, 0x587, s.blocked)
        || !GET(a.asset, 0x5d8, s.queue) || !GET(a.area, 0x3b8, s.busy)
        || !stock_same(read, a.asset, 8, a.handle) || !stock_same(read, a.slot, 0, a.asset)
        || !stock_same(read, a.area, 0x158, a.table) || !stock_same(read, a.asset, 0x18, a.desc)
        || !stock_same(read, campaign->image, G_CELLS, a.manager))
        return G_TORN;
    s.stage = (s.stage >> 1) & 7;
    *out = s;
    if (s.flags & 4)
        return G_BROKEN; /* same predicate as 5:0, never AP */
    if (s.queue & 1)
        return G_QUEUED; /* pending until state four */
    if (s.state != 4)
        return G_LOADING;
    if (!(s.flags & 0x20) || !(s.view & 0x10) || (s.retiring & 0x10))
        return G_DISABLED;
    if ((s.can_break & 0x2a) != 2 || (s.blocked & 0x10) || s.stage > 2)
        return G_LOCKED;
    if (s.queue || s.busy || (s.dirty & 0x7003))
        return G_BUSY;
    return G_READY;
}
#endif
