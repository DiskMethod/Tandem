#include "pilot/movement/tracking.h"
#include "pilot/movement/watch.h"

#define SKY_IMAGE UINT64_C(0x140000000)

enum { SKY_ACTOR = 0x11000, SKY_ROW = 0x60000, SKY_REGISTRY = 0x81000, SKY_PROFILE = 0xb8000 };

static unsigned tempo_calls, tempo_reports;
static uintptr_t tempo_image = SKY_IMAGE, tempo_actor = SKY_ACTOR;
static float tempo_clock;

static bool tempo_read(uintptr_t p, void *out, size_t n) {
    if (p == tempo_image + AC6_CHARS_RVA && n == 8) {
        uintptr_t q = SKY_REGISTRY;
        memcpy(out, &q, 8);
        return true;
    }
    return readmem(p, out, n);
}

static void demand_tick(uintptr_t actor, int32_t n) {
    CHECK(actor == tempo_actor && n == 0);
    tempo_calls++;
    U32(actor, 0x190, 0);
}

bool pose_sample(uintptr_t image, TandemRead read, uintptr_t actor, PoseSample *p) {
    CHECK(image == tempo_image && read == tempo_read && actor == tempo_actor);
    *p = (PoseSample){
        .timed = true, .active = 1, .layer = 0, .fingerprint = 98, .playback = tempo_clock};
    return true;
}

static void tempo_log(const char *msg, int64_t a, int64_t b, int64_t c) {
    CHECK(msg && a >= 0 && b >= 0 && c >= 0);
    tempo_reports++;
}

static void tempo_tests(void) {
    static CGestures g;
    WatchPace watch = {0};
    torn = false;
    GuestSeat pin = {.manager = SKY_REGISTRY, .actor = 0x12000, .slot = SKY_PROFILE};
    CandidateIdentity other = {
        .rows = SKY_ROW,
        .actor = SKY_ACTOR,
        .handle = 2,
        .data = SKY_PROFILE,
        .data_id = 1,
        .controller = {.control = 0x32000, .effective = 0x32000, .local_effective = 0x42000}};
    TandemState s = {.positioned = true};
    Campaign c = {.image = SKY_IMAGE,
                  .read = tempo_read,
                  .synced = true,
                  .engine = true,
                  .world = true,
                  .linked = true,
                  .down = true,
                  .pin = &pin,
                  .state = &s,
                  .guest = &other,
                  .now = 2000,
                  .report = tempo_log};
    U64(SKY_REGISTRY, 0xa5a0, pin.actor);
    U64(SKY_REGISTRY, 0x6550, SKY_ROW);
    U64(SKY_ACTOR, 0, SKY_IMAGE + AC6_PLAYER_TYPE);
    U64(SKY_ACTOR, 8, 2);
    U64(SKY_ACTOR, 16, SKY_ROW + 32);
    U64(SKY_ROW, 32, SKY_ACTOR);
    U8(SKY_ROW + 32, 8, 4);
    U8(SKY_ROW + 32, 10, 0);
    U64(SKY_ACTOR, 0x4700, SKY_PROFILE);
    U8(SKY_ACTOR, 0x3b2, 1);
    U8(SKY_ACTOR, 0x364, 0);
    U32(SKY_ACTOR, 0x188, 5);
    U32(SKY_ACTOR, 0x18c, -2);
    for (unsigned i = 0; i < 8; i++) {
        c.now += 99;
        s.candidate_xyz[2] += 4000;
        U32(SKY_ACTOR, 0x190, -2);
        watch_body(&watch, &c, &g, true, true, demand_tick);
        CHECK(g.watching && g.frozen == (i >= 5));
    }
    CHECK(tempo_calls == 8 && watch.rate.confirmed == 8 && watch.rate.slow == 8);
    c.now += 99;
    tempo_clock += .12f;
    watch_body(&watch, &c, &g, true, true, demand_tick);
    CHECK(!g.frozen && watch.changes == 1 && tempo_calls == 8);
    watch_report(&watch, &c, &g);
    CHECK(tempo_reports == 8 && !watch.samples && !watch.rate.observed && !watch.distant);
    for (unsigned v = 0; v < 9; v++) {
        c.now += 101;
        U32(SKY_ACTOR, 0x190, -2);
        c.peer_down = v == 1;
        c.linked = v != 2;
        c.synced = v != 3;
        U8(SKY_ACTOR, 0x364, v == 4);
        other.controller.effective =
            v == 5 ? other.controller.local_effective : other.controller.control;
        U8(SKY_ROW + 32, 8, v == 6 ? 2 : 4);
        U64(SKY_ACTOR, 8, v == 7 ? 4 : 2);
        watch_body(&watch, &c, &g, v != 0, v != 8, demand_tick);
        CHECK(tempo_calls == 8 && !g.watching);
    }
    CHECK(!g.watching);
    puts("PASS observer timing: camera target, native demand readback, moving frozen clock, fixed "
         "policy, wrong seat and link loss");
}
