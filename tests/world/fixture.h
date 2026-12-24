#ifndef TANDEM_TEST_WORLD_FIXTURE_H
#define TANDEM_TEST_WORLD_FIXTURE_H
/* Synthetic actors, game callbacks, and clocks. No game installation required. */
#define WORLD_TEST 1

/* Stock expectations belong to the fixture, not the gameplay code. */
enum { OPENER_MAP = 0x01010a00, OPENER_SLOTS = 102 };

enum { W_ICE = 3230, W_REDGUNS = 7930, W_END_EFFECT = 12 };

#include "world/world.c"
#include <stdio.h>
#define CHECK(x)                                                  \
    do {                                                          \
        if (!(x)) {                                               \
            fprintf(stderr, "world_test:%d: %s\n", __LINE__, #x); \
            exit(1);                                              \
        }                                                         \
    } while (0)
#define IMAGE UINT64_C(0x140000000)

enum {
    START = 0x100000,
    MGR = START,
    DIR = START + 0x10000,
    LOOK = DIR + 0x2000,
    BLOCK = LOOK + 0x2000,
    SEAT = BLOCK + 0x2000,
    PILOT = START + 0x20000,
    PARTNER = START + 0x30000,
    NPC = START + 0x40000,
    MOD = START + 0x50000,
    CTRL = MOD + 0x2000,
    CMD = MOD + 0x3000,
    POLICY = MOD + 0x4000,
    BODY = MOD + 0x5000,
    AGENT = MOD + 0x6000,
    TARGET = MOD + 0x9000,
    DATA = START + 0x60000,
    DMG = DATA + 0x2000,
    TERMS = DATA + 0x4000,
    LOGIC = DATA + 0x5000,
    PARAM = DATA + 0x6000,
    WEAPON = DATA + 0x7000,
    HIT = DATA + 0xb000,
    SETTINGS = DATA + 0xc000,
    ACT = START + 0x70000,
    GRAPH = START + 0x80000,
    BOOK = START + 0xa0000,
    EXTRA = START + 0xc0000,
    BULLETS = START + 0xd0000,
    GROUPS = START + 0xd1000,
    PROJECTILES = START + 0xe0000,
    SHIELD = START + 0xf0000,
    SESSION = SHIELD + 0x1000,
    EFFECTS = SESSION + 0x1000,
    STATUS = EFFECTS + 0x1000
};

enum { H0 = 0x10000000, H1 = 0x10000001, HA = 0x10200000 };

enum { ROOM = EXTRA + 0x9000, FLOW = ROOM + 0x1000, TEAMS = ROOM + 0x3000, SEATS = ROOM + 0x3400 };

static uint8_t arena[0x100000];
static uint64_t missing;
static unsigned count, protected_calls, forwarded, claims, heal_calls, body_calls, part_calls;
static unsigned pos_calls, q_calls, turn_calls, death_calls, gauge_calls, wake_calls, hook_count,
    limb_calls;
static bool recover, defeat;
static bool allied;
static uint32_t test_subject;
static int32_t test_marker;
static int32_t natural_bonus;
static int32_t hp(void);
static WPacket emitted[32];
static uint16_t kind[32];
static size_t length[32];

static bool get(uintptr_t p, void *dst, size_t n) {
    if (missing >= p && missing - p < n)
        return false;
    uintptr_t x;
    if (n == 16 && p >= IMAGE) {
        for (unsigned j = 0; j < W_COUNT(w_tune_checks); j++)
            if (p == IMAGE + w_tune_checks[j].rva) {
                uint64_t v[2] = {w_tune_checks[j].a, w_tune_checks[j].b};
                memcpy(dst, v, n);
                return true;
            }
        static const uint64_t witnesses[][3] = {
            {W_FRIEND, IMAGE + 0x38400a8, IMAGE + 0x38400b0},
            {0x38400a8, IMAGE + 0x993050, IMAGE + 0x993060},
            {0x993050, 0x42b60f0574c08445ULL, 0xccc30142b60fc302ULL},
            {0x993060, 0x42b60f0574c08445ULL, 0xf2ccc302b60fc302ULL}};
        for (unsigned j = 0; j < W_COUNT(witnesses); j++)
            if (p == IMAGE + witnesses[j][0]) {
                memcpy(dst, witnesses[j] + 1, n);
                return true;
            }
    }
    for (unsigned i = 0; i < W_COUNT(w_cross_seat); i++)
        if (p == IMAGE + w_cross_seat[i] && n == 8) {
            memcpy(dst, w_test_rules + i, n);
            return true;
        }
    if (p == IMAGE + AC6_CHARS_RVA)
        x = MGR;
    else if (p == IMAGE + AC6_SESSION_RVA)
        x = SESSION;
    else if (p == IMAGE + AC6_WORLD_RVA)
        x = ROOM;
    else if (p == IMAGE + AC6_FLOW_RVA)
        x = FLOW;
    else if (p == IMAGE + 0x4e0f740)
        x = ROOM;
    else if (p == IMAGE + 0x4e14790)
        x = START + 0x90000;
    else if (p == IMAGE + 0x4e09630)
        x = START + 0x9b000;
    else if (p == IMAGE + 0x4e131c0)
        x = GRAPH + 0xb000;
    else if (p == IMAGE + 0x4e146f8)
        x = START + 0x98000;
    else if (p == IMAGE + AC6_BULLET_RVA)
        x = BULLETS;
    else if (p == IMAGE + 0x4e25d60 || p == IMAGE + 0x4e27300)
        x = SETTINGS;
    else {
        if (p < START || p - START >= sizeof(arena) || n > sizeof(arena) - (p - START))
            return false;
        memcpy(dst, arena + (p - START), n);
        return true;
    }
    if (n != sizeof(x))
        return false;
    memcpy(dst, &x, n);
    return true;
}

static void put(uintptr_t p, const void *src, size_t n) {
    CHECK(p >= START && p - START < sizeof(arena) && n <= sizeof(arena) - (p - START));
    memcpy(arena + (p - START), src, n);
}

static void u8(uintptr_t p, uint8_t x) {
    put(p, &x, 1);
}

static void u16(uintptr_t p, uint16_t x) {
    put(p, &x, 2);
}

static void i32(uintptr_t p, int32_t x) {
    put(p, &x, 4);
}

static void u64(uintptr_t p, uint64_t x) {
    put(p, &x, 8);
}

static void f32(uintptr_t p, float x) {
    put(p, &x, 4);
}

static bool w_test_exchange(uintptr_t addr, float before, float after) {
    float found;
    if (!get(addr, &found, 4) || memcmp(&found, &before, 4))
        return false;
    f32(addr, after);
    return true;
}

static uint8_t fitted[5];

bool assembly_attack_levels(const Campaign *c, uint8_t levels[5]) {
    CHECK(c->host);
    memcpy(levels, fitted, sizeof(fitted));
    return true;
}

static int32_t integer(uintptr_t p) {
    int32_t x;
    CHECK(get(p, &x, 4));
    return x;
}

static int32_t hp(void) {
    return integer(DATA + 0x278);
}

static void module(uintptr_t p, uint32_t tag, uintptr_t actor) {
    u64(p, IMAGE + tag);
    u64(p + 8, actor);
}

static void ap_set(uintptr_t data, int32_t hp, uint8_t choice) {
    CHECK(data == DATA && !choice);
    if (integer(DATA + 0x384) & 4)
        hp = hp < integer(DATA + 0x2c4) ? integer(DATA + 0x2c4) : hp;
    i32(DATA + 0x278, hp);
    heal_calls++;
}

static void set_floor(uintptr_t actor, int32_t value) {
    CHECK(actor == NPC
          && (value == hp() || value == -1 || value == 0
              || (test_subject && (value == 1 || value == 2))));
    i32(DATA + 0x2c4, value > 0 ? value : 0);
    u8(DATA + 0x384, (integer(DATA + 0x384) & ~12) | (value >= 0 ? 4 : 0));
    protected_calls++;
}

static void react(uintptr_t actor) {
    CHECK(actor == NPC && hp() == 0);
    u8(actor + 0x366, 1);
    death_calls++;
}

static void translate(uintptr_t body, const float *p) {
    CHECK(body == BODY && p[3] == 1.f && !((uintptr_t)p & 15));
    put(body + 0x60, p, 16);
    pos_calls++;
}

static void rotate(uintptr_t body, const float *q) {
    CHECK(body == BODY && !((uintptr_t)q & 15));
    put(body + 0x50, q, 16);
    q_calls++;
}

static void action(uintptr_t a, uint32_t row, const float *p) {
    CHECK(a == ACT && row == 3 && *p == 0.25f);
    i32(ACT + 0x30, (int)row);
    body_calls++;
}

static void part(uintptr_t a, uint32_t row, int32_t m) {
    CHECK(a == ACT && row == 4 && (m == 0 || m == 5 || m == 45));
    i32(a + 0x2700 + 0x1340 * m, (int)row);
    if (m)
        limb_calls++;
    else
        part_calls++;
}

static void attention(uintptr_t system, uint64_t handle) {
    CHECK(system == TARGET && handle == H1);
    turn_calls++;
}

static void wake(uintptr_t actor, const void *src) {
    uint16_t flag;
    memcpy(&flag, (const uint8_t *)src + 4, 2);
    CHECK(actor == NPC);
    u8(SEAT + 10, (flag & 1) << 1);
    wake_calls++;
}

static uintptr_t settings(uintptr_t root, uint32_t n) {
    CHECK(root == SETTINGS && n == 3);
    return root;
}

static uint8_t encode(void *src, uint8_t incremental, void *wire, uint64_t bound, uint32_t *used) {
    CHECK(incremental == 0 && bound == 136);
    float residual;
    WSpan q;
    memcpy(&q, (uint8_t *)src + 0xd0, sizeof(q));
    memcpy(&residual, (uint8_t *)src + 0x12c, 4);
    CHECK(q.end >= q.first && q.limit >= q.end);
    uint32_t sum = (uint32_t)residual;
    for (uintptr_t p = q.first; p < q.end; p += 8) {
        WTerm t;
        memcpy(&t, (void *)p, 8);
        CHECK(t.force > 0 && t.remaining <= 3.01f);
        sum += (uint32_t)t.force;
    }
    memset(wire, 0, 8);
    memcpy(wire, &sum, 4);
    *used = 8;
    return 1;
}

static void decode(uintptr_t d, const void *wire, uint64_t size) {
    CHECK(size == 8 && (d == DMG || d == EXTRA + 0x4000));
    put(d + 0x130, wire, 4);
    gauge_calls++;
}

static int32_t role(uintptr_t a) {
    return a == NPC       ? (integer(NPC) == (int32_t)(IMAGE + AC6_PLAYER_TYPE) ? 3 : 5)
           : a == PARTNER ? 2
                          : 1;
}

static void capacity(uintptr_t d, int32_t top) {
    CHECK(d == DATA && top > 0);
    i32(d + 0x27c, top);
    if (hp() > top)
        i32(d + 0x278, top);
}

static uint8_t enemies(uintptr_t pilot, uintptr_t actor) {
    if ((pilot == PILOT && actor == PARTNER) || (pilot == PARTNER && actor == PILOT)) {
        const uint8_t flags[] = {1, 0, 0};
        return w_enabled && w_relationship(&w_conditional, flags, 0);
    }
    CHECK(pilot == PILOT && actor == NPC);
    return !allied;
}

static int32_t standard(uintptr_t actor) {
    (void)actor;
    return natural_bonus;
}

static WDefinition *limits(WDefinition *out, uint32_t key) {
    *out = (WDefinition){.definition = key, .record = PARAM + 0x1000};
    return out;
}

static void ordinary(uintptr_t d, uintptr_t a, uintptr_t hit) {
    (void)a;
    CHECK(hit == HIT);
    if (d == DMG && a == PILOT && integer(DATA + 0x384) & 4)
        ap_set(DATA, 0, 0);
    if (defeat && d == DMG && a == PILOT) {
        i32(DATA + 0x278, 0);
        u8(NPC + 0x366, 1);
    }
    forwarded++;
}

static void genuine(uintptr_t d, uintptr_t a, uintptr_t hit, uint8_t mode, uint32_t special) {
    CHECK(d == DMG && a == PARTNER && hit == HIT && !mode && !special);
    /* An independent engine double supplies the control observation. */
    i32(DATA + 0x278, hp() - 16);
    claims++;
}

static unsigned reaction_calls;

static void reaction(uintptr_t d, uint8_t lock) {
    CHECK(d == DMG && lock <= 1);
    if (lock && !((integer(DMG + 0x1c0) & 255)))
        i32(DMG + 0x1c4, integer(DMG + 0x1c4) + 1);
    u8(DMG + 0x135, lock);
    u8(DMG + 0x1ad, lock);
    u8(DMG + 0x1c0, lock);
    if (lock)
        u64(DMG + 0xd8, TERMS);
    else {
        i32(DMG + 0x128, 0);
        f32(DMG + 0x12c, 0);
        i32(DMG + 0x130, 0);
    }
    ++reaction_calls;
}

bool campaign_slot(uintptr_t image, uint32_t v, uint32_t code, void *ours, bool install) {
    CHECK(image == IMAGE && ours);
    CHECK(
        (v == W_DAMAGE + 0x38 && code == 0x86fa60) || (v == W_AC_DAMAGE + 0x38 && code == 0x8889c0)
        || (v == ENEMY_TYPE + 0x470 && code == 0x9481e0)
        || (v == AC6_PLAYER_TYPE + 0x470 && code == 0xb684d0)
        || (v == ENEMY_TYPE + 0x460 && code == 0x947190)
        || (v == AC6_PLAYER_TYPE + 0x460 && code == 0xb65710) || (v == WB_SLOT && code == WB_SCORE)
        || (v == WV_SLOT && code == WV_TEST) || (v == W_COM + 0x50 && code == WD_TICK)
        || (v == W_COM + 0x188 && code == WD_TARGET) || (v == W_COM + 0x190 && code == WD_SPEED));
    if (install)
        hook_count++;
    else {
        CHECK(hook_count);
        hook_count--;
    }
    return true;
}

bool recovery_contact(uintptr_t d, uintptr_t a, uintptr_t hit) {
    (void)d;
    (void)a;
    (void)hit;
    return recover;
}

static bool produce(uint16_t t, const void *data, size_t n, bool reliable) {
    CHECK(count < W_COUNT(emitted) && n <= 1000
          && ((t == W_EDGE || t == W_LIMBS || t == W_PHASE || t == W_TOTALS || t == W_OBJECTIVE)
              == reliable));
    kind[count] = t;
    length[count] = n;
    memcpy(emitted + count, data, n);
    count++;
    return true;
}

static WEngine mock = {ap_set,
                       react,
                       set_floor,
                       attention,
                       translate,
                       rotate,
                       action,
                       part,
                       wake,
                       encode,
                       decode,
                       settings,
                       {ordinary, ordinary},
                       genuine,
                       role,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       capacity,
                       enemies,
                       {standard, standard},
                       limits,
                       reaction,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL,
                       NULL};
static TandemState game;
static TandemIdentity self;
static CandidateIdentity guest;
static Campaign ctx;
static uint64_t opener;

static void pilot(uintptr_t a, uint64_t id, uintptr_t slot, uintptr_t modules) {
    u64(a, IMAGE + AC6_PLAYER_TYPE);
    u64(a + 8, id);
    u64(slot, a);
    u64(a + 0x10, slot);
    u64(a + 0x320, modules);
    u64(modules, modules + 0x2000);
    module(modules + 0x2000, VITAL_TYPE, a);
    i32(modules + 0x2278, 8000);
    i32(modules + 0x227c, 8080);
    i32(modules + 0x2280, 8080);
    uintptr_t d = modules + 0x4000;
    u64(modules + 0xa0, d);
    module(d, W_AC_DAMAGE, a);
    u64(d + 0xc8, TERMS);
    u64(d + 0xe8, TERMS);
}

static void graph(bool torso, int32_t row) {
    unsigned base = torso ? 256 : 96;
    uintptr_t obj = torso ? ACT : ACT + 0x2700, view = GRAPH + (torso ? 0 : 0x5000),
              head = view + 0x200, table = head + 0x200;
    i32(obj + (torso ? 0x30 : 0), row);
    i32(obj + (torso ? 0x34 : 4), -1);
    u64(obj + (torso ? 0x88 : 0x18), view);
    u64(view + (torso ? 8 : 0), head);
    i32(view + (torso ? 16 : 8), 0x3000c);
    u64(view + (torso ? 24 : 16), table);
    i32(head, (int)base);
    i32(head + 4, 8);
    for (unsigned i = 0; i < 8; i++)
        i32(table + base + 160 * i, (int)(i + 1));
    if (torso)
        f32(obj + 0x1c4, .25f);
    else
        i32(obj + 0x170, 2);
}

static void label(const char *text) {
    for (unsigned i = 0; i <= 10; i++)
        u16(DATA + 0x1000 + 2 * i, (uint16_t)text[i]);
    for (unsigned i = 0; i < 5; i++)
        u16(DATA + 0x1b8 + 2 * i, (uint16_t)text[i]);
    u64(DATA + 0x358, DATA + 0x1000);
    u64(DATA + 0x368, 10);
    u64(DATA + 0x370, 63);
    u64(DATA + 0x240, DATA + 0x1b8);
    u64(DATA + 0x250, 5);
    u64(DATA + 0x258, 63);
}

static uintptr_t fixture_seat;

static void initialize(bool host) {
    memset(arena, 0, sizeof(arena));
    w_clear_service();
    w_cancel();
    memset(&w_run, 0, sizeof(w_run));
    missing = 0;
    game = (TandemState){.positioned = true, .mission = 2010};
    self = (TandemIdentity){.actor = PILOT, .manager = MGR, .mission = 2010};
    guest = (CandidateIdentity){.actor = PARTNER, .handle = H1};
    ctx = (Campaign){.image = IMAGE,
                     .read = get,
                     .state = &game,
                     .self = &self,
                     .guest = &guest,
                     .host = host,
                     .engine = true,
                     .world = true,
                     .synced = true,
                     .linked = true,
                     .room = 21,
                     .epoch = host ? 1 : 2,
                     .peer_epoch = host ? 2 : 1,
                     .mission = 2010,
                     .peer_mission = 2010,
                     .now = 100,
                     .scene = host ? 8 : 9,
                     .peer_scene = host ? 9 : 8,
                     .send = produce};
    ctx.center[0] = host ? 20.f : 2.f;
    w_test_time = ctx.now;
    pilot(PILOT, H0, DIR + 0x500, BOOK);
    pilot(PARTNER, H1, DIR + 0x510, EXTRA);
    u64(MGR + 0xa5a0, PILOT);
    i32(MGR + 0xa558, 1);
    u64(MGR + 0xa568, DIR);
    u64(MGR + 0xa570, DIR + 24);
    u64(MGR + 0xa588, LOOK);
    u64(MGR + 0xa590, LOOK + 8);
    u64(DIR, BLOCK + 0x78);
    u64(LOOK, BLOCK + 0x78);
    u64(BLOCK, IMAGE + BATTLE_BLOCK_TYPE);
    i32(BLOCK + 0x10, OPENER_MAP);
    u64(BLOCK + 0x78, IMAGE + AC6_PLAYER_BUCKET_TYPE);
    i32(BLOCK + 0x88, w_maps[w_map(OPENER_MAP)].count);
    u64(BLOCK + 0x90, SEAT);
    i32(BLOCK + 0xd0, 1);
    u64(BLOCK + 0xd8, DIR + 0x600);
    u64(DIR + 0x600, DIR + 0x700);
    u64(DIR + 0x7b0, DIR + 0x800);
    u64(DIR + 0x7b8, DIR + 0x8a0);
    u64(NPC, IMAGE + ENEMY_TYPE);
    u64(NPC + 8, HA);
    u64(NPC + 0x10, SEAT);
    u64(SEAT, NPC);
    u8(SEAT + 8, 4);
    u8(SEAT + 9, 4);
    u64(NPC + 0x80, CTRL);
    u64(CTRL, IMAGE + W_CAI);
    u64(CTRL + 0x10, NPC);
    u64(CTRL + 0x58, CMD);
    u64(CTRL + 0xc8, POLICY);
    u64(POLICY, IMAGE + W_POLICY);
    i32(NPC + 0x90, 5);
    i32(NPC + 0x8c, 3000);
    u64(NPC + 0x320, MOD);
    u64(NPC + 0x4700, CMD);
    u64(NPC + 0x3d0, CMD);
    u64(CMD, IMAGE + W_COM);
    u64(CMD + 0x170, NPC);
    u64(NPC + 0x4718, PARAM);
    u64(PARAM + 8, PARAM + 0x100);
    i32(PARAM + 0x110, 3000);
    i32(NPC + 0x4720, 30001021);
    u64(CMD + 0x1a0, AGENT);
    u64(AGENT + 0x2328, TARGET);
    u64(AGENT + 0x2340, AGENT);
    u64(CMD + 0x1d0, IMAGE + WB_ACTOR);
    u64(CMD + 0x1d8, UINT64_MAX);
    u64(AGENT + 0x2348, H0);
    u64(TARGET, IMAGE + 0x37accc0);
    u64(TARGET + 8, AGENT + 0x2310);
    u64(MOD, DATA);
    module(DATA, VITAL_TYPE, NPC);
    label("c3000_0000");
    i32(DATA + 0x84, OPENER_MAP);
    i32(DATA + 0x278, host ? 90 : 102);
    i32(DATA + 0x27c, 102);
    i32(DATA + 0x280, 102);
    u64(MOD + 8, LOGIC);
    module(LOGIC, W_LOGIC, NPC);
    u64(MOD + 0x28, ACT);
    module(ACT, W_ACTION, NPC);
    u64(MOD + 0x68, BODY);
    module(BODY, AC6_PHYSICS_TYPE, NPC);
    u64(MOD + 0x138, WEAPON);
    module(WEAPON, W_WEAPON, NPC);
    u64(MOD + 0x88, MOD + 0xb000);
    u64(MOD + 0x140, MOD + 0xc000);
    u64(MOD + 0xb010, MOD + 0xb200);
    f32(BODY + 0x5c, host ? .8f : 1.f);
    f32(BODY + 0x54, host ? .6f : 0);
    f32(BODY + 0x60, host ? 50.f : 30.f);
    f32(BODY + 0x6c, 1.f);
    u64(MOD + 0xa0, DMG);
    module(DMG, W_DAMAGE, NPC);
    u64(DMG + 0x230, UINT64_MAX);
    u64(DMG + 0xc8, TERMS);
    u64(DMG + 0xe8, TERMS);
    u64(DMG + 0xd0, TERMS);
    u64(DMG + 0xd8, TERMS + 8);
    u64(DMG + 0xe0, TERMS + 64);
    i32(TERMS, 66);
    f32(TERMS + 4, .52f);
    i32(DMG + 0x128, 66);
    f32(DMG + 0x12c, 24.f);
    i32(DMG + 0x130, 90);
    f32(SETTINGS + 0x198, 3.f);
    graph(true, host ? 3 : 1);
    graph(false, host ? 4 : 1);
    /* Place the synthetic body at its authored label, not necessarily
       position zero. This test prepares memory; the real binder still
       has to agree on key, map, local seat, handle and all modules. */
    const WMap *start = w_maps + w_map(OPENER_MAP);
    unsigned local = 0;
    while (local < start->count
           && w_origins[start->first + local].label != w_tag(8, OPENER_MAP, 30000000, 0))
        ++local;
    CHECK(local < start->count);
    fixture_seat = SEAT + local * 16;
    if (local) {
        u64(SEAT, 0);
        u64(NPC + 0x10, fixture_seat);
        u64(fixture_seat, NPC);
        u8(fixture_seat + 8, 4);
        u8(fixture_seat + 9, 4);
    }
#if TD_GAMEPLAY == 2
    /* Inferno replaces this body but retains the original placement label. */
    i32(NPC + 0x8c, 3020);
    i32(NPC + 0x4720, 30200600);
    i32(PARAM, 30200600);
    u16(DATA + 0x1b8 + 6, '2');
    opener = w_key(OPENER_MAP, local, 30000000, 30200600);
#else
    opener = w_key(OPENER_MAP, local, 30000000, 30001021);
#endif
    CHECK(opener == w_slots[start->first + local]);
    world_tick(&ctx);
    CHECK(ws.units == 1 && ws.count == 1 && world_handle(&ctx, opener) == HA);
    CHECK(host ? world_key(&ctx, HA) == (opener ^ ((uint64_t)w_track(ws.active[0])->life << 32))
               : !world_key(&ctx, HA));
}

static void step(uint64_t t) {
    ctx.now = t;
    w_test_time = t;
    world_tick(&ctx);
}

#include "tests/world/fixture/wire.inc"

#endif
