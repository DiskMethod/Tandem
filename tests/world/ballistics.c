/* use the real controller clock, shot codec, authority scanner, local
   resolution and queue. The engine's projectile constructor is a fixture.
   Count submissions and matching births separately. */
#define TANDEM_BALLISTIC_TEST
static unsigned ab_fixture_step;
#include "tests/pilot/shots_fixture.h"
#include "tests/pilot/projection.inc"
#include "pilot/weapons/ballistic.h"
static unsigned granted, saved, results, total, delayed;

static void timing_note(const char *name, int64_t a, int64_t b, int64_t d) {
    if (!strcmp(name, "ab.service")) {
        REQUIRE(a && b >= 0 && b < 560 && d >= 0 && d <= 155);
        granted++;
        saved += (unsigned)d;
    }
}

static CTrack start_pair(bool host) {
    c.room = 90;
    c.epoch = 22;
    c.peer_epoch = 13;
    c.scene = 2010;
    cy_attempt();
    new_attempt(host);
    c.report = timing_note;
    c.pin = &pin;
    c.guest = &remote;
    c.synced = true;
    c.linked = true;
    c.world = true;
    c.duel = false;
    c.peer_scene = c.scene;
    c.mission = c.peer_mission = 2010;
    c.pose_sender = 9000;
    c.pose_data = 4961;
    granted = saved = 0;
    remote.handle = 72;
    ab_fixture_step = 0;
    return (CTrack){.room = c.room,
                    .epoch = c.peer_epoch,
                    .n = 4,
                    .received = 4990,
                    .last = 9000,
                    .offset = -4010.,
                    .queue = 32.,
                    .period = 16.7};
}

static CSalvo build_round(bool lock) {
    start_pair(true);
    LaunchView v = {0};
    group(0, 71, 0xc001, 1, lock);
    REQUIRE(launch_read(c.read, MANAGER, BASE, 71, &v));
    CSalvo f = {.version = CS_VERSION, .to = c.epoch, .count = 1};
    REQUIRE(shape(&c, &v, CS_PILOT, 3, f.v));
    REQUIRE(cs_salvo(&f, cs_bytes(1), true, c.epoch));
    REQUIRE(f.v[0].target == (lock ? 0x562b : 0));
    return f;
}

static void clock_cases(void) {
    for (unsigned k = 0; k < 5; k++) {
        CTrack t = start_pair(true);
        if (k == 0)
            t.queue = INFINITY;
        if (k == 1)
            t.offset = NAN;
        if (k == 2)
            t.queue = 1e20;
        if (k == 3)
            c.now = UINT64_MAX - 11;
        ABTime x = ab_times(&c, k == 4 ? NULL : &t, 9010);
        REQUIRE(x.display == x.combat && x.combat == (k == 3 ? UINT64_MAX : 5048));
    }
    for (unsigned k = 0; k < 22; k++) {
        CTrack t = start_pair(true);
        switch (k) {
            case 0:
                c.host = false;
                break;
            case 1:
                c.linked = false;
                break;
            case 2:
                c.synced = false;
                break;
            case 3:
                c.world = false;
                break;
            case 4:
                c.duel = true;
                break;
            case 5:
                c.peer_down = true;
                break;
            case 6:
                c.room++;
                break;
            case 7:
                c.epoch = 0;
                break;
            case 8:
                c.peer_epoch++;
                break;
            case 9:
                c.scene = 0;
                break;
            case 10:
                c.peer_scene++;
                break;
            case 11:
                c.peer_mission++;
                break;
            case 12:
                c.pose_sender = 0;
                break;
            case 13:
                c.pose_data = 4674;
                break;
            case 14:
                t.n = 2;
                break;
            case 15:
                t.received -= 220;
                break;
            case 16:
                t.last = 8500;
                break;
            case 17:
                t.v[3].pose.flags = CP_PAUSED;
                break;
            case 18:
                t.v[3].pose.flags = CP_DOWN;
                break;
            case 19:
                t.queue = 156;
                break;
            case 20:
                c.pose_data = c.now + 1;
                break;
            case 21:
                t.offset += 230;
                break;
        }
        ABTime x = ab_times(&c, &t, 9010);
        REQUIRE(x.combat == x.display
                && x.display == cp_translate(&t, 9010, c.now) + cp_buffer(&t));
    }
}

static void play(CSalvo f, unsigned queue, unsigned skew, unsigned rate, unsigned phase, bool host,
                 bool down) {
    CTrack t = start_pair(host);
    c.down = down;
    t.queue = queue;
    ABTime x = ab_times(&c, &t, 9010 - skew);
    REQUIRE(x.display == 5000 + queue - skew);
    REQUIRE(x.combat == (host && queue > skew ? 5000 : x.display));
    REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), x.display, x.combat));
    REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), x.display, x.combat));
    REQUIRE(state.n == 1);
    uint64_t actual = 0, original = 0;
    for (unsigned j = 0; c.now <= 5290; j++) {
        c.now = 5000 + phase + 1000 * j / rate;
        if (c.now >= x.display && !original)
            original = c.now;
        launch_tick(&c);
        if (calls && !actual) {
            actual = c.now;
            mature(1, 0x4001, 5);
        }
        if (actual && state.book.confirmed && original)
            break;
    }
    if (calls != 1 || state.book.confirmed != 1 || projected != (unsigned)host)
        fprintf(stderr, "counts: %u %u %u / %u %u %u %u %u %u %u host=%d locked=%d\n", calls,
                projected, state.accepted, state.n, state.discarded, state.blocked,
                state.book.confirmed, state.book.invalid, state.book.unseen, state.book.changed,
                host, (int)f.v->target_kind);
    REQUIRE(calls == 1 && state.book.confirmed == 1 && projected == (unsigned)host
            && state.accepted == 1 && !state.n);
    REQUIRE(granted == host && original >= actual);
    if (!host)
        REQUIRE(actual == original && saved == 0);
    else {
        REQUIRE(actual == 5000 + phase && saved == (actual < x.display ? x.display - actual : 0));
        total += (unsigned)(original - actual);
        results++;
        delayed += original > actual;
    }
}

static void refusal(CSalvo f, unsigned k) {
    start_pair(true);
    if (k == 0)
        f.v->target = 0x562c; /* requested lock unavailable */
    if (k == 1)
        f.v->match ^= 1;
    REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), 5048, 5000));
    if (k == 2)
        state.queue[0].revision++;
    if (k == 3)
        remote.handle++;
    if (k == 4)
        put(MANAGER + 0xb9, 1, 1);
    if (k == 5) {
        fail_at = MANAGER + 0x20;
        fails = 1;
    }
    if (k == 6)
        put(PC + 8, 8, 78);
    if (k == 7)
        c.synced = false;
    if (k == 8)
        c.peer_down = true;
    if (k == 9)
        c.scene++;
    launch_tick(&c);
    REQUIRE(!calls && !projected && !granted && !state.substituted);
    if (k == 0 || k == 1 || k == 5)
        REQUIRE(state.n == 1);
    c.now += 48;
    launch_tick(&c);
    if (k == 9)
        c.scene--;
    if (k == 0) {
        REQUIRE(calls == 1 && state.substituted == 1 && !saved);
    } else if (k == 5)
        REQUIRE(calls == 1 && !saved);
    else
        REQUIRE(!calls);
}

static void submissions(CSalvo f) {
    /* Distinguish native work before dispatch from a failed dispatch.
       A failed dispatch can have a side effect even without a receipt. */
    for (unsigned i = NF_SOURCE; i <= NF_PREVIEW; i++) {
        start_pair(true);
        ab_fixture_step = i;
        REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), 5048, 5000));
        launch_tick(&c);
        REQUIRE(calls == 1 && !state.accepted && !granted && !projected && !state.substituted);
        REQUIRE(state.n == (i < NF_REMOTE) && state.blocked == (i >= NF_REMOTE));
        ab_fixture_step = 0;
        c.now += 11;
        launch_tick(&c);
        REQUIRE(calls == 1);
        c.now += 37;
        launch_tick(&c);
        REQUIRE(calls == 1 + (unsigned)(i < NF_REMOTE) && state.accepted == (i < NF_REMOTE)
                && granted == (i < NF_REMOTE) && !saved && !state.n);
    }
    for (unsigned independent = 0; independent < 2; independent++) {
        start_pair(true);
        CSalvo more = f;
        more.v[0].serial++;
        more.v[0].series += independent;
        REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), 5064, 5000));
        ab_fixture_step = NF_OWNER;
        launch_tick(&c);
        REQUIRE(calls == 1 && state.n == 1 && !state.accepted);
        ab_fixture_step = 0;
        c.now = 5011;
        REQUIRE(launch_arrival(&c, CP_LAUNCH, &more, cs_bytes(1), 5032, 5011));
        launch_tick(&c);
        REQUIRE(granted == independent);
        c.now = 5032;
        launch_tick(&c);
        REQUIRE(granted == independent);
        c.now = 5064;
        launch_tick(&c);
        REQUIRE(calls == 3 && !state.n && granted == 2);
        REQUIRE(saved == 21 * independent);
    }
    start_pair(true);
    REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), 5064, 5000));
    fail_at = MANAGER + 0x20;
    fails = 1;
    launch_tick(&c);
    REQUIRE(state.postponed == 1 && !calls && state.n == 1);
    c.now += 11;
    launch_tick(&c);
    REQUIRE(calls == 1 && !state.n && saved == 53);
    start_pair(true);
    /* Give independent members a definitive refusal. No more than
       32 attempts in a turn, no extra credit for falling through. */
    ab_fixture_step = NF_REMOTE;
    for (unsigned i = 0; i < CS_CREDITS + 2; i++) {
        f.v[0].serial = i + 1;
        f.v[0].series = i + 1;
        REQUIRE(launch_arrival(&c, CP_LAUNCH, &f, cs_bytes(1), 5155, 5000));
    }
    REQUIRE(!state.credits && state.n == CS_CREDITS && state.lost == 2);
    for (unsigned i = 0; i < 4; i++) {
        launch_tick(&c);
        REQUIRE(calls == (i == 3 ? CS_CREDITS : (i + 1) * 32) && state.n + calls == CS_CREDITS);
        c.now += 32;
    }
    REQUIRE(!state.n && !state.accepted && !projected && !granted);
}

int main(void) {
    REQUIRE(test_projection() == 0);
    CSalvo free_round = build_round(false), lock = build_round(true);
    clock_cases();
    const unsigned hz[] = {24, 30, 45, 60, 90, 120};
    const unsigned wait[] = {21, 31, 32, 48, 88, 155};
    const unsigned transit[] = {0, 9, 24, 40, 66};
    for (unsigned a = 0; a < 2; a++)
        for (unsigned b = 0; b < 2; b++)
            for (unsigned r = 0; r < 6; r++)
                for (unsigned q = 0; q < 6; q++)
                    for (unsigned j = 0; j < 5; j++)
                        for (unsigned f = 0; f < 1000 / hz[r]; f++) {
                            play(a ? lock : free_round, wait[q], transit[j], hz[r], f, true, b);
                            play(a ? lock : free_round, wait[q], transit[j], hz[r], f, false, b);
                        }
    submissions(lock);
    for (unsigned j = 0; j < 10; j++)
        refusal(lock, j);
    printf("%u timing pairs; avoided a wait in %u; mean %.1f ms saved. No new guest scheduling.\n",
           results, delayed, (double)total / results);
    return 0;
}
