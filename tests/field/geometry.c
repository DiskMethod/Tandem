/* Two isolated campaign clients, original A97BE0 observer, synthetic
   read-only memory. No game, network, player files or OS hooks. */
#include <stdio.h>
#include <stdlib.h>
#include "field/field.c"
#include "campaign/catalog.h"
#include "campaign/events/wave.h"

#define CHECK(x)                                                \
    do {                                                        \
        if (!(x)) {                                             \
            fprintf(stderr, "geometry:%d: %s\n", __LINE__, #x); \
            exit(1);                                            \
        }                                                       \
    } while (0)

enum {
    BASE = 0x20000000,
    HOME = 0x10000,
    GUEST = 0x11000,
    SELF = 0x12000,
    SESSION = 0x1d000,
    WORLD = 0x1e000,
    CELLS = 0x20000,
    HEAD = 0x21000,
    DECK = 0x22000,
    CELL = 0x23000,
    LIST = 0x24000,
    TABLE = 0x25000,
    NAME = 0x26000,
    BODY = 0x27000,
    DESC = 0x28000,
    SCRIPT = 0x29000,
    RECORD = 0x2a000,
    EVENT = 0x2b000,
    PARAMS = 0x2c000,
    ARGS = 0x2d000,
    BLOB = 0x30000,
    STATUS = 0x40000
};

enum { MISS, PHYSICAL, QUEUE, HELD, REWIND, ARG_CHANGE, MASK_CHANGE, WRONG_RECORD };

typedef struct {
    uint8_t memory[STATUS], saved[sizeof surface], reader[sizeof parts];
    Campaign c;
    GeometryReceipt message;
    const GeometryArea *a;
    const GeometryRule *r;
    unsigned i, stage, operation, steps, retries, confirmed, split, gaps, refused, sends, attack;
    bool fresh, offline, global, paused, fail_native, drop, delay;
} Client;

static Client host, wing, *p;
static uint64_t now;
static TandemState state = {.gate = GATE_INACTIVE};
static TandemIdentity self = {.actor = HOME, .manager = SELF, .world = WORLD};
static CandidateIdentity guest = {.actor = GUEST, .handle = 99};
static GuestSeat pin = {.local_handle = 77, .session = SESSION};

static struct {
    _Atomic(uintptr_t) image;
    _Atomic(TandemRead) read;
    _Atomic(uint64_t) active, expires;
    WaveReader waves;
} bridge;

static uint64_t callback_now(void) {
    return now;
}

static bool bridge_alive(uint64_t *token) {
    *token = atomic_load(&bridge.active);
    return !!*token;
}

static const Area *bridge_area(uint64_t token) {
    return token ? areas + (token & 255) - 1 : NULL;
}

static uint32_t local_id(const Area *a, uint32_t e) {
    uint32_t base = story_map_base(a);
    return e > base && e - base < 10000 ? e - base : 0;
}

#define story_ptr stock_same
#include "campaign/events/wave_reader.h"

uint64_t campaign_millis(void) {
    return now;
}

bool story_approved(const Campaign *c) {
    return p && &p->c == c && c->linked;
}

bool story_paused(void) {
    return p->paused;
}

unsigned story_archive_window(const Campaign *c) {
    (void)c;
    return 0;
}

bool story_shutter_wait(const Campaign *c, unsigned actor, unsigned place) {
    (void)c;
    (void)actor;
    (void)place;
    return false;
}

uint32_t story_supply_used(const Campaign *c) {
    (void)c;
    return 0;
}

void story_talk_handler(StoryTalkHandler f) {
    (void)f;
}

void story_button_probe(StoryButtonHandler f) {
    (void)f;
}

void story_button_handler(StoryButtonHandler f) {
    (void)f;
}

bool player_linked(void) {
    return true;
}

int tandem_flag(uintptr_t image, TandemRead read, uint32_t flag) {
    (void)image;
    (void)read;
    (void)flag;
    return UNKNOWN;
}

static bool rd(uintptr_t addr, void *out, size_t n) {
    if (addr >= BASE) {
        uintptr_t v = addr == BASE + G_CELLS           ? CELLS
                      : addr == BASE + G_SWITCH        ? p->global
                      : addr == BASE + AC6_CHARS_RVA   ? SELF
                      : addr == BASE + AC6_WORLD_RVA   ? WORLD
                      : addr == BASE + AC6_SESSION_RVA ? SESSION
                                                       : 0;
        if (!v || n > 8)
            return false;
        memcpy(out, &v, n);
        return true;
    }
    if (addr > sizeof p->memory || n > sizeof p->memory - addr)
        return false;
    memcpy(out, p->memory + addr, n);
    return true;
}

static void put(uintptr_t at, uint64_t v, unsigned n) {
    CHECK(at >= 0x10000 && at + n <= sizeof p->memory && n <= 8);
    memcpy(p->memory + at, &v, n);
}

static void physical(void) {
    put(BODY + 0x583, 0x34, 1);
    put(BODY + 0x3d5, (p->stage + 1) * 2, 1);
    put(BODY + 0x5d8, 0, 1);
}

static void original(uintptr_t event, uintptr_t context) {
    CHECK(event == EVENT && context == SCRIPT);
    ++p->steps;
    if (p->operation == PHYSICAL)
        physical();
    if (p->operation == QUEUE)
        put(BODY + 0x5d8, 1, 1);
    if (p->operation == HELD)
        return;
    if (p->operation == REWIND)
        put(EVENT + 0xe0, 0, 4);
    else
        put(EVENT + 0xe0, p->r->pc + 1, 4);
    put(EVENT + 0x60, p->r->pc + 1, 4);
    put(EVENT + 0x68, 1, 1);
    if (p->operation == ARG_CHANGE)
        put(PARAMS + p->r->source, 0, 4);
    if (p->operation == MASK_CHANGE)
        put(EVENT + 0x184 + p->r->pc / 8, 0, 1);
    if (p->operation == WRONG_RECORD)
        put(EVENT + 0xc8, RECORD + 8, 8);
    put(ARGS, 0, 8); /* volatile buffer is no longer valid */
}

static uintptr_t *resolve(uintptr_t *pair, const uint32_t *key) {
    CHECK(p->c.engine && key[0] == p->r->subject && !key[1] && key[2] == 65535);
    CHECK(!atomic_load(&parts.writers) && !atomic_load(&bridge.waves.writers));
    pair[1] = p->attack == 1 ? BODY + 8 : BODY;
    if (p->attack == 2)
        put(BODY + 0x5d8, 1, 1);
    if (p->attack == 3)
        put(SESSION + 8, 1, 4);
    if (p->attack == 4)
        put(BODY + 8, 123, 8);
    if (p->attack == 5)
        atomic_store(&parts.live, 0);
    return pair;
}

static void receive_native(const uintptr_t *pair) {
    CHECK(!pair[0] && pair[1] == BODY && p->c.engine && !p->retries++);
    CHECK(!p->memory[BODY + 0x5d8] && !(p->memory[BODY + 0x583] & 4));
    if (!p->fail_native) {
        if (p->r->verb == 8)
            physical();
        else
            put(BODY + 0x5d8, 1, 1);
    }
}

static void deferred(const uintptr_t *pair, uint64_t a, uint8_t b, uint8_t c, uint8_t d) {
    CHECK(a == UINT64_MAX && b == 1 && c == 1 && !d && p->r->verb == 1);
    receive_native(pair);
}

static void immediate(const uintptr_t *pair, int32_t mode) {
    CHECK(mode == 1 && p->r->verb == 8);
    receive_native(pair);
}

static bool send_note(uint16_t type, const void *m, size_t n, bool reliable) {
    CHECK(type == TC_FIELD && n == sizeof p->message && reliable);
    if (p->drop)
        return false;
    memcpy(&p->message, m, n);
    p->fresh = true;
    ++p->sends;
    return true;
}

static void report_event(const char *name, int64_t a, int64_t b, int64_t d) {
    (void)b;
    (void)d;
    CHECK(*name);
    if (a != p->r->subject)
        return;
    if (!strcmp(name, "field.break-fixed"))
        ++p->confirmed;
    if (!strcmp(name, "field.break-gap"))
        ++p->gaps;
    if (!strcmp(name, "field.break-split"))
        ++p->split;
    if (!strcmp(name, "field.break-veto"))
        ++p->refused;
}

static void swap(Client *q) {
    /* Plain object-representation snapshots between serialized ticks; no
       callback can be on the stack during a client switch. */
    CHECK(!atomic_load(&parts.writers));
    if (p == q)
        return;
    if (p) {
        memcpy(p->saved, &surface, sizeof surface);
        memcpy(p->reader, &parts, sizeof parts);
    }
    p = q;
    if (!p)
        return;
    memcpy(&surface, p->saved, sizeof surface);
    memcpy(&parts, p->reader, sizeof parts);
    atomic_store(&bridge.active, story_map(p->a->mission) - areas + 1);
    atomic_store(&bridge.expires, now + 2000);
}

static void prepare_event(unsigned earlier) {
    const GeometryRule *r = p->r;
    put(EVENT, BASE + 0x387cfd0, 8);
    put(EVENT + 0x28, (210000u + p->a->map) * 10000u + r->event, 4);
    put(EVENT + 0x2c, r->slot, 2);
    put(EVENT + 0x88, p->c.scene, 4);
    put(EVENT + 0x184 + r->pc / 8, 1u << (r->pc % 8), 1);
    put(SCRIPT + 8, BLOB, 8);
    put(BLOB + 12, 0x5000, 4);
    put(BLOB + 0x28, 0x300, 8);
    put(BLOB + 0x78, 0x3000, 8);
    put(RECORD, r->event, 8);
    put(RECORD + 8, r->length, 8);
    uintptr_t ins = BLOB + 0x300 + r->pc * 32;
    put(ins, 2005, 4);
    put(ins + 4, r->verb, 4);
    put(ins + 8, 8, 8);
    put(BLOB + 0x3000, r->source == 255 ? r->operand : 0xfeed, 4);
    put(BLOB + 0x3004, r->mode, 4);
    put(ARGS, r->operand, 4);
    put(ARGS + 4, r->mode, 4);
    if (r->source != 255)
        put(PARAMS + r->source, r->operand, 4);
    GeometryCursor c = {.script = SCRIPT,
                        .record = RECORD,
                        .bytes = 64,
                        .parameters = PARAMS,
                        .pc = r->pc - earlier,
                        .asset = SCRIPT,
                        .instruction = ins - earlier * 32,
                        .args = ARGS,
                        .step = 1};
    memcpy(p->memory + EVENT + 0xc0, &c, sizeof c);
}

static void setup(Client *q, const GeometryArea *a, unsigned i, unsigned stage) {
    bool first = q == &host;
    swap(q);
    q->r = geometry_rules + a->first + i;
    q->i = i;
    q->stage = stage;
    unsigned scene = 0x01000000u | (a->map / 100) << 16 | (a->map % 100) << 8;
    q->c = (Campaign){.image = BASE,
                      .read = rd,
                      .state = &state,
                      .self = &self,
                      .pin = &pin,
                      .guest = &guest,
                      .host = first,
                      .room = 23,
                      .epoch = first ? 71 : 72,
                      .peer_epoch = first ? 72 : 71,
                      .scene = scene,
                      .peer_scene = scene,
                      .mission = a->mission,
                      .peer_mission = a->mission,
                      .engine = true,
                      .world = true,
                      .synced = true,
                      .linked = true,
                      .send = send_note,
                      .report = report_event,
                      .now = now};
    q->global = true;
    put(SELF + 0xa5a0, HOME, 8);
    put(HOME + 8, pin.local_handle, 8);
    put(GUEST + 8, guest.handle, 8);
    put(CELLS + 32, HEAD, 8);
    put(HEAD + 8, DECK, 8);
    put(HEAD + 0x19, 1, 1);
    put(DECK, HEAD, 8);
    put(DECK + 16, HEAD, 8);
    put(DECK + 32, p->r->cell, 4);
    put(DECK + 40, CELL, 8);
    put(CELL, p->r->cell, 4);
    put(CELL + 8, 0x2e000, 8);
    put(CELL + 0x158, TABLE, 8);
    put(CELL + 0x1a0, 1, 1);
    put(CELL + 0x1e8, LIST, 8);
    put(CELL + 0x1f0, LIST + 24, 8);
    put(TABLE + 8, NAME, 8);
    put(TABLE + 0x19, 1, 1);
    put(NAME, TABLE, 8);
    put(NAME + 16, TABLE, 8);
    put(NAME + 0x20, p->r->subject, 4);
    put(NAME + 0x28, 65535, 2);
    uint64_t handle = ((uint64_t)p->r->cell << 32) | (first ? 0x61000002u : 0x8a000002u);
    put(NAME + 0x30, handle, 8);
    put(LIST + 16, BODY, 8);
    put(BODY, BASE + G_ACTIVE, 8);
    put(BODY + 8, handle, 8);
    put(BODY + 16, CELL, 8);
    put(BODY + 24, DESC, 8);
    put(BODY + 32, 1000000 + p->r->model, 4);
    put(BODY + 0x3d0, 4, 1);
    put(BODY + 0x3d3, 0x10, 1);
    put(BODY + 0x3d5, stage * 2, 1);
    put(BODY + 0x582, 2, 1);
    put(BODY + 0x583, 0x30, 1);
    GeometrySample s;
    CHECK(geometry_read(&p->c, p->r, &s) == G_READY && s.owner.handle == handle
          && s.stage == stage);
}

static bool inject(GeometryReceipt m, size_t n, bool reliable) {
    TcHead h = {.kind = TC_FIELD,
                .epoch = p->c.peer_epoch,
                .mission = p->c.mission,
                .scene = p->c.scene,
                .bytes = (uint16_t)n,
                .reliable = reliable};
    p->c.engine = false;
    bool ok = field_receive(&p->c, &h, &m);
    p->c.engine = true;
    return ok;
}

static void relay(Client *from, Client *to) {
    if (!from->fresh)
        return;
    from->fresh = false;
    swap(to);
    if (p->offline)
        return;
    CHECK(inject(from->message, sizeof from->message, true));
    CHECK(inject(from->message, sizeof from->message, true)); /* duplicate delivery */
}

static void draw(Client *q) {
    swap(q);
    q->c.now = now;
    if (p->retries && p->memory[BODY + 0x5d8] && !p->delay)
        physical();
    field_tick(&q->c);
}

static void run_ticks(unsigned count) {
    for (unsigned i = 0; i < count; i++) {
        now += 55;
        draw(&host);
        draw(&wing);
        relay(&host, &wing);
        relay(&wing, &host);
    }
}

static void pair_init(const GeometryArea *a, unsigned i, unsigned stage) {
    CHECK(a && i < a->count && a->actions <= a->count && a->count <= G_PARTS);
    swap(NULL);
    memset(&host, 0, sizeof host);
    memset(&wing, 0, sizeof wing);
    host.a = wing.a = a;
    now += 10000;
    setup(&host, a, i, stage);
    setup(&wing, a, i, stage);
}

static void visit(Client *q, unsigned op) {
    swap(q);
    unsigned before = p->steps;
    p->operation = op;
    wave_observe(EVENT, SCRIPT, original);
    CHECK(p->steps == before + 1 && !atomic_load(&parts.writers)
          && !atomic_load(&bridge.waves.writers));
}

static void dispatch(Client *q, unsigned op, unsigned earlier) {
    swap(q);
    prepare_event(earlier);
    visit(q, op);
}

static void coverage(void) {
    unsigned tested = 0, probes = 0, queued = 0;
    bool seen[sizeof geometry_rules / sizeof *geometry_rules] = {0};
    for (unsigned j = 0; j < sizeof geometry_areas / sizeof *geometry_areas; j++) {
        const GeometryArea *a = geometry_areas + j;
        CHECK(story_map(a->mission)->mst == a->map);
        for (unsigned i = 0; i < a->count; i++) {
            unsigned index = a->first + i;
            if (seen[index])
                continue;
            seen[index] = true;
            const GeometryRule *r = geometry_rules + index;
            pair_init(a, i, index % 3);
            run_ticks(12);
            if (i >= a->actions) {
                CHECK(!r->event && !r->verb);
                ++probes;
                swap(&host);
                physical();
                run_ticks(62);
                CHECK(!host.retries && !wing.retries && wing.split);
                continue;
            }
            ++tested;
            queued += r->verb == 1;
            CHECK((r->verb == 1 || (r->verb == 8 && r->mode == 1)) && r->pc < r->length
                  && r->event);
            CHECK((r->subject / 1000 % 10 < 5 || r->subject / 1000 % 10 > 7) && r->subject > 10000);
            Client *source = index & 1 ? &host : &wing, *need = index & 1 ? &wing : &host;
            dispatch(source, PHYSICAL, 0);
            dispatch(need, MISS, r->pc > 0);
            run_ticks(14);
            CHECK(!host.retries && !wing.retries);
            run_ticks(46);
            if (need->retries != 1 || !need->confirmed) {
                swap(need);
                GeometryPart *t = surface.row + i;
                fprintf(stderr,
                        "mission %u #%u pc%u order %llu state %u revoked %d %u base %d seq %u peer "
                        "%u/%u seen %x verified %x retries %u\n",
                        a->mission, i, r->pc, (unsigned long long)t->order, t->state, t->retired,
                        t->reason, t->baseline, surface.seq, surface.remote.seq, surface.remote.ack,
                        surface.remote.seen, surface.remote.verified, need->retries);
            }
            CHECK(!source->retries && need->retries == 1 && need->confirmed == 1 && !need->refused);
            run_ticks(77);
            CHECK(!need->gaps && need->retries == 1 && !source->retries);
        }
    }
    CHECK(tested == 89 && queued == 80 && probes == 14);
    printf("Geometry: %u independent registered actions including %u deferred, both directions, "
           "%u observation-only placements, transient args and duplicate packets.\n",
           tested, queued, probes);
}

static void start(void) {
    pair_init(geometry_area(2080), 2, 1);
    CHECK(wing.r->event == 2016 && wing.r->subject == 2101401324);
    run_ticks(10);
    dispatch(&host, PHYSICAL, 0);
}

static void triple_step(uintptr_t event, uintptr_t context) {
    CHECK(event == EVENT && context == SCRIPT);
    ++p->steps;
    unsigned end = p->r->pc + 3;
    put(EVENT + 0x60, end, 4);
    put(EVENT + 0x68, 1, 1);
    put(EVENT + 0xe0, end, 4);
}

static void triple(void) {
    pair_init(geometry_area(3420), 0, 0);
    run_ticks(5);
    for (unsigned n = 0; n < 2; n++) {
        swap(n ? &host : &wing);
        prepare_event(0);
        const GeometryRule *start = p->r;
        CHECK(p->a->actions == 3);
        for (unsigned j = 0; j < 3; j++) {
            const GeometryRule *r = start + j;
            CHECK(r->event == start->event && r->slot == start->slot && r->pc == start->pc + j
                  && r->source == 255);
            uintptr_t ins = BLOB + 0x300 + 32 * r->pc;
            put(ins, 2005, 4);
            put(ins + 4, r->verb, 4);
            put(ins + 8, 8, 8);
            put(ins + 16, 8 * j, 8);
            put(BLOB + 0x3000 + 8 * j, r->operand, 4);
            put(BLOB + 0x3004 + 8 * j, r->mode, 4);
        }
        put(EVENT + 0x184, (n ? 7 : 5) << start->pc, 4);
        wave_observe(EVENT, SCRIPT, triple_step);
        CHECK(p->steps == 1 && atomic_load(&parts.row[0].order) == surface.permit
              && atomic_load(&parts.row[2].order) == surface.permit
              && (atomic_load(&parts.row[1].order) == surface.permit) == !!n);
    }
    /* A delayed observer crossing a lease boundary cannot write into
       the fresh callback generation, even within the same mission. */
    start();
    swap(&wing);
    prepare_event(0);
    GeometryVisit old;
    CHECK(field_geometry_enter(&old, rd, BASE, p->a->map, EVENT));
    geometry_quiet();
    field_tick(&wing.c);
    CHECK(old.ticket != surface.permit);
    original(EVENT, SCRIPT);
    field_geometry_leave(&old, EVENT, true);
    CHECK(!atomic_load(&parts.writers) && atomic_load(&parts.row[p->i].order) != surface.permit);
    run_ticks(40);
    CHECK(!wing.retries);
    puts("Geometry: one original for three adjacent orders, independent masks and stale callback "
         "lease.");
}

static void faults(void) {
    for (unsigned code = 0; code <= 42; code++) {
        start();
        swap(&wing);
        prepare_event(0);
        unsigned op = MISS;
        uintptr_t target = BLOB + 0x300 + p->r->pc * 32;
        switch (code) {
            case 0:
                op = HELD;
                break;
            case 1:
                op = REWIND;
                break;
            case 2:
                op = MASK_CHANGE;
                break;
            case 3:
                op = ARG_CHANGE;
                break;
            case 4:
                op = WRONG_RECORD;
                break;
            case 5:
                put(EVENT + 0x184 + p->r->pc / 8, 0, 1);
                break;
            case 6:
                put(EVENT + 0x100, 2, 4);
                break;
            case 7:
                put(EVENT + 0x2c, 3, 2);
                break;
            case 8:
                put(EVENT + 0x88, 0x01002900, 4);
                break;
            case 9:
                put(PARAMS + p->r->source, 1325, 4);
                break;
            case 10:
                put(ARGS, 1320, 4);
                break;
            case 11:
                put(ARGS + 4, 0, 4);
                break;
            case 12:
                put(target + 8, 12, 8);
                break;
            case 13:
                put(target + 4, 1, 4);
                break;
            case 14:
                put(target, 2004, 4);
                break;
            case 15:
                put(target + 16, UINT64_MAX, 8);
                break;
            case 16:
                put(RECORD + 8, 555, 8);
                break;
            case 17:
                put(EVENT + 0xd0, 10, 4);
                break;
            case 18:
                put(EVENT + 0xf0, target + 32, 8);
                break;
            case 19:
                put(EVENT, 0, 8);
                break;
            case 20:
                put(SESSION + 8, 1, 4);
                break;
            case 21:
                put(GUEST + 8, 123, 8);
                break;
            case 22:
                put(CELL + 0x1a0, 0, 1);
                break;
            case 23:
                put(BODY + 0x582, 10, 1);
                break;
            case 24:
                put(BODY + 0x587, 16, 1);
                break;
            case 25:
                put(BODY + 0x3d3, 0, 1);
                break;
            case 26:
                put(BODY + 0x583, 16, 1);
                break;
            case 27:
                put(BODY + 0x574, 0x1000, 4);
                break;
            case 28:
                put(CELL + 0x3b8, 1, 1);
                break;
            case 29:
                put(BODY + 0x3d0, 2, 1);
                break;
            case 30:
                put(BODY + 0x3d5, 4, 1);
                break;
            case 31:
                put(BODY + 32, 999999, 4);
                break;
            case 32:
                put(DESC + 13, 1, 1);
                break;
            case 33:
                put(BODY, BASE + 123, 8);
                break;
            case 34:
                put(NAME + 36, 1, 4);
                break;
            case 35:
                put(NAME + 40, 0, 2);
                break;
            case 36:
                put(LIST + 16, 0, 8);
                break;
            case 37:
                put(NAME + 0x30, 0x0101280060000002ULL, 8);
                break;
            case 38:
                put(BLOB + 12, 120, 4);
                break;
            case 39:
                put(NAME, NAME, 8);
                put(NAME + 16, NAME, 8);
                put(NAME + 32, p->r->subject + 1, 4);
                break;
            case 40:
                put(EVENT + 0x28, 2101402017, 4);
                break;
            case 41:
                put(0x2e038, 2, 4);
                break;
            case 42:
                put(CELL, p->r->cell + 1, 4);
                break;
        }
        visit(&wing, op);
        run_ticks(46);
        if (wing.retries)
            fprintf(stderr, "incorrect retry at fault %u\n", code);
        CHECK(!wing.retries && !host.retries);
    }
    for (unsigned fail = 1; fail <= 5; fail++) {
        start();
        wing.attack = fail;
        dispatch(&wing, MISS, 0);
        run_ticks(45);
        CHECK(!wing.retries && !host.retries);
    }
    puts("Geometry: identity/slot/cursor/operand/owner refusals, enable/lock/queue and final "
         "rechecks.");
}

static void protocol(void) {
    start();
    run_ticks(12);
    swap(&wing);
    GeometryReceipt ref = host.message;
    uint32_t bit = geometry_bit(p->i);
    CHECK((ref.verified & bit) && (ref.broken & bit) && surface.remote.seq == ref.seq);
    unsigned before = surface.last;
    for (unsigned i = 0; i < 12; i++) {
        GeometryReceipt w = ref;
        w.seq++;
        switch (i) {
            case 0:
                w.book++;
                break;
            case 1:
                w.to++;
                break;
            case 2:
                w.pad = 1;
                break;
            case 3:
                w.seq = 0;
                break;
            case 4:
                w.ack = UINT32_MAX;
                break;
            case 5:
                w.seen |= geometry_bit(31);
                break;
            case 6:
                w.called |= geometry_bit(surface.area->actions);
                break;
            case 7:
                w.called = 0;
                break;
            case 8:
                w.seen = 0;
                break;
            case 9:
                w.broken = 0;
                break;
            case 10:
                w.high = w.low = bit;
                break;
            case 11:
                w.echo = surface.ticket + 1;
                w.ack = 1;
                break;
        }
        CHECK(!inject(w, sizeof w, true) && before == surface.last);
    }
    CHECK(!inject(ref, sizeof ref - 1, true) && !inject(ref, sizeof ref, false));
    ref.ticket += 256;
    ref.seq++;
    CHECK(inject(ref, sizeof ref, true) && before == surface.last);
    run_ticks(45);
    CHECK(!wing.retries && wing.split);
    /* A real local order is insufficient if nobody has sent a fresh
       round trip or our receipt stream was never delivered. */
    start();
    wing.drop = true;
    dispatch(&wing, MISS, 0);
    run_ticks(127);
    CHECK(!wing.retries && wing.gaps);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(9);
    wing.offline = true;
    for (unsigned i = 0; i < 35; i++) {
        run_ticks(1);
        swap(&wing);
        GeometryReceipt stale = surface.remote;
        CHECK(inject(stale, sizeof stale, true));
    }
    CHECK(!wing.retries);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(11);
    wing.offline = true;
    GeometryReceipt old = host.message;
    run_ticks(17);
    swap(&wing);
    old.seq += 3;
    CHECK(inject(old, sizeof old, true));
    run_ticks(4);
    old.seq += 3;
    CHECK(inject(old, sizeof old, true));
    run_ticks(4);
    CHECK(!wing.retries);
    puts("Geometry: no commands from packets, shapes, wrong catalog/epoch, stale or absent "
         "acknowledgements.");
}

static void lifecycle(void) {
    start();
    dispatch(&wing, PHYSICAL, 0);
    run_ticks(45);
    CHECK(!wing.retries && !host.retries && !host.split && !wing.split);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(7);
    dispatch(&wing, MISS, 0);
    run_ticks(40);
    CHECK(!wing.retries && wing.refused);
    start();
    dispatch(&wing, QUEUE, 0);
    run_ticks(8);
    swap(&wing);
    put(BODY + 0x5d8, 0, 1);
    run_ticks(120);
    CHECK(!wing.retries && wing.gaps);
    start();
    dispatch(&wing, MISS, 0);
    put(BODY + 0x5d8, 2, 1);
    run_ticks(5);
    swap(&wing);
    put(BODY + 0x5d8, 0, 1);
    run_ticks(35);
    CHECK(!wing.retries && wing.refused);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(5);
    swap(&wing);
    physical();
    run_ticks(4);
    swap(&wing);
    put(BODY + 0x583, 0x30, 1);
    put(BODY + 0x3d5, 2, 1);
    run_ticks(45);
    CHECK(!wing.retries && wing.refused);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(6);
    swap(&wing);
    /* Valid replacement handle and slot, but not the original incarnation. */
    put(NAME + 0x30, 0x010128008b000002ULL, 8);
    put(BODY + 8, 0x010128008b000002ULL, 8);
    run_ticks(45);
    CHECK(!wing.retries && wing.refused);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(7);
    wing.paused = true;
    run_ticks(4);
    wing.paused = false;
    run_ticks(40);
    CHECK(!wing.retries && !host.retries);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(7);
    wing.c.synced = false;
    run_ticks(3);
    wing.c.synced = true;
    run_ticks(43);
    CHECK(!wing.retries);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(5);
    wing.c.scene++;
    wing.c.peer_scene++;
    wing.offline = host.offline = true;
    run_ticks(2);
    wing.c.scene--;
    wing.c.peer_scene--;
    wing.offline = host.offline = false;
    run_ticks(42);
    CHECK(!wing.retries);
    start();
    dispatch(&wing, MISS, 0);
    run_ticks(11);
    swap(&wing);
    GeometryReceipt old = host.message;
    wing.c.epoch++;
    host.c.peer_epoch++;
    wing.c.peer_epoch++;
    host.c.epoch++;
    run_ticks(2);
    swap(&wing);
    CHECK(!inject(old, sizeof old, true));
    run_ticks(42);
    CHECK(!wing.retries);
    start();
    dispatch(&wing, MISS, 0);
    wing.fail_native = true;
    run_ticks(129);
    CHECK(wing.retries == 1 && wing.gaps && !wing.confirmed);
    /* An initially unloaded part can be observed after both local
       dispatches. An older streamed-out predecessor must never authorize. */
    pair_init(geometry_area(2080), 2, 1);
    swap(&wing);
    put(CELL + 0x1a0, 0, 1);
    run_ticks(12);
    dispatch(&host, PHYSICAL, 0);
    dispatch(&wing, MISS, 0);
    run_ticks(18);
    CHECK(!wing.retries);
    swap(&wing);
    put(CELL + 0x1a0, 1, 1);
    run_ticks(39);
    CHECK(wing.retries == 1 && wing.confirmed == 1);
    /* Same key but initially different destruction stage, or no trusted
       pre-break sample on the reporting pilot, must not be replayed. */
    pair_init(geometry_area(2080), 2, 1);
    swap(&wing);
    put(BODY + 0x3d5, 0, 1);
    run_ticks(12);
    dispatch(&host, PHYSICAL, 0);
    dispatch(&wing, MISS, 0);
    run_ticks(42);
    CHECK(!wing.retries);
    pair_init(geometry_area(2080), 2, 1);
    swap(&host);
    put(CELL + 0x1a0, 0, 1);
    run_ticks(12);
    swap(&host);
    put(CELL + 0x1a0, 1, 1);
    dispatch(&host, PHYSICAL, 0);
    dispatch(&wing, MISS, 0);
    run_ticks(43);
    CHECK(!wing.retries && wing.split);
    start();
    dispatch(&wing, MISS, 0);
    wing.global = false;
    run_ticks(22);
    CHECK(!wing.retries);
    wing.global = true;
    run_ticks(21);
    CHECK(wing.retries == 1 && wing.confirmed);
    start();
    dispatch(&wing, MISS, 0);
    wing.c.down = true;
    run_ticks(32);
    CHECK(!wing.retries);
    puts("Geometry: native success, queue, single failure, pause/reset, reconnect, streaming, "
         "stages, vetoes and stale incarnations.");
}

static void skew(void) {
    /* Different frame rates, registration skew, delay, dropped initial
       reports and occasional duplicate deliveries. No wall-clock waits. */
    unsigned recovered = 0;
    for (unsigned seed = 0; seed < 48; seed++) {
        const GeometryArea *a = geometry_area(seed % 3 == 0 ? 3030 : seed % 3 == 1 ? 2080 : 6010);
        pair_init(a, seed % a->actions, seed % 3);
        run_ticks(12);
        Client *reporter = seed & 1 ? &wing : &host, *late = seed & 1 ? &host : &wing;
        unsigned offset = seed % 11 * 90;
        uint64_t start = now;
        bool omitted = seed % 8 == 0;
        for (unsigned step = 0; step <= 5000; step += 10) {
            now = start + step;
            if (!(step % 20))
                draw(reporter);
            if (!(step % 50))
                draw(late);
            if (step == (seed % 2 ? offset : 0))
                dispatch(reporter, PHYSICAL, 0);
            if (step == (seed % 2 ? 0 : offset) && !omitted)
                dispatch(late, MISS, 0);
            if (step < 600 && step % 130 == 0)
                reporter->fresh = late->fresh = false;
            if ((step + 40) % 110 == 0)
                relay(reporter, late);
            if ((step + 30) % 100 == 0)
                relay(late, reporter);
        }
        CHECK(!reporter->retries && late->retries == !omitted && late->confirmed == !omitted);
        recovered += late->confirmed;
    }
    CHECK(recovered == 42);
    puts("Geometry: 48 skewed two-client runs, all 42 qualified repairs and 6 absent orders "
         "refused.");
}

#include "tests/pilot/break_arguments.inc"

int main(void) {
    input.enabled = true;
    geometry_native.resolve = resolve;
    geometry_native.deferred = deferred;
    geometry_native.immediate = immediate;
    atomic_store(&bridge.image, BASE);
    atomic_store(&bridge.read, rd);
    (void)wave_step;
    CHECK(wave_valid(areas, &(WaveWire){0}));
    coverage();
    triple();
    faults();
    protocol();
    lifecycle();
    skew();
    absent_substitutions();
    return 0;
}
