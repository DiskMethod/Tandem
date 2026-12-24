/* Deterministic packet exchange with two independent clocks. */
#include "pilot/combat/lifeline.h"
#include "pilot/movement/graph.h"
#include "pilot/movement/tracking.h"
#include "pilot/weapons/salvo.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x)                                                    \
    do {                                                            \
        if (!(x)) {                                                 \
            fprintf(stderr, "core:%d failure: %s\n", __LINE__, #x); \
            exit(1);                                                \
        }                                                           \
    } while (0)

static TcHead tx(TcFlow *f, int type, unsigned size, bool reliable, uint64_t epoch, uint64_t now) {
    TcHead h;
    CHECK(tc_prepare(f, &h, (uint16_t)type, size, reliable, epoch, 2010, 0x01010000u, now));
    return h;
}

static enum TcResult rx(TcFlow *f, TcHead p, uint64_t now) {
    return tc_take(f, &p, sizeof(p) + p.bytes, now);
}

static void flow(void) {
    TcFlow host = {0}, wing = {0}, other = {0};
    TcHead p;
    CHECK(!tc_open(&host, 0, true, 1000));
    CHECK(tc_open(&host, 0x12443, true, 1000));
    CHECK(tc_open(&wing, 0x55326, false, 87000));
    CHECK(tc_open(&other, 0x42964, false, 400));
    CHECK(!tc_prepare(&wing, &p, CP_POSE, 56, false, 1, 2010, 0x1010000, 88000));
    p = tx(&host, TC_HELLO, 0, false, 1, 1000);
    CHECK(rx(&host, p, 1080) == TC_IGNORE);
    CHECK(rx(&wing, p, 87020) == TC_REFRESH);
    CHECK(rx(&wing, p, 87021) == TC_IGNORE);
    CHECK(!tc_alive(&wing, 87021));
    p = tx(&wing, TC_HELLO, 0, false, 2, 87055);
    CHECK(rx(&host, p, 1120) == TC_CONNECTED);
    CHECK(rx(&other, p, 400) == TC_IGNORE && !other.conflict); /* echoes another proposal */
    TcHead unpaired = p;
    unpaired.echo = 0;
    CHECK(rx(&other, unpaired, 401) == TC_IGNORE && other.conflict);
    CHECK(rx(&wing, unpaired, 87056) == TC_IGNORE && !wing.conflict);
    CHECK(rx(&wing, tx(&host, TC_HELLO, 0, false, 1, 1130), 87160) == TC_CONNECTED);
    CHECK(host.room && host.room == wing.room);
    uint64_t room = wing.room;
    TcHead a = tx(&host, CP_POSE, sizeof(CPose), false, 1, 1180);
    TcHead b = tx(&host, CP_EDGE, 20, true, 1, 1181);
    CHECK(rx(&wing, b, 87190) == TC_CONTENT);
    CHECK(rx(&wing, a, 87200) == TC_CONTENT);
    CHECK(rx(&wing, a, 87220) == TC_IGNORE && wing.last_seen == 87200);
    CHECK(rx(&wing, tx(&host, CP_POSE, sizeof(CPose), false, 2, 1200), 87300) == TC_CONTENT);
    CHECK(wing.generation == 2);
    CHECK(rx(&wing, tx(&host, CP_EDGE, 20, true, 1, 1210), 87301) == TC_IGNORE);
    CHECK(!tc_prepare(&host, &a, CP_POSE, 1001, false, 2, 2010, 0, 1230));
    CHECK(!tc_prepare(&host, &a, CP_EDGE, TC_LIMIT + 1, true, 2, 2010, 0, 1230));
    CHECK(!tc_prepare(&host, &a, TC_HELLO, 100, false, 2, 2010, 0, 1230));
    CHECK(tc_prepare(&host, &a, 17, TC_LIMIT, true, 2, 2010, 0, 1230));
    CHECK(tc_take(&wing, &a, sizeof(a) + 32, 87305) == TC_IGNORE);
    a.sender++;
    CHECK(rx(&wing, a, 87305) == TC_IGNORE);
    a.sender--;
    a.echo++;
    CHECK(rx(&wing, a, 87306) == TC_IGNORE);
    a.echo--;
    a.epoch = 0;
    CHECK(rx(&wing, a, 87306) == TC_IGNORE);
    CHECK(!tc_alive(&host, 2150));
    CHECK(!tc_alive(&wing, 89000));
    CHECK(rx(&wing, tx(&host, TC_HELLO, 0, false, 2, 7400), 93000) == TC_REFRESH);
    CHECK(rx(&host, tx(&wing, TC_HELLO, 0, false, 2, 93008), 7420) == TC_REFRESH);
    CHECK(host.room == room && wing.room == room);
    CHECK(tc_open(&other, 92, true, 80));
    a = tx(&other, TC_HELLO, 0, false, 1, 80);
    CHECK(rx(&wing, a, 93200) == TC_IGNORE);
    CHECK(rx(&wing, a, 99000) == TC_RESET);
    CHECK(!tc_alive(&wing, 99001));
    CHECK(rx(&other, tx(&wing, TC_HELLO, 0, false, 2, 99020), 172) == TC_CONNECTED);
    CHECK(rx(&wing, tx(&other, TC_HELLO, 0, false, 1, 182), 99090) == TC_CONNECTED);
    CHECK(other.room != room && other.room == wing.room);
    CHECK(rx(&wing, tx(&other, TC_LEAVE, 0, true, 1, 184), 99091) == TC_GOODBYE && wing.ended);
    CHECK(!tc_prepare(&wing, &p, CP_POSE, 56, false, 2, 2010, 0, 99099));
    puts("PASS party: mutual intent, two clocks, role conflict, loss, stale and re-keyed runs");
}

static CPose pose(uint32_t seq, int32_t x, double yaw) {
    CPose p = {.xyz = {x, 120450, -67000},
               .flags = CP_HERE | CP_VISITOR,
               .clock = seq,
               .hp = 8000,
               .capacity = 8500,
               .look = {0, 400, -1000}};
    p.q[1] = (int16_t)lround(32767 * sin(yaw * .5));
    p.q[3] = (int16_t)lround(32767 * cos(yaw * .5));
    return p;
}

static void proof(void) {
    CPoseContact p = {0};
    tc_stamp(&p.trail, 10, 440, false);
    cp_answer(&p, 1, 10, false, 87001, 520);
    CHECK(p.data == 440 && p.path == 440 && p.sender == 87001);
    cp_answer(&p, 2, 10, false, 87501, 1030);
    CHECK(p.data == 440 && p.sender == 87001);
    tc_stamp(&p.trail, 11, 1180, true);
    cp_answer(&p, 3, 11, false, 87802, 1220);
    CHECK(p.path == 1180 && p.data == 440);
    tc_stamp(&p.trail, 12, 1310, false);
    cp_answer(&p, 4, 12, true, 87902, 1350);
    CHECK(p.path == 1310 && p.data == 440);
    cp_answer(&p, 3, 12, false, 87903, 1351); /* reordered */
    CHECK(p.data == 440);
    tc_stamp(&p.trail, 12 + TC_RECEIPTS, 1400, false);
    cp_answer(&p, 5, 12, false, 87960, 1430); /* reused ring index */
    cp_answer(&p, 6, 13, false, 87962, 1440); /* unsent */
    CHECK(p.data == 440 && p.path == 1310);
    cp_answer(&p, 7, 12 + TC_RECEIPTS, false, 87982, 1460);
    CHECK(p.data == 1400 && p.sender == 87982);
    TcFlow f = {.peer_time = 87982, .peer_seen = 1460};
    CHECK(tc_age(&f, 87982, 1460) == 0 && tc_age(&f, 87782, 1470) == 210);
    CHECK(tc_age(&f, 87782, 1471) == 211 && tc_age(&f, 87990, 1460) == 0);
    f.peer_time = UINT64_MAX;
    CHECK(tc_age(&f, 999, 1500) == UINT32_MAX);
    CHECK(tc_age(&f, UINT64_MAX - 2, UINT64_MAX) == UINT32_MAX);
    puts("PASS receipt: skewed clocks, queued packets, repeated and missing echoes, wake-only "
         "probes.");
}

static void reacquire(void) {
    float origin[3] = {0};
    unsigned cases = 0;
    for (int dir = -1; dir <= 1; dir += 2)
        for (unsigned axis = 0; axis < 3; axis++)
            for (unsigned warp = 0; warp < 2; warp++)
                for (unsigned gap = 231; gap <= 450; gap++) {
                    CTrack t = {0};
                    CPlayback held, next, arrived;
                    CPose a = pose(1, 1000, 0), b = pose(2, 1000, .75);
                    a.vel[axis] = b.vel[axis] = (int16_t)(dir * 2000);
                    b.xyz[axis] += dir * (warp ? 333000 : 200 * (int)gap);
                    CHECK(cp_append(&t, &a, 8, 7, 2000, 6000));
                    CHECK(cp_play(&t, 6000 + gap - 1, origin, &held));
                    CHECK(cp_append(&t, &b, 8, 7, 2000 + gap, 6000 + gap));
                    CHECK(cp_play(&t, 6000 + gap, origin, &next));
                    CHECK(next.at >= held.at && next.xyz[axis] == held.xyz[axis]
                          && !next.velocity[axis]);
                    CHECK(cp_play(&t, 6000 + gap + cp_buffer(&t), origin, &arrived));
                    CHECK(fabs(arrived.xyz[axis] - b.xyz[axis] * .001) < .001);
                    t.queue += 24;
                    CHECK(cp_play(&t, 6000 + gap + cp_buffer(&t) - 15, origin, &next)
                          && next.at == arrived.at);
                    cases++;
                }
    CHECK(cases == 2640);
    puts("PASS reacquisition: 2640 long gaps and warps, both directions and all axes, no rewind or "
         "renewed stale velocity.");
}

static void track(void) {
    CTrack t = {0};
    CPlayback view;
    float center[3] = {1, 2, 3};
    CPose a = pose(1, 10000, 3.12), b = pose(2, 30000, -3.12);
    CHECK(cp_append(&t, &a, 11, 1, 1020, 79000));
    CHECK(cp_append(&t, &b, 11, 1, 1040, 79020));
    CHECK(!cp_append(&t, &a, 11, 1, 1020, 79025));
    CHECK(cp_play(&t, 79058, center, &view));
    CHECK(fabs(view.yaw) > 3.13 && fabs(view.xyz[0] - 21.) < .02
          && fabs(view.look[1] - 162.45) < .02);
    CHECK(!cp_play(&t, 79471, center, &view));
    for (unsigned ms = 400; ms < 950; ms++) {
        CTrack test = t;
        bool age = ms > 450 && ms < 760;
        CHECK(cp_label_gap(&test, 79020 + ms, 0) == age);
        CHECK(!cp_label_gap(&test, 79020 + ms, 1));
        CHECK(cp_play(&test, 79020 + ms, center, &view) == (ms <= 450));
        test.v[1].pose.flags |= CP_PAUSED;
        CHECK(!cp_label_gap(&test, 79020 + ms, 0));
        test.v[1].pose.flags = CP_HERE | CP_DOWN;
        CHECK(!cp_label_gap(&test, 79020 + ms, 0));
        test.v[1].pose.flags = CP_HERE | CP_REPLAY;
        CHECK(cp_label_gap(&test, 79020 + ms, 1) == age);
        test.v[1].pose.hp = 1;
        CHECK(!cp_label_gap(&test, 79020 + ms, 1));
    }
    puts("Pilot labels: 550 clock boundaries; no gameplay extended past 450 ms.");
    CHECK(cp_append(&t, &a, 11, 2, 1020, 80000));
    CHECK(t.n == 1 && t.epoch == 2);
    float dst[3] = {1280, 512, -1536};
    CHECK(cp_play(&t, 80016, dst, &view) && fabs(view.xyz[0] - 1290) < .001);
    b.q[0] = 30000;
    CHECK(!cp_valid(&b));
    b = pose(2, 0, 0);
    b.flags |= CP_DOWN;
    CHECK(!cp_valid(&b));
    b.hp = 1;
    CHECK(cp_valid(&b));
    b.vel[0] = 23000;
    CHECK(!cp_valid(&b));
    /* Explicit long displacement, out-of-order delivery, rebase and a
       complete gap. Neither a pass nor boost can latch a dead zone. */
    unsigned frames = 0, recovered = 0;
    for (unsigned hz = 30; hz <= 120; hz *= 2) {
        t = (CTrack){0};
        uint64_t last = 0;
        for (unsigned sec = 0; sec < 22 * hz; sec++) {
            uint64_t stamp = 1000 + sec * 1000 / hz,
                     arrival = 590000 + stamp + 17 + (sec * 31) % 33;
            if (sec % 5 == 0 || (sec > 5 * hz && sec < 6 * hz))
                continue;
            if (arrival <= last)
                arrival = last + 1;
            last = arrival;
            int x = (int)(sec * 240000 / hz) - 750000;
            if (sec > 10 * hz)
                x += 580000;
            CPose p = pose(1 + sec, x, sec * .04);
            p.vel[0] = 2400;
            CHECK(cp_append(&t, &p, 47, 81, stamp, arrival));
            CHECK(cp_play(&t, arrival, dst, &view));
            CHECK(isfinite(view.xyz[0]) && isfinite(view.yaw));
            if (sec > 11 * hz && fabs(view.xyz[0] - dst[0] - x * .001) < 60)
                ++recovered;
            ++frames;
        }
        CHECK(cp_play(&t, last + 230, dst, &view));
        CHECK(fabs(view.xyz[0] - dst[0] - t.v[t.n - 1].pose.xyz[0] * .001 - 7.2) < .01);
        CHECK(fabs(view.velocity[0]) < .01);
        double held = view.xyz[0];
        CHECK(cp_play(&t, last + 440, dst, &view));
        CHECK(fabs(view.xyz[0] - held) < .001 && !cp_play(&t, last + 451, dst, &view));
    }
    CHECK(frames > 3300 && recovered > 1710);
    printf("PASS movement: %u accepted frames at 30/60/120 Hz, 20%% loss, long boost, gap and "
           "rebase\n",
           frames);
}

static void cadence(void) {
    float center[] = {0, 0, 0};
    unsigned short_wait = 0;
    for (unsigned slow = 0; slow < 2; slow++) {
        CTrack track = {0};
        CPlayback v;
        uint64_t at = 0, last = 0;
        for (unsigned n = 0; n < 1500; n++) {
            uint64_t sent = 1000 + n * 1000 / 60;
            bool loss = slow && n > 420 && n < 1000;
            if (loss && n % 6 == 0)
                continue;
            uint64_t now = sent + 460000 + 3 + (loss ? (n * 23) % 44 : (n * 7) % 5);
            if (now < last)
                now = last;
            CPose p = pose(1 + n, (int32_t)(sent * 180), 0.);
            p.vel[0] = 1800;
            CHECK(cp_append(&track, &p, 3, 4, sent, now) && cp_play(&track, now, center, &v));
            CHECK(v.at >= at && cp_buffer(&track) >= 21 && cp_buffer(&track) <= 155);
            if (n == 400)
                short_wait = cp_buffer(&track);
            if (n == 925 && slow)
                CHECK(cp_buffer(&track) > short_wait + 19);
            at = v.at;
            last = now;
        }
        CHECK(cp_buffer(&track) < 36 && short_wait < 36);
        float x = -1;
        for (unsigned n = 0; n < 381; n++) {
            CHECK(cp_play(&track, last + n, center, &v));
            CHECK(v.xyz[0] >= x - .001
                  && v.xyz[0] < track.v[track.n - 1].pose.xyz[0] * .001 + 12.01);
            x = v.xyz[0];
        }
        track.v[track.n - 1].pose.flags |= CP_STILL;
        CHECK(cp_play(&track, last + 280, center, &v) && fabs(v.velocity[0]) < .01
              && fabs(v.xyz[0] - track.v[track.n - 1].pose.xyz[0] * .001) < .01);
    }
    MotionClock clock = {0};
    int32_t local[] = {0, 0, 0};
    CHECK(!motion_running(&clock, 5000, 1, 4, local));
    CHECK(motion_running(&clock, 5008, 2, 4, local));
    CHECK(!motion_running(&clock, 5300, 2, 4, local));
    CHECK(motion_running(&clock, 5310, 2, 6, local));
    for (unsigned n = 0; n < 2000; n++)
        CHECK(!motion_running(&clock, 6000 + n * 16, 2, 6, local));
    local[1] = 400;
    CHECK(motion_running(&clock, 39020, 2, 6, local));
    printf("PASS pacing: %u ms at synthetic 60Hz, jitter/loss growth and recovery, no clock rewind "
           "or false idle recovery\n",
           short_wait);
}

static void pursuit(void) {
    TrackingWatch w = {0};
    uint64_t now = 5000;
    uint32_t seq = 50;
    int32_t actual[3] = {0}, goal[3] = {0};
    /* Sustained rush, vertical ascent, packet gaps and a cell shift. The
       visible AC can be dozens of units behind while moving normally. */
    for (unsigned i = 0; i < 280; i++) {
        now += 20;
        if (i == 110) {
            actual[2] -= 4096000;
            goal[2] -= 4096000;
        }
        unsigned axis = i < 140 ? 0 : 1;
        actual[axis] += 5700;
        goal[axis] = actual[axis] + 86000;
        CHECK(!tracking_stuck(&w, now, now - 15, ++seq, actual, goal));
    }
    for (unsigned i = 0; i < 120; i++) {
        now += 20;
        CHECK(!tracking_stuck(&w, now, now - 350, seq, actual, goal));
    }
    /* Repeated worker polls on one pose do not establish a stall. */
    for (unsigned i = 0; i < 130; i++) {
        now += 20;
        CHECK(!tracking_stuck(&w, now, now, seq, actual, goal));
    }
    unsigned recoveries = 0;
    for (unsigned i = 0; i < 250; i++) {
        now += 20;
        if (tracking_stuck(&w, now, now - 5, ++seq, actual, goal)) {
            CHECK(i >= 92 && i < 110);
            ++recoveries;
        }
    }
    CHECK(recoveries == 1);
    now += 21000;
    for (unsigned i = 0; i < 170; i++) {
        now += 20;
        if (i == 79)
            memcpy(actual, goal, sizeof(actual));
        CHECK(!tracking_stuck(&w, now, now - 5, ++seq, actual, goal));
    }
    puts("PASS pursuit: boost, vertical flight, origin shift, stale link, repeated sample, "
         "stranded seat and catch-up");
}

static void rescue(void) {
    Campaign a = {.now = 5000, .peer_down = true}, b = {.now = 5000, .down = true};
    CLife survivor = {.last_notice = 5000, .remote = {.down = 1, .attempt = 5}};
    CLife disabled = {
        .last_seen = 5000, .last_notice = 5000, .down = true, .attempt = 5, .latest = {.hp = 10}};
    CBeacon signal = {
        .version = CR_VERSION, .seq = 4, .epoch = 15, .to = 7, .observed = cr_seen(&survivor, &a)};
    CHECK(cr_valid(&signal) && signal.observed == 5);
    signal.down = 1;
    CHECK(!cr_valid(&signal));
    signal.down = 0;
    signal.reserved = 1;
    CHECK(!cr_valid(&signal));
    signal.reserved = 0;
    disabled.remote = signal;
    for (unsigned j = 0; j < 100; j++) {
        b.now += 100;
        disabled.last_seen = disabled.last_notice = b.now;
        CHECK(!cr_checkpoint(&disabled, &b, 0));
    }
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    b.now += CR_STABLE;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    disabled.last_seen = b.now;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    disabled.last_notice = b.now;
    CHECK(cr_checkpoint(&disabled, &b, 910));
    b.now += CR_LIVE;
    disabled.last_seen = disabled.last_notice = b.now;
    CHECK(!cr_checkpoint(&disabled, &b, 910)); /* a stalled engine doesn't earn a revive */
    b.peer_down = true;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    b.peer_down = false;
    disabled.remote.observed = 4;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    disabled.remote = signal;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    b.now += CR_LIVE;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    disabled.last_seen = disabled.last_notice = b.now;
    CHECK(!cr_checkpoint(&disabled, &b, 910));
    b.now += CR_STABLE;
    CHECK(!cr_checkpoint(&disabled, &b, 911));
    disabled.latest.flags = CP_DOWN;
    CHECK(!cr_checkpoint(&disabled, &b, 911));
    puts("PASS recovery: new checkpoint only, no proximity revival, fresh living witness, changed "
         "marker and team wipe");
}

static void ordnance(void) {
    CShot s = {.actor = CS_PILOT,
               .serial = 21,
               .series = 6,
               .behavior = 130210000,
               .dummy = 11302,
               .hand = 3,
               .slot = 3,
               .port = 2,
               .node = 2,
               .match = cs_tag(130210000, 30210000),
               .target_kind = 4,
               .bone = -1,
               .flags = CS_WEAPON | CS_AIM,
               .origin = {127456, 9512, -360000},
               .muzzle = {1000, 6300, 2300},
               .aim = {-400000, 480000, -815000},
               .inherit = {400, -50, 5}};
    const float basis[] = {.6f, 0, .8f, 0, 0, 1, 0, 0, -.8f, 0, .6f, 1};
    CHECK(cs_axes(&s, basis) && cs_valid(&s));
    CTransform a, b;
    CHECK(cs_transform(&s, (float[]){10, 20, 30}, &a)
          && cs_transform(&s, (float[]){1290, 532, -1506}, &b));
    CHECK(fabs(a.point[1] - 500) < .01 && fabs(b.matrix[11] - a.matrix[11] + 1536) < .02);
    CHECK(fabs(a.matrix[2] - .8) < .001 && fabs(a.velocity[0] - 40) < .001);
    CSalvo packet = {.version = CS_VERSION, .to = 7, .count = 1, .v = {s}};
    CHECK(cs_salvo(&packet, cs_bytes(1), true, 7));
    CHECK(!cs_salvo(&packet, cs_bytes(1) - 1, true, 7));
    CHECK(!cs_salvo(&packet, cs_bytes(1), true, 8));
    packet.v[0].actor = 0xb376ab78;
    CHECK(!cs_salvo(&packet, cs_bytes(1), false, 7));
    packet.v[0].cut.frame = 42;
    CHECK(!cs_salvo(&packet, cs_bytes(1), true, 7));
    CHECK(cs_salvo(&packet, cs_bytes(1), false, 7));
    packet.v[0].cut.phase = 43;
    CHECK(!cs_salvo(&packet, cs_bytes(1), false, 7));
    packet.v[0].phase_fields = 1;
    CHECK(cs_salvo(&packet, cs_bytes(1), false, 7));
    packet.v[0].phase_fields = 16;
    CHECK(!cs_salvo(&packet, cs_bytes(1), false, 7));
    packet.v[0].cut.phase = 0;
    packet.v[0].phase_fields = 1;
    CHECK(!cs_salvo(&packet, cs_bytes(1), false, 7));
    s.target = CS_PARTNER;
    s.target_kind = 2;
    CHECK(cs_valid(&s));
    s.target = CS_PILOT;
    CHECK(!cs_valid(&s));
    s.target = CS_PARTNER;
    s.muzzle[0] = INT32_MIN;
    CHECK(!cs_valid(&s));
    s.muzzle[0] = 0;
    s.front[1] = 32767;
    CHECK(!cs_valid(&s));
    CPulse p = {.n = 1, .change = {{.label = 4, .ordinal = 1}}};
    CHECK(cg_validate(&p, sizeof(CAction) + 4));
    p.n = 2;
    p.change[1] = p.change[0];
    CHECK(!cg_validate(&p, sizeof(CAction) * 2 + 4));
    p.change[1].group = CG_PART;
    p.change[1].index = 46;
    CHECK(!cg_validate(&p, sizeof(CAction) * 2 + 4));
    bool seen[CG_BANK] = {0};
    unsigned n = 0;
    for (unsigned group = 0; group < 5; group++)
        for (unsigned i = 0; i <= 50; i++)
            for (unsigned j = 0; j < 14; j++) {
                int id = cg_lane(group, i, j);
                if (id < 0)
                    continue;
                CHECK(id < CG_BANK && !seen[id]);
                seen[id] = true;
                ++n;
            }
    CHECK(n == CG_BANK);
    printf(
        "PASS action validation: %u disjoint graph lanes, arbitrary-angle rocket and role checks\n",
        n);
}

static void look_sweep(void) {
    const double pi = 3.141592653589793;
    const float zero[3] = {0};
    unsigned poses = 0;
    for (int k = -12; k <= 12; k++)
        for (unsigned l = 0; l < 3; l++) {
            double angle = pi * k / 12., range = l == 0 ? 20. : l == 1 ? 2900. : 11.;
            CPose a = pose(1, 0, 0), b = pose(2, 4960, angle);
            a.look[0] = a.look[1] = b.look[1] = 0;
            a.look[2] = -200;
            b.look[0] = (int16_t)lround(-10. * range * sin(angle));
            b.look[2] = (int16_t)lround(-10. * range * cos(angle));
            CTrack tr = {0};
            CHECK(cp_append(&tr, &a, 1, 2, 1000, 2100) && cp_append(&tr, &b, 1, 2, 1032, 2132));
            for (unsigned t = 0; t <= 32; t++) {
                CPlayback v;
                CHECK(cp_play(&tr, 2148 + t, zero, &v));
                double x = v.look[0] - v.xyz[0], z = v.look[2] - v.xyz[2];
                CHECK(fabs(hypot(x, z) - (20. + (range - 20.) * t / 32.)) < .1);
                /* At exactly pi the opposite signed quaternions represent
                   the same orientation. With no preceding turn, both
                   encodings should take the same deterministic half turn. */
                double directed = k == -12 ? pi : angle;
                CHECK(fabs(remainder(atan2(-x, -z) - directed * t / 32., 2 * pi)) < .008);
                ++poses;
            }
        }
    CPose a = {.look = {0, 1000, 0}}, b = {.look = {0, -1000, 0}};
    double look[3];
    cp_sight(&a, &b, .5, 0., 0., look);
    CHECK(fabs(look[2] + 100.) < .0001 && fabs(look[1]) < .0001);
    a = (CPose){0};
    cp_sight(&a, &b, 0., 0., 0., look);
    CHECK(look[0] == 0. && look[1] == 6. && look[2] == -100.); /* no future ray before warp */
    printf("PASS D6 look: %u depth transitions and signed turns including poles and opposed rays\n",
           poses);
}

#include "tests/network/packing.inc"
#include <limits.h>
#include "tests/network/outbox.inc"

int main(void) {
    flow();
    packing();
    outbox_suite();
    proof();
    reacquire();
    track();
    cadence();
    pursuit();
    rescue();
    ordnance();
    look_sweep();
    return 0;
}
