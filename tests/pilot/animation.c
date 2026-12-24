#include "pilot/movement/graph.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x)                                                       \
    do {                                                               \
        if (!(x)) {                                                    \
            fprintf(stderr, "graph test line %d: %s\n", __LINE__, #x); \
            exit(1);                                                   \
        }                                                              \
    } while (0)
#define U8(p, k, n) set((p) + (k), 1, (uint8_t)(n))
#define U32(p, k, n) set((p) + (k), 4, (uint32_t)(n))
#define U64(p, k, n) set((p) + (k), 8, (uint64_t)(n))

enum {
    ME = 0x10000,
    REMOTE = 0x100000,
    ACT = 0x8000,
    SYNC = 0x4e000,
    PIECE = 0x50000,
    BODY = ACT + 0x20,
    ARM = ACT + 0x2700,
    ITEM = PIECE + 0x1330,
    ROWS = 0x61000
};

static uint8_t storage[0x200000];
static uint64_t now;

static uint64_t time_now(void) {
    return now;
}

static unsigned writes[4], commits, events;
static bool torn;
static CPulse logbook[40];
static unsigned type[40], sizes[40];
static uint32_t view;

static uintptr_t at(unsigned actor, unsigned off) {
    return (uintptr_t)actor + off;
}

static void set(uintptr_t p, size_t n, uint64_t x) {
    CHECK(p + n < sizeof(storage));
    memcpy(storage + p, &x, n);
}

static bool readmem(uintptr_t p, void *dest, size_t n) {
    if (torn || p >= sizeof(storage) || n > sizeof(storage) - p)
        return false;
    memcpy(dest, storage + p, n);
    return true;
}

static void writer(NrView **view, const NrVector *v, uint8_t flags) {
    NrCollector *q = (*view)->local;
    CHECK(!flags && (*view)->id == -1);
    for (unsigned j = 0; j < 4; j++)
        if (v[j].first) {
            unsigned len = (unsigned)((const char *)v[j].end - (const char *)v[j].first);
            CHECK(len && len < NR_BLOB);
            CHECK(q->table->send(q, v[j].first, len, 8 + j));
            writes[j] += len / (j ? 4 : 8);
        }
}

static void graph_at(uintptr_t p, bool body, bool root, int selector, int slot, unsigned seed) {
    unsigned a = view;
    view += 0x1000;
    U32(p, body ? 16 : 0, 1);
    U32(p, body ? 20 : 4, -1);
    U64(p, body ? (root ? 0x38 : 0x68) : 0x18, a);
    a += body ? 8 : 0;
    U64(a, 0, a + 0x40);
    U32(a, 8, 0x3000c);
    U64(a, 16, a + 0x80);
    U32(a, 0x40, body ? 256 : 96);
    U32(a, 0x44, 5);
    for (unsigned j = 0; j < 5; j++)
        U32(a, 0x80 + (body ? 256 : 96) + 160 * j, seed + 3 * j);
    if (!body) {
        if (slot < 0)
            U8(p, 0x88, selector);
        else {
            U32(p, 0x15c, selector);
            U8(p, 0x68, slot);
        }
    }
}

static void actor(uintptr_t image, unsigned base) {
    uint64_t h = base == ME ? 103 : 107;
    unsigned modules = base + 0x6000;
    U64(base, 0, image + AC6_PLAYER_TYPE);
    U64(base, 8, h);
    U64(base, 0x320, modules);
    U64(modules, 0x28, base + ACT);
    U64(modules, 0x30, base + SYNC);
    U64(base + ACT, 0, image + 0x37ff2d8);
    U64(base + ACT, 8, base);
    U64(base + SYNC, 0, image + 0x37ff820);
    U64(base + SYNC, 8, base);
    U8(base + SYNC, 0x238, 1);
    U64(base, 0x47f8, base + 0x7000);
    U64(base, 0x58, base + 0x6800);
    U64(base + 0x7000, 0, image + 0x39f8b10);
    U64(base + 0x7000, 8, base + 0x6800);
    U64(base + 0x7000, 0xa8 + 8 * 8, base + 0x7400);
    U32(base + 0x7400, 0x88, 1);
    U64(base + 0x7400, 8, base + 0x7600);
    U32(base + 0x7600, 0x170, 26);
    U64(base + 0x7600, 0x1e0, base + PIECE);
    U64(base + PIECE, 0, image + 0x3802300);
    U64(base + PIECE, 8, base);
    U32(base + PIECE, 0x30, 26);
    view = base + ROWS;
    graph_at(at(base, BODY), true, false, 0, 0, 0);
    for (unsigned i = 0; i < 19; i++)
        graph_at(at(base, ARM + 0x1340 * i), false, false, i, -1, i);
    graph_at(at(base, ARM + 45 * 0x1340), false, false, 45, -1, 1234);
    graph_at(at(base, PIECE + 0x40), true, true, 26, 0, 550);
    for (int j = 0; j < 11; j++)
        graph_at(at(base, ITEM + 0x12b0 * j), false, false, 26, j, 31 + j);
}

static bool send_frame(uint16_t t, const void *packet, size_t n, bool reliable) {
    CHECK(events < 40 && cg_validate(packet, n) && (t == CP_EDGE) == reliable);
    memcpy(&logbook[events], packet, n);
    type[events] = t;
    sizes[events++] = (unsigned)n;
    return true;
}

static void queue(Campaign *c, CGestures *g, unsigned idx) {
    TcHead h = {.kind = (uint16_t)type[idx], .bytes = (uint16_t)sizes[idx]};
    CHECK(cg_receive(c, g, &h, &logbook[idx], c->now));
}

static void poll_all(NrBus *bus) {
    uint8_t buf[256];
    bool hit = false;
    for (unsigned j = 8; j <= 12; j++) {
        MotionDestination dst = {buf, 256, 0};
        MotionReply r;
        CHECK(nr_receive(bus, &r, &dst, j) == &r);
        if (r.used)
            hit = true;
    }
    if (hit)
        commits++;
}

#include "tests/pilot/lanes.inc"
#include "tests/pilot/sustain.inc"
#include "tests/pilot/watch.inc"
#include "tests/pilot/observer.inc"

int main(void) {
    CGestures sender = {0}, receiver = {0};
    NrBus bus = {0};
    TandemIdentity me = {.actor = ME};
    CandidateIdentity guest = {.actor = REMOTE, .handle = 107};
    Campaign c = {.image = (uintptr_t)writer - 0x9543b0,
                  .read = readmem,
                  .synced = true,
                  .self = &me,
                  .guest = &guest,
                  .send = send_frame,
                  .now = 1000};
    now = c.now;
    actor(c.image, ME);
    actor(c.image, REMOTE);
    nr_open(&bus, 8, time_now);
    cg_capture(&c, &sender);
    CHECK(events == 2 && type[0] == CP_EDGE && type[1] == CP_REFERENCE && logbook[0].n == 33);
    queue(&c, &receiver, 0);
    queue(&c, &receiver, 1);
    for (unsigned j = 0; j < 5; j++) {
        cg_apply(&c, &receiver, &bus, 8);
        poll_all(&bus);
        now = c.now += 16;
    }
    CHECK(!receiver.count && !receiver.staging.n && commits == 2 && receiver.applied == 33);
    CHECK(writes[0] == 1 && writes[1] == 20 && writes[2] == 1 && writes[3] == 11);
    /* A repeated release with identical row must be a new event; the
       receiver's busy pending row is not a reason to lose that edge. */
    U32(ME + ITEM, 0x150, 2);
    cg_capture(&c, &sender);
    CHECK(events == 3 && logbook[2].n == 1);
    U32(REMOTE + ITEM, 4, 1);
    queue(&c, &receiver, 2);
    cg_apply(&c, &receiver, &bus, 8);
    CHECK(receiver.count == 1);
    U32(REMOTE + ITEM, 4, -1);
    now = c.now += 16;
    cg_apply(&c, &receiver, &bus, 8);
    CHECK(receiver.count == 1 && receiver.staging.n == 1);
    now = c.now += 120;
    poll_all(&bus);
    CHECK(bus.expired == 1 && commits == 2);
    /* Only an explicit pre-consumption expiration can resubmit the
       original edge. A simultaneous reference cannot double it. */
    now = c.now += 160;
    cg_capture(&c, &sender);
    CHECK(type[3] == CP_REFERENCE);
    queue(&c, &receiver, 3);
    cg_apply(&c, &receiver, &bus, 8);
    poll_all(&bus);
    now = c.now += 16;
    cg_apply(&c, &receiver, &bus, 8);
    CHECK(commits == 3 && receiver.applied == 34);
    queue(&c, &receiver, 2);
    cg_apply(&c, &receiver, &bus, 8);
    poll_all(&bus);
    CHECK(commits == 3);
    U32(ME + ARM, 0, 4);
    cg_capture(&c, &sender);
    CHECK(logbook[4].n == 1);
    logbook[4].change[0].label ^= 17;
    queue(&c, &receiver, 4);
    cg_apply(&c, &receiver, &bus, 8);
    poll_all(&bus);
    CHECK(commits == 3 && receiver.refused == 1);
    torn = true;
    cg_capture(&c, &sender);
    CHECK(events == 5);
    puts("PASS graphs: four real adapter lanes, 33 simultaneous entries, deferred handoff, expired "
         "and repeated actions");
    /* This input is the isolated receiver's copy, not the sender log. */
    CPulse original = logbook[0];
    lane_tests(&c, &original);
    sustained_test(&c);
    tempo_tests();
    observer_runs(&c);
    return 0;
}
