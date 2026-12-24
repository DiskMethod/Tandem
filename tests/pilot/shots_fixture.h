#ifndef TANDEM_TEST_SHOTS_FIXTURE_H
#define TANDEM_TEST_SHOTS_FIXTURE_H
/* Simulated projectile records, pool and parameter geometry. All addresses are fixture indices. */
#include "pilot/weapons/project.h"
static enum NrFireStep simulate_submit(const ShotLocal *, uint32_t *);
#define cs_project simulate_submit
#include "pilot/weapons/launch.c"
#undef cs_project
#include <stdio.h>
#include <stdlib.h>
#define REQUIRE(x)                                          \
    do {                                                    \
        if (!(x)) {                                         \
            fprintf(stderr, "shot:%d: %s\n", __LINE__, #x); \
            exit(1);                                        \
        }                                                   \
    } while (0)

enum {
    PC = 0x10000,
    RC = 0x18000,
    NPC = 0x20000,
    MANAGER = 0x26000,
    POOL = 0x28000,
    BASE = 0x38000,
    REPO = 0x50000,
    PC_BEHAVIOR = 0x55000,
    PC_BULLET = 0x85000,
    NPC_BEHAVIOR = 0x120000,
    NPC_BULLET = 0x210000,
    MAXIMUM = 0x500000
};

static uint8_t mem[MAXIMUM];
static unsigned envelopes, projected, local_seen;
static CSalvo sent[30];
static CutStatus clock_result = CUT_READY;

static CutStatus clock_release(const Campaign *ctx, uint64_t key, WorldCut *cut) {
    REQUIRE(key >= CS_NPC);
    if (ctx->host)
        *cut = (WorldCut){.frame = 12, .phase = 9, .fields = 5};
    else
        REQUIRE(cut->frame == 12 && cut->phase == 9 && cut->fields == 5);
    return clock_result;
}

static void put(uintptr_t p, unsigned n, uint64_t v) {
    REQUIRE(n <= 8 && p + n < MAXIMUM);
    memcpy(mem + p, &v, n);
}

static void floats(uintptr_t p, const float *v, unsigned n) {
    REQUIRE(p + n * 4 < MAXIMUM);
    memcpy(mem + p, v, n * 4);
}

static bool test_read(uintptr_t p, void *out, size_t n) {
    if (p == 0x10000000 + 0x4e27300 && n == 8) {
        uintptr_t value = REPO;
        memcpy(out, &value, 8);
        return true;
    }
    if (p >= MAXIMUM || n > MAXIMUM - p)
        return false;
    memcpy(out, mem + p, n);
    return true;
}

static TandemIdentity me = {.actor = PC};
static CandidateIdentity remote = {.actor = RC, .handle = 72};
static GuestSeat pin = {.repository = REPO, .local_handle = 71};
static TandemState sample = {.xyz1000 = {100000, 200000, 300000},
                             .candidate_xyz = {101000, 200000, 300000}};

static bool send_frame(uint16_t type, const void *p, size_t n, bool reliable) {
    REQUIRE(envelopes < 30 && type == CP_LAUNCH && reliable && cs_salvo(p, n, false, 13));
    memcpy(sent + envelopes++, p, n);
    return true;
}

static Campaign c = {.image = 0x10000000,
                     .read = test_read,
                     .self = &me,
                     .state = &sample,
                     .guest = &remote,
                     .pin = &pin,
                     .send = send_frame,
                     .release_cut = clock_release,
                     .now = 5000,
                     .epoch = 22,
                     .peer_epoch = 13,
                     .room = 90,
                     .scene = 2010,
                     .host = true,
                     .engine = true,
                     .linked = true,
                     .world = true,
                     .synced = true,
                     .center = {20, 0, -200}};

bool player_linked(void) {
    return true;
}

bool assembly_behavior(const Campaign *ctx, bool other, unsigned side, int32_t behavior) {
    (void)ctx;
    (void)other;
    return (side == 1 && behavior == 110110000) || (side == 3 && behavior == 130210000);
}

static bool pilot_expansion[2];

bool assembly_expansion(const Campaign *ctx, bool other, int32_t behavior) {
    return ctx == &c && pilot_expansion[other]
           && (behavior == 170000010 || behavior == 170000000 || behavior == 170000110
               || behavior == 170000100);
}

uint64_t world_key(const Campaign *ctx, uint64_t id) {
    (void)ctx;
    return id == 77 ? 0x562b : 0;
}

uint64_t world_handle(const Campaign *ctx, uint64_t key) {
    (void)ctx;
    return key == 0x562b ? 77 : UINT64_MAX;
}

uint64_t world_aim_endpoint(const Campaign *ctx, uint64_t id, int32_t p[3]) {
    (void)ctx;
    if (id != 78)
        return 0;
    p[0] = 77000;
    p[1] = 13000;
    p[2] = 180000;
    return 0x97a1;
}

uint64_t world_endpoint_handle(const Campaign *ctx, uint64_t key) {
    (void)ctx;
    return key == 0x97a1 ? 78 : UINT64_MAX;
}

bool world_position(const Campaign *ctx, uint64_t key, int32_t p[3]) {
    (void)ctx;
    if (key != 0x562b)
        return false;
    p[0] = 194000;
    p[1] = 170000;
    p[2] = 120000;
    return true;
}

static int32_t core_fixture;
static unsigned graph_reads;
static enum WEmitter emitter = WE_ORDINARY;

enum WEmitter world_emitter(const Campaign *ctx, uint64_t key, uintptr_t actor, uint64_t owner,
                            const LaunchPermit *p) {
    REQUIRE(ctx == &c && key == 0x562b && actor == NPC && owner == 77 && p);
    ++graph_reads;
    return emitter;
}

bool world_projectile(const Campaign *ctx, uint64_t key, const LaunchPermit *p, uintptr_t *out,
                      uint64_t *handle) {
    (void)ctx;
    *out = NPC;
    *handle = 77;
    return key == 0x562b
           && (p->behavior == 13001 || td_volley(p->behavior)
               || (core_fixture && td_core_action(p->behavior)))
           && p->projectile == 40001010;
}

uint64_t world_launch_revision(void) {
    return 17;
}

void world_trace_aim(const Campaign *ctx, uint64_t subject, uint32_t release, unsigned stage,
                     unsigned kind, uint64_t target) {
    REQUIRE(ctx == &c && subject >= CS_NPC && release && kind <= 5
            && ctx->host == (stage == WA_SOURCE));
    if (stage == WA_LOCAL)
        REQUIRE(kind >= CS_FREE ? target == 0 : target == 71);
    if (stage == WA_CONFLICT)
        REQUIRE(!kind && !target);
}

static LaunchClaim receipt;
static LaunchMembers resident;

void world_note_arrival(const Campaign *ctx, const LaunchClaim *q, const LaunchMembers *members) {
    REQUIRE(ctx == &c && q && members);
    receipt = *q;
    resident = *members;
    projected++;
}

bool world_note_local(const Campaign *ctx, uint64_t key, uint32_t group) {
    (void)ctx;
    (void)key;
    (void)group;
    local_seen++;
    return true;
}

static unsigned pilot_targets;

void world_release_target(const Campaign *ctx, uint64_t key) {
    REQUIRE(ctx == &c && !c.host && key == 0x562b);
    pilot_targets++;
}

static unsigned table(unsigned id, unsigned rows, unsigned stride, unsigned base, unsigned key) {
    unsigned file = REPO + 0x1000 + (id - 0x19) * 0x300, off = 64 + (rows - 1) * 24;
    put(REPO + id * 0x48 + 0x80, 4, 1);
    put(REPO + id * 0x48 + 0x88, 8, file);
    put(file + 0x80, 8, file + 0x100);
    put(file + 0x180, 8, base);
    unsigned bytes = 64 + rows * (24 + stride), index = base + ((bytes + 15) & ~15u);
    put(base - 16, 4, bytes);
    put(base - 12, 4, rows);
    put(base + 10, 2, rows);
    put(base + 0x2d, 2, 0x785);
    for (unsigned i = 0; i < rows; i++) {
        put(index + i * 8, 4, i);
        put(index + i * 8 + 4, 4, i);
    }
    put(index + (rows - 1) * 8, 4, key);
    put(base + off, 4, key);
    put(base + off + 8, 8, bytes - stride);
    return base + bytes - stride;
}

static void group(unsigned id, uint64_t owner, unsigned instance, int missile, bool lock) {
    uintptr_t g = BASE + GROUP_BYTES * id;
    put(g, 8, 0);
    put(g + 0x418, 4, id | 0x44000);
    put(g + 0x434, 1, 1);
    put(g + 0x420, 4, 1);
    put(g + 0x18, 8, instance);
    put(POOL + SHOT_BYTES * (instance & 0x3fff) + 8, 8, instance);
    put(g + 0x490, 8, owner);
    put(g + 0x480, 4, owner == 77 ? 13001 : missile ? 130210000 : 110110000);
    put(g + 0x484, 4, owner == 77 ? 40001010 : missile ? 30210000 : 10110000);
    put(g + 0x488, 4, missile ? 11300 : 10300);
    put(g + 0x49c, 4, UINT32_MAX);
    put(g + 0x4a4, 4, UINT32_MAX);
    put(g + 0x760, 4, 2);
    put(g + 0x764, 1, 1);
    put(g + 0x76a, 1, 1);
    put(g + 0xaa8, 1, missile ? 3 : 1);
    put(g + 0xaac, 4, missile ? 3 : 1);
    floats(g + 0xa70, (float[]){.6, 0, .8, 100, 0, 1, 0, 206, -.8, 0, .6, 301}, 12);
    if (lock) {
        put(g + 0x5a0, 1, 2);
        put(g + 0x5a8, 8, owner == 77 ? 71 : 77);
        put(g + 0x600, 4, 50);
        floats(g + 0x5c0, (float[]){0, 14, 0}, 3);
    } else {
        put(g + 0x5a0, 1, 4);
        put(g + 0x610, 4, 2010);
        floats(g + 0x604, (float[]){1154, 343, 25}, 3);
    }
}

#include "tests/pilot/arrivals.inc"
#include "tests/pilot/ordnance_fixture.inc"
#include "tests/pilot/impact_fixture.inc"
#include "tests/pilot/volley.inc"
#include "tests/pilot/effect_owner.inc"
#include "tests/pilot/pilot_core.inc"
#endif
