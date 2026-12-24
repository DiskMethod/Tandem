#ifndef TANDEM_TEST_DAMAGE_FIXTURE_H
#define TANDEM_TEST_DAMAGE_FIXTURE_H
/* Run both roles through the production, serialized life coordinator.
   All game calls below have private typed fixture implementations. */
#include "pilot/combat/damage.c"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(test)                                            \
    do {                                                       \
        if (!(test)) {                                         \
            fprintf(stderr, "life:%d: %s\n", __LINE__, #test); \
            exit(1);                                           \
        }                                                      \
    } while (0)

enum {
    BASE = 0x10000000,
    HOME = 0x10000,
    WING = 0x20000,
    WORLD = 0x30000,
    CHARS = 0x32000,
    SESSION = 0x40000,
    CONTACT = 0x41000,
    ENEMY = 0x42000,
    TARGET = 0x43100,
    MODULE = 0x5000,
    DATA = 0x5400,
    DAMAGE = 0x5900,
    CTRL = 0x6000
};

enum { SIM_MANAGER = 0x44800, SIM_POOL = 0x46000, SIM_ROUND = SIM_POOL + SHOT_BYTES };

static uint8_t mem[0x50000];
static unsigned joined, prices, readbacks;

void launch_price(const Campaign *ctx, const LaunchImpact *hit, unsigned id) {
    CHECK(ctx->image == BASE && id && hit->manager == SIM_MANAGER && hit->pool == SIM_POOL
          && hit->behavior == 170000010 && hit->bullet == 40001010 && hit->key == 0x10001
          && hit->group == 0x4001 && hit->owner == 103);
    ++joined;
}

static unsigned ms = 1000, hits, floors, normal, idle, clears, revives, gauges, events;
static bool protection, authorized;
static unsigned direct_calls;
static CBeacon last;
static TandemIdentity me = {.actor = HOME, .manager = CHARS, .world = WORLD};
static CandidateIdentity wing = {
    .actor = WING,
    .handle = 102,
    .controller = {.control = WING + CTRL, .local_effective = HOME + CTRL}};
static GuestSeat pin = {.local_handle = 101, .session = SESSION};
static TandemState scene;

static bool rd(uintptr_t p, void *out, size_t n) {
    if (p >= BASE && n == 8) {
        uintptr_t v = p == BASE + AC6_SESSION_RVA  ? SESSION
                      : p == BASE + AC6_WORLD_RVA  ? WORLD
                      : p == BASE + AC6_CHARS_RVA  ? CHARS
                      : p == BASE + AC6_BULLET_RVA ? SIM_MANAGER
                                                   : 0;
        if (!v)
            return false;
        memcpy(out, &v, 8);
        return true;
    }
    if (p >= sizeof(mem) || n > sizeof(mem) - p)
        return false;
    memcpy(out, mem + p, n);
    return true;
}

static void put(uintptr_t p, unsigned n, uint64_t v) {
    CHECK(n <= 8 && p + n < sizeof(mem));
    memcpy(mem + p, &v, n);
}

static uint32_t word(uintptr_t p) {
    uint32_t x;
    CHECK(rd(p, &x, 4));
    return x;
}

static uintptr_t actor(uintptr_t p) {
    uintptr_t x;
    CHECK(rd(p + 8, &x, 8));
    return x;
}

static void init(uintptr_t p, bool partner) {
    put(p, 8, BASE + AC6_PLAYER_TYPE);
    put(p + 8, 8, partner ? 102 : 101);
    put(p + 0x320, 8, p + MODULE);
    put(p + MODULE, 8, p + DATA);
    put(p + MODULE + 0xa0, 8, p + DAMAGE);
    put(p + 0x4710, 8, p + CTRL);
    put(p + CTRL, 8, BASE + (partner ? AC6_NETWORK_CONTROLLER : 0x37e0688));
    put(p + CTRL + 0x170, 8, p);
    put(p + DATA, 8, BASE + VITAL_TYPE);
    put(p + DATA + 8, 8, p);
    put(p + DAMAGE, 8, BASE + 0x3816528);
    put(p + DAMAGE + 8, 8, p);
    put(p + DATA + 0x278, 4, 9000);
    put(p + DATA + 0x27c, 4, 9000);
    put(p + DATA + 0x280, 4, 9000);
}

static void test_hit(uintptr_t p, uintptr_t source, uintptr_t result) {
    CHECK(source == ENEMY && result == CONTACT);
    uintptr_t d = actor(p) + DATA;
    CHECK(mem[d + 0x384] == 4 && word(d + 0x2c4) == 1);
    int32_t hp = (int32_t)word(d + 0x278) - (int32_t)word(CONTACT + 0x248);
    put(d + 0x278, 4, hp > 0 ? hp : 1);
    ++hits;
}

bool world_rival(uintptr_t damage, uintptr_t source) {
    return authorized && damage == HOME + DAMAGE && source == WING;
}

static void test_direct(uintptr_t victim, uintptr_t source, uintptr_t contact, uint8_t flags,
                        uint32_t extra) {
    CHECK(!flags && extra == (mem[CONTACT + 0x184] == 1 ? 2u : 0u) && source == WING
          && victim == HOME + DAMAGE);
    ++direct_calls;
    test_hit(victim, ENEMY, contact);
}

static void test_floor(uintptr_t p, int n) {
    CHECK(p == WING || p == HOME);
    CHECK(n == 1 || n == -1);
    if (n == 1) {
        CHECK(!mem[p + DATA + 0x384]);
        floors++;
    } else {
        CHECK(mem[p + DATA + 0x384] == 4);
        floors--;
    }
    mem[p + DATA + 0x384] = (uint8_t)(n < 0 ? 0 : 4);
    put(p + DATA + 0x2c4, 4, n < 0 ? 0 : 1);
}

static unsigned settled_calls;
static bool decline_loss;

static void test_ap(uintptr_t data, int32_t v, uint8_t flag) {
    CHECK(data == HOME + DATA || data == WING + DATA);
    if (!v) {
        CHECK(!flag && data == HOME + DATA && word(data + 0x278) == 1);
        ++settled_calls;
        if (!decline_loss)
            put(data + 0x278, 4, 0);
        return;
    }
    CHECK(!flag && v > 0 && v <= 9000);
    if (data == HOME + DATA)
        ++revives;
    put(data + 0x278, 4, (uint32_t)v);
}

static void test_normal(uintptr_t ctrl, float dt) {
    CHECK(ctrl == HOME + CTRL && dt > 0);
    ++normal;
}

static void test_idle(uintptr_t ctrl, float dt) {
    CHECK(ctrl == HOME + CTRL && dt > 0);
    ++idle;
}

static void test_clear(uintptr_t ctrl) {
    CHECK(ctrl == HOME + CTRL);
    ++clears;
}

uint64_t campaign_millis(void) {
    return ms;
}

bool campaign_slot(uintptr_t i, uint32_t loc, uint32_t m, void *hook, bool arm) {
    (void)i;
    (void)loc;
    (void)m;
    (void)hook;
    (void)arm;
    return false;
}

bool assembly_protected(uintptr_t image, TandemRead read, uintptr_t a) {
    CHECK(image == BASE && read == rd && (a == WING || a == HOME));
    return protection;
}

bool player_linked(void) {
    return true;
}

bool cockpit_editing(void) {
    return false;
}

bool world_impact(const Campaign *c, bool g, WingImpact *out) {
    (void)c;
    (void)g;
    out->maximum = 9000;
    return true;
}

bool world_valid_impact(const WingImpact *p) {
    return p->maximum == 9000;
}

bool world_restore_impact(const Campaign *c, const WingImpact *p) {
    CHECK(c->guest == &wing && p->maximum == 9000);
    gauges++;
    return true;
}

static bool send_frame(uint16_t type, const void *data, size_t n, bool reliable) {
    (void)reliable;
    if (type == CP_RECOVERY) {
        CHECK(n == sizeof(last));
        memcpy(&last, data, n);
        CHECK(cr_valid(&last));
        events++;
    } else
        CHECK(type == CP_VITALS && n == sizeof(CImpulse));
    return true;
}

static unsigned guard_notices, guard_route, ap_zeros, fall_edges;
static unsigned losses_seen, loss_before, loss_request;

static void event(const char *name, int64_t a, int64_t b, int64_t d) {
    CHECK(*name);
    if (!strcmp(name, "pilot.contact-ap")) {
        CHECK(a > 0 && b > 0 && d > 0);
        ++prices;
    } else if (!strcmp(name, "pilot.contact-end")) {
        CHECK(a > 0 && b >= 0 && d >= 0);
        ++readbacks;
    } else if (!strcmp(name, "pilot.down-route")) {
        CHECK(a > 0 && b >= 1 && b <= 5 && d > 0);
        guard_notices++;
        guard_route = (unsigned)b;
    } else if (!strcmp(name, "pilot.lethal-ap")) {
        CHECK(a > 0 && b >= a && d > 0 && b <= 2147483648LL);
        ++losses_seen;
        loss_before = (unsigned)a;
        loss_request = (unsigned)b;
    } else if (!strcmp(name, "pilot.zero-sample")) {
        CHECK(a > 0 && b >= 0 && b <= 600 && d > 0);
        ap_zeros++;
    } else if (!strcmp(name, "pilot.fall-edge")) {
        CHECK(a == 9000 && b == 16 && d == 2120);
        fall_edges++;
    }
}

static void notice(const char *text, unsigned n) {
    CHECK(text && *text && n);
}

static Campaign c = {.image = BASE,
                     .read = rd,
                     .self = &me,
                     .guest = &wing,
                     .pin = &pin,
                     .state = &scene,
                     .room = 52,
                     .epoch = 20,
                     .peer_epoch = 87,
                     .mission = 2010,
                     .peer_mission = 2010,
                     .linked = true,
                     .engine = true,
                     .world = true,
                     .synced = true,
                     .send = send_frame,
                     .report = event,
                     .notice = notice};

static void frame(unsigned delta) {
    ms += delta;
    c.now = ms;
    CPose p = {.q = {0, 0, 0, 32767},
               .clock = ms,
               .hp = c.peer_down ? 1 : 7300,
               .capacity = 9000,
               .flags = CP_HERE | CP_VISITOR | (c.peer_down ? CP_DOWN : 0)};
    recovery_peer(&p, ms);
    recovery_tick(&c);
    recovery_evidence(&c);
}

static uint16_t team_checkpoint;
static bool spectator;

uint16_t story_recovery(const Campaign *q) {
    return q == &c ? team_checkpoint : 0;
}

bool story_spectator_witness(const Campaign *q) {
    return q == &c && spectator;
}

bool recovery_landing(const Campaign *q, uint32_t attempt, uint16_t marker, uint64_t since) {
    CHECK(q == &c && attempt && c.down);
    return marker && marker == team_checkpoint && since && c.now >= since + CR_STABLE;
}

static uint8_t stock_valid = 1;

static uint8_t stock_target(uintptr_t obj) {
    CHECK(obj == TARGET);
    return stock_valid;
}

static uint8_t target(uint64_t handle) {
    put(TARGET, 8, BASE + AI_CHR);
    put(TARGET + 8, 8, handle);
    return available_target(TARGET);
}

static void damage(int loss, bool ok) {
    put(CONTACT + 0x248, 4, (uint32_t)loss);
    CHECK(recovery_contact(HOME + DAMAGE, ENEMY, CONTACT) == ok);
    CHECK(floors == 0);
}

/* The other game may change cell or generation before the first engine
   step after a lethal hit. Exercise the actual callbacks while the wing
   seat is missing. No live peer evidence may be synthesized. */
static inline void solo_lease_test(void) {
    for (unsigned role = 0; role < 2; role++) {
        c.host = !!role;
        c.friendly_fire = c.duel = false;
        c.linked = c.world = c.synced = true;
        c.mission = c.peer_mission = 2010;
        ++c.room;
        ++c.epoch;
        ++c.peer_epoch;
        init(HOME, false);
        init(WING, true);
        c.guest = &wing;
        c.pin = &pin;
        team_checkpoint = 0;
        frame(15);
        frame(16);
        CHECK(!c.down);
        damage(9000, true);
        if (!role)
            put(HOME + DATA + 0x278, 4, 4900); /* supply before the next engine step */
        unsigned prior = normal, parked = idle, previous = revives, hit = hits, sent = events;
        if (role)
            frame(16); /* opposite order: the KO is already recorded */
        c.guest = NULL;
        c.pin = NULL;
        c.synced = false;
        ++c.peer_epoch;
        for (unsigned j = 0; j < 100; j++) {
            c.linked = j < 10 || j > 80;
            c.now = ms += 150;
            recovery_tick(&c);
            CHECK(c.down && life.attempt == 1 && !life.confirmed_at);
            controls(HOME + CTRL, .016f);
            CHECK(!target(101) && target(102) && normal == prior && idle == ++parked);
            damage(800, true);
            CHECK(hits == hit && revives == previous);
            CHECK(!recovery_contact(WING + DAMAGE, ENEMY, CONTACT));
        }
        CHECK(events == sent + role && !life.last_notice && !life.last_seen);
        /* The local body changing, or a non-idle session, revokes the
           lease even when the old engine addresses are still readable. */
        put(HOME + 8, 8, 104);
        c.now = ms += 20;
        recovery_tick(&c);
        CHECK(!lease_open() && target(101));
        put(HOME + 8, 8, 101);
        put(SESSION + 8, 4, 1);
        c.now = ms += 20;
        recovery_tick(&c);
        CHECK(!lease_open() && target(101));
        put(SESSION + 8, 4, 0);
        c.now = ms += 20;
        recovery_tick(&c);
        CHECK(!target(101));
        c.guest = &wing;
        c.pin = &pin;
        c.synced = true;
        frame(15);
        frame(16);
        CHECK(c.down && last.down && last.attempt == 1);
        CBeacon echo = {
            .version = CR_VERSION, .epoch = c.peer_epoch, .to = c.epoch, .observed = last.attempt};
        team_checkpoint = 910;
        for (unsigned j = 0; j < 14; j++) {
            c.now = ms += 75;
            c.peer_down = false; /* renderer still playing a pre-KO pose */
            CPose p = {.q = {0, 0, 0, 32767},
                       .clock = ms,
                       .hp = 1,
                       .capacity = 9000,
                       .flags = CP_HERE | CP_VISITOR
                                | (j < 3   ? CP_DOWN
                                   : j < 8 ? CP_PAUSED
                                           : 0)};
            ++echo.seq;
            CHECK(recovery_receive(&c, CP_RECOVERY, &echo, sizeof echo));
            recovery_peer(&p, ms);
            recovery_tick(&c);
            if (j < 3)
                CHECK(c.peer_down && !target(102));
            if (j < 13)
                CHECK(c.down && revives == previous);
        }
        CHECK(!c.down && revives == previous + 1 && target(101));
        CHECK(word(HOME + DATA + 0x278) == (role ? 3000u : 4900u)); /* never confiscate earned AP */
        damage(5000, true);
        frame(16);
        CHECK(c.down);
        c.room = 0;
        c.linked = false;
        frame(16);
        CHECK(!recovery_down() && !lease_open());
    }
    puts("PASS KO lease: both roles, peer-first reload, 15s separated, outage, no stale wing, 1 AP "
         "survivor, fresh CP and leave");
}

static inline void delayed_pose_test(void) {
    c.room = 500;
    c.peer_down = false;
    c.linked = c.synced = c.world = true;
    ++c.epoch;
    ++c.peer_epoch;
    init(HOME, false);
    init(WING, true);
    frame(1);
    frame(16);
    CBeacon ko = {.version = CR_VERSION,
                  .seq = 51,
                  .epoch = c.peer_epoch,
                  .to = c.epoch,
                  .attempt = 1,
                  .down = 1};
    CHECK(recovery_receive(&c, CP_RECOVERY, &ko, sizeof ko));
    unsigned before = hits;
    for (unsigned i = 0; i < 8; i++) {
        c.peer_down = false;
        frame(32); /* no KO in the pose interpolator yet */
        CHECK(c.peer_down && !target(102) && target(101));
        CHECK(recovery_contact(WING + DAMAGE, ENEMY, CONTACT) && hits == before);
    }
    ko.down = 0;
    --ko.seq;
    CHECK(recovery_receive(&c, CP_RECOVERY, &ko, sizeof ko));
    c.peer_down = false;
    frame(16);
    CHECK(!target(102));
    ko.seq += 2;
    CHECK(recovery_receive(&c, CP_RECOVERY, &ko, sizeof ko));
    c.peer_down = false;
    frame(16);
    CHECK(!c.peer_down && target(102));
    puts("PASS owner KO exclusion before delayed render pose; stale alive sample rejected, fresh "
         "witness released");
}

static inline void last_survivor_test(void) {
    for (unsigned role = 0; role < 2; role++) {
        c.host = !!role;
        c.linked = c.synced = true;
        c.peer_down = c.down = false;
        c.guest = &wing;
        c.pin = &pin;
        ++c.epoch;
        ++c.peer_epoch;
        init(HOME, false);
        init(WING, true);
        frame(10);
        frame(15);
        CHECK(lease_open() && !c.down);
        c.scene = 0x32000000;
        c.peer_scene = 0x0a000000;
        c.synced = false;
        c.now = ms += 620;
        recovery_tick(&c);
        CHECK(!lease_open()); /* a separated live partner is not a KO witness */
        spectator = true;
        c.now = ms += 620;
        recovery_tick(&c);
        CHECK(lease_open() && target(101) && !target(102) && !c.down);
        c.linked = false;
        c.now = ms += 30;
        recovery_tick(&c);
        CHECK(!lease_open()); /* a lost link cannot grant the survivor's KO path */
        c.linked = true;
        c.guest = NULL;
        c.pin = NULL;
        unsigned sent = events, old = revives;
        for (unsigned j = 0; j < 48; j++) {
            c.now = ms += 95;
            recovery_tick(&c);
            CHECK(lease_open() && target(101) && target(102) && !c.down);
        }
        damage(17000, true);
        c.now = ms += 16;
        recovery_tick(&c);
        CHECK(c.down && recovery_down() && !target(101) && target(102));
        CHECK(life.attempt == 1 && !life.confirmed_at && sent == events && old == revives);
        spectator = false;
    }
    puts("PASS separated survivor: KO after crossing with a downed wing, no stale guest, award or "
         "lost-link authorization");
}

#include "tests/pilot/debit.inc"
#include "tests/pilot/impact.inc"
#include "tests/pilot/replica.inc"

static inline void loss_test(void) {
    c.report = event;
    c.notice = notice;
    c.mission = c.peer_mission = 3011;
    c.world = c.engine = c.linked = true;
    c.duel = c.friendly_fire = protection = spectator = false;
    team_checkpoint = 0;
    for (unsigned mode = 0; mode < 8; mode++) {
        c.guest = &wing;
        c.pin = &pin;
        c.host = (mode & 1) != 0;
        c.down = c.peer_down = false;
        c.synced = true;
        decline_loss = (mode & 2) != 0;
        ++c.room;
        ++c.epoch;
        ++c.peer_epoch;
        init(HOME, false);
        init(WING, true);
        put(CHARS + 0xa5a0, 8, HOME);
        mem[CONTACT + 0x288] = mem[HOME + 0x366] = mem[SESSION + 8] = mem[HOME + DATA + 0x384] = 0;
        frame(12);
        frame(16);
        damage(8999, true);
        frame(16);
        CHECK(!c.down && !recovery_settle(&c, true));
        damage(1, true);
        frame(16);
        CHECK(c.down && !recovery_settle(&c, true));
        c.peer_down = true;
        frame(16);
        if (mode & 4) {
            c.guest = NULL;
            c.pin = NULL;
            c.synced = false;
            c.peer_down = false;
            frame(16);
        }
        CHECK(recovery_settle(&c, false) == 1 && settled_calls == mode);
        mem[HOME + DATA + 0x384] = 4;
        CHECK(!recovery_settle(&c, true));
        mem[HOME + DATA + 0x384] = 0;
        protection = true;
        CHECK(!recovery_settle(&c, true));
        protection = false;
        put(HOME + DATA + 0x278, 4, 3500);
        CHECK(!recovery_settle(&c, true));
        put(HOME + DATA + 0x278, 4, 1);
        ++c.epoch;
        CHECK(!recovery_settle(&c, true));
        --c.epoch;
        put(HOME + 8, 8, 151);
        CHECK(!recovery_settle(&c, true));
        put(HOME + 8, 8, 101);
        mem[SESSION + 8] = 1;
        CHECK(!recovery_settle(&c, true));
        mem[SESSION + 8] = 0;
        c.engine = false;
        CHECK(!recovery_settle(&c, true));
        c.engine = true;
        CHECK(recovery_settle(&c, true) == (decline_loss ? -1 : 1));
        CHECK(!recovery_settle(&c, true) && settled_calls == mode + 1);
        CHECK(word(HOME + DATA + 0x278) == (unsigned)decline_loss
              && word(WING + DATA + 0x278) == 1);
    }
    puts("PASS local defeat: owner only, zero once, role swap, separate cells, stock veto, real KO "
         "vs 1 AP, refreshed actor and session");
    for (unsigned mode = 0; mode < 8; mode++) {
        unsigned before = settled_calls;
        c.guest = &wing;
        c.pin = &pin;
        c.host = (mode & 1) != 0;
        c.down = c.peer_down = false;
        c.synced = true;
        decline_loss = (mode & 2) != 0;
        ++c.room;
        ++c.epoch;
        ++c.peer_epoch;
        init(HOME, false);
        init(WING, true);
        put(CHARS + 0xa5a0, 8, HOME);
        frame(16);
        frame(16);
        CHECK(!c.held_life && c.owner_ap == PILOT_POSITIVE);
        damage(8999, true);
        frame(16);
        CHECK(!c.down && !recovery_finish_down(&c, stamp));
        damage(1, true);
        frame(16);
        uint64_t held = c.held_life;
        CHECK(held && c.down && held == stamp && !recovery_settle(&c, true));
        if (mode & 4) {
            c.guest = NULL;
            c.pin = NULL;
            c.synced = false;
            frame(16);
        }
        CHECK(!recovery_finish_down(&c, 0) && !recovery_finish_down(&c, held + 1));
        ++c.held_life;
        CHECK(!recovery_finish_down(&c, held));
        --c.held_life;
        c.engine = false;
        CHECK(!recovery_finish_down(&c, held));
        c.engine = true;
        ++c.peer_epoch;
        CHECK(!recovery_finish_down(&c, held));
        --c.peer_epoch;
        mem[HOME + DATA + 0x384] = 4;
        CHECK(!recovery_finish_down(&c, held));
        mem[HOME + DATA + 0x384] = 0;
        protection = true;
        CHECK(!recovery_finish_down(&c, held));
        protection = false;
        put(HOME + DATA + 0x278, 4, 2);
        CHECK(!recovery_finish_down(&c, held));
        put(HOME + DATA + 0x278, 4, 1);
        mem[SESSION + 8] = 1;
        CHECK(!recovery_finish_down(&c, held));
        mem[SESSION + 8] = 0;
        CHECK(settled_calls == before && recovery_finish_down(&c, held) == (decline_loss ? -1 : 1));
        CHECK(!recovery_finish_down(&c, held) && settled_calls == before + 1 && !c.peer_down);
        CHECK(word(HOME + DATA + 0x278) == (unsigned)decline_loss
              && word(WING + DATA + 0x278) == 7300);
    }
    puts("PASS spectator defeat: 8 real retained debits, 80 ownership/policy/age vetoes, no remote "
         "AP");
}

#include "tests/pilot/down_visual.inc"
#endif
