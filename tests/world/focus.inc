/* Local selector, recognition and cache checks. */
enum { B0 = TARGET + 0x1000, B1 = B0 + 0x300, EVAL = B1 + 0x300, AI_OWNER = AGENT + 0x2310 };

static unsigned f_calls, f_nudges;
static float f_normal;
static uint64_t f_expected;
static uintptr_t f_bad, f_revoke;

static float f_stock(uintptr_t object) {
    CHECK(object == B0 + 0x80 || object == B1 + 0x80);
    ++f_calls;
    return f_normal;
}

static bool f_read(uintptr_t at, void *out, size_t len) {
    if (at == f_bad)
        return false;
    if (at == f_revoke) {
        w_bias_drop(ws.active[0]);
        f_revoke = 0;
    }
    if (len == 16)
        for (unsigned j = 0; j < W_COUNT(w_bias_slices); j++)
            if (at == IMAGE + w_bias_slices[j].rva) {
                memcpy(out, &w_bias_slices[j].a, 16);
                return true;
            }
    if (len == 16)
        for (unsigned j = 0; j < W_COUNT(w_react_slices); j++)
            if (at == IMAGE + w_react_slices[j].rva) {
                memcpy(out, &w_react_slices[j].a, 16);
                return true;
            }
    if (len == 8 && at == IMAGE + WV_OWNER + 0x50) {
        uintptr_t pointer = IMAGE + 0x60a9a0;
        memcpy(out, &pointer, 8);
        return true;
    }
    if (len == 8 && (at == IMAGE + WB_SLOT || at == IMAGE + WB_PRIMARY + 8)) {
        uintptr_t pointer = IMAGE + (at == IMAGE + WB_SLOT ? WB_SCORE : 0x610420);
        memcpy(out, &pointer, 8);
        return true;
    }
    return get(at, out, len);
}

static void f_hint(uintptr_t system, uint64_t target) {
    CHECK(system == TARGET && (target == H0 || target == H1));
    ++f_nudges;
    f_expected = target;
    /* A hint deliberately does NOT update the AI cache. */
}

static void f_candidates(uintptr_t delta) {
    u64(EVAL + delta + 0x40, AI_OWNER + delta);
    u64(TARGET + delta + 0x20, B0 + delta);
    for (unsigned i = 0; i < 2; i++) {
        uintptr_t n = (i ? B1 : B0) + delta;
        u64(n, IMAGE + WB_PRIMARY);
        u8(n + 10, 1);
        u64(n + 0x10, i ? 0 : B1 + delta);
        u64(n + 0x18, i ? B0 + delta : 0);
        i32(n + 0x28, 1);
        f32(n + 0x38, i ? .25f : 1.f);
        u8(n + 0x6c, 1);
        u64(n + 0x80, IMAGE + WB_ACTOR);
        u64(n + 0x88, i ? H1 : H0);
        u64(n + 0x210, AI_OWNER + delta);
    }
}

static void f_start(bool host) {
    count = 0;
    f_nudges = 0;
    f_expected = 0;
    f_normal = 0;
    initialize(host);
    f_candidates(0);
}

static float f_score(uintptr_t node, float base) {
    unsigned before = f_calls;
    float ret = w_bias_call(node + 0x80, base, IMAGE + WB_RETURN, EVAL);
    CHECK(f_calls == before + 1);
    return ret;
}

static WPacket f_frame(unsigned serial, unsigned goal, unsigned life) {
    const WTrack *s = w_track(ws.active[0]);
    WLive v;
    WPacket p = {.header = {.source = ctx.peer_epoch,
                            .destination = ctx.epoch,
                            .serial = serial,
                            .scene = ctx.peer_scene,
                            .version = W_VERSION,
                            .count = 1}};
    CHECK(w_live(&ctx, &s->ref, &v) && w_frame(&ctx, ws.active[0], v, p.row));
    p.row[0].lifetime = life;
    p.row[0].focus = goal;
    p.row[0].flags |= W_FOCUS;
    return p;
}

static void f_push(uint64_t now, unsigned serial, unsigned goal, unsigned life) {
    ctx.now = w_test_time = now;
    WPacket p = f_frame(serial, goal, life);
    unsigned calls = f_calls, nudges = f_nudges;
    CHECK(world_receive(&ctx, W_MOTION, &p, sizeof(WHeader) + sizeof(WFrame)));
    CHECK(f_calls == calls && f_nudges == nudges);
}

static void f_confirm(unsigned start, unsigned role) {
    f_push(start, 1, role, 17);
    step(start);
    CHECK(!f_score(B1, 0) && !f_score(B0, 0));
    f_push(start + 30, 2, role, 17);
    step(start + 30);
}

static void f_delays(void) {
    unsigned ages[] = {0, 125, 209, 210, 211, 380, 381, 600, 1600, 2100};
    for (unsigned j = 0; j < W_COUNT(ages); j++) {
        unsigned lag = ages[j];
        f_start(false);
        unsigned moved = pos_calls;
        for (unsigned pass = 0; pass < 2; pass++) {
            uint64_t now = 500 + pass * 40 + lag;
            ctx.now = w_test_time = now;
            WPacket p = f_frame(pass + 1, W_PLAYER, 17);
            p.row[0].health = pass ? 72 : 81;
            p.row[0].point[0] += 23000;
            CHECK(world_receive_aged(&ctx, W_EDGE, &p, sizeof(WHeader) + sizeof(WFrame), lag,
                                     75000 + pass * 40));
            step(now);
        }
        unsigned i = ws.active[0];
        CHECK(hp() == 72 && w_remote(i)->when == ctx.now && w_motion_at(w_remote(i)) == 540);
        CHECK((pos_calls != moved) == (lag <= W_POSE_MS));
        CHECK(!!f_score(B1, .25f) == (lag < W_POSE_MS) && !f_score(B0, .25f));
        CHECK(!!ws.protection[i] == (lag <= W_AUTH_MS));
    }
    f_start(false);
    ctx.now = 1000;
    ctx.pose_data = 800;
    ctx.pose_sender = 90100;
    CHECK(w_intent_age(&ctx, 90100, 0) == 200);
    CHECK(w_intent_age(&ctx, 89900, 0) == 400 && w_intent_age(&ctx, 90200, 0) == 100);
    CHECK(w_intent_age(&ctx, 90440, 10) == 10);
    for (unsigned j = 0; j < 2; j++) {
        uint64_t now = 1000 + 40 * j;
        ctx.now = w_test_time = now;
        WPacket p = f_frame(1 + j, W_PLAYER, 17);
        CHECK(world_receive_aged(&ctx, W_MOTION, &p, sizeof(WHeader) + sizeof(WFrame), 0,
                                 90100 + 40 * j));
        step(now);
    }
    w_test_time = 1040 + 179;
    CHECK(f_score(B1, .25f) > 0);
    ++w_test_time;
    CHECK(f_score(B1, .25f) == 0);
    ctx.pose_data = ctx.pose_sender = 0;
    puts("PASS queue age: delayed AP survives; pose, target and protection keep separate deadlines "
         "across clocks.");
}

static void f_guards(void) {
    f_start(false);
    f_confirm(166, W_PLAYER);
    CHECK(f_expected == H1 && f_nudges == 1 && ws.focus_offers == 1);
    CHECK(!f_score(B0, 0) && f_score(B1, .25f) == WB_MAX - .25f);
    CHECK(f_score(B1, 0) == WB_MAX && !f_score(B1, WB_MAX) && !f_score(B1, 100));
    CHECK(!f_score(B1, NAN) && !f_score(B1, INFINITY) && !f_score(B1, -1.f));
    CHECK(!w_bias_call(B1 + 0x80, .5f, IMAGE + WB_RETURN + 1, EVAL));
    f_normal = 1.5f;
    CHECK(f_score(B1, 0) == 1.5f);
    f_normal = -.5f;
    CHECK(f_score(B1, 2.f) == -.5f);
    f_normal = 0;
    CHECK(!atomic_flag_test_and_set(&w_bias_guard));
    CHECK(!f_score(B1, .25f));
    atomic_flag_clear(&w_bias_guard);

    /* Missing reads, changed identities and script ownership each veto. */
    const uintptr_t absent[] = {
        EVAL + 0x40,    TARGET + 0x30, B0 + 0x10,    B0 + 0x210, B1 + 0x88,   B1 + 0x210,
        SEAT,           NPC + 8,       NPC + 0x366,  NPC + 0xa0, NPC + 0x3d0, CMD + 0x1a0,
        AGENT + 0x2328, DATA + 8,      DATA + 0x278, PILOT + 8,  PARTNER + 8};
    for (unsigned j = 0; j < W_COUNT(absent); j++) {
        missing = absent[j];
        CHECK(!f_score(B1, .25f));
        missing = 0;
    }

    const struct {
        uintptr_t address;
        uint64_t changed;
    } altered[] = {{EVAL + 0x40, AI_OWNER + 16},
                   {TARGET + 0x30, B1},
                   {B1 + 0x10, B0},
                   {B1 + 0x18, 0},
                   {B0, IMAGE + WB_PRIMARY + 0x28},
                   {B1 + 0x80, IMAGE + 0x377daa8},
                   {B1 + 0x210, AI_OWNER - 8},
                   {B0 + 0x88, HA},
                   {B1 + 0x88, H0},
                   {B1 + 0x88, UINT64_C(0x1010000001)},
                   {AGENT + 0x2348, HA},
                   {AGENT + 0x2328, EVAL},
                   {SEAT, PARTNER},
                   {NPC + 8, HA + 1},
                   {CMD + 0x1d0, IMAGE + 0x377daa8},
                   {CMD + 0x1d8, H0},
                   {AGENT + 0x3461, 1},
                   {NPC + 0x3d0, CMD + 8},
                   {CMD + 0x1a0, AGENT + 8},
                   {DATA + 8, PARTNER},
                   {PARTNER + 8, H1 + 1}};

    for (unsigned j = 0; j < W_COUNT(altered); j++) {
        uintptr_t addr = altered[j].address;
        uint64_t saved;
        CHECK(get(addr, &saved, 8));
        u64(addr, altered[j].changed);
        CHECK(!f_score(B1, .25f));
        u64(addr, saved);
    }
    const uintptr_t toggle[] = {B0 + 10,  B1 + 10,   B1 + 0x28,  B1 + 0x6c,    B1 + 0x71,
                                SEAT + 8, SEAT + 10, NPC + 0xa0, PILOT + 0xa0, NPC + 0x366};
    for (unsigned j = 0; j < W_COUNT(toggle); j++) {
        uint8_t saved;
        CHECK(get(toggle[j], &saved, 1));
        u8(toggle[j], saved ^ 1u);
        CHECK(!f_score(B1, .25f));
        u8(toggle[j], saved);
    }
    f32(B0 + 0x38, 101);
    CHECK(!f_score(B1, .25f));
    f32(B0 + 0x38, NAN);
    CHECK(!f_score(B1, .25f));
    f32(B0 + 0x38, 1);
    i32(DATA + 0x278, 0);
    CHECK(!f_score(B1, .25f));
    i32(DATA + 0x278, 102);
    CHECK(f_score(B1, .25f) > 0);
    CHECK(atomic_load(&w_bias.expires) == 100 + W_AUTH_MS);
    w_test_time = 99 + W_AUTH_MS;
    CHECK(f_score(B1, .25f) > 0);
    ++w_test_time;
    CHECK(!f_score(B1, .25f));
    w_bias_prune();
    CHECK(!atomic_load(&w_bias.expires));
    f_start(false);
    f_confirm(160, W_PLAYER);
    CHECK(f_score(B1, .25f) > 0);
    f_revoke = MGR + 0xa5a0;
    CHECK(!f_score(B1, .25f) && !f_revoke);
    puts("bounded ordinary AI contribution. Mismatched seats, missing reads, extra targets, "
         "priority paths, busy lock and expiry stay stock.");
}

static void f_handoff(void) {
    f_start(false);
    f_confirm(166, W_PLAYER);
    CHECK(f_score(B1, .25f) > 0);
    f_push(204, 1, W_PARTNER, 17);
    CHECK(ws.stale == 1 && f_score(B1, .25f) > 0);
    f_push(209, 3, W_PARTNER, 17);
    CHECK(!f_score(B1, .25f) && !f_score(B0, .25f));
    step(209);
    f_push(225, 4, W_PARTNER, 17);
    step(225);
    CHECK(f_score(B0, .25f) > 0 && !f_score(B1, .25f) && ws.focus_matches == 2);
    f_push(245, 5, W_PARTNER, 18);
    CHECK(!f_score(B0, .25f));
    step(245);
    f_push(267, 6, W_PARTNER, 18);
    step(267);
    f_push(299, 7, W_PARTNER, 18);
    step(299);
    CHECK(f_score(B0, .25f) > 0);
    ctx.down = true;
    step(305);
    CHECK(!f_score(B0, .25f));
    f_push(410, 8, W_NO_TARGET, 18);
    step(410);
    CHECK(f_expected == H1 && f_score(B1, .25f) > 0 && ws.redirects);
    ctx.peer_down = true;
    step(418);
    CHECK(!f_score(B1, .25f) && !f_score(B0, .25f));

    f_start(false);
    f_confirm(155, W_PLAYER);
    ctx.engine = false;
    step(187);
    CHECK(!f_score(B1, .25f));
    f_start(false);
    f_confirm(155, W_PLAYER);
    ctx.linked = false;
    step(187);
    CHECK(!f_score(B1, .25f));
    f_start(false);
    f_confirm(155, W_PLAYER);
    w_cancel();
    CHECK(!f_score(B1, .25f));
    f_start(false);
    allied = true;
    f_confirm(165, W_PLAYER);
    allied = false;
    CHECK(!f_nudges && !ws.focus_offers && !f_score(B1, .25f));
    f_start(false);
    u64(CMD + 0x1d8, H0);
    f_confirm(165, W_PLAYER);
    CHECK(!f_nudges && !ws.focus_offers && !f_score(B1, .25f));
    f_start(false);
    u8(AGENT + 0x3461, 1);
    f_confirm(165, W_PLAYER);
    CHECK(!f_nudges && !ws.focus_offers && !f_score(B1, .25f));

    /* Host-side handoff is not claimed on the wire until a fresh AC6
       cache read actually identifies the surviving pilot. */
    f_start(true);
    ctx.down = true;
    step(167);
    WFrame v;
    WImpact impact = {0};
    CHECK(w_capture(&ctx, ws.active[0], &v, &impact));
    CHECK(f_expected == H1 && ws.redirects == 1 && !(v.flags & W_FOCUS) && !v.focus);
    CHECK(f_score(B1, .25f) > 0 && !f_score(B0, .25f));
    u64(AGENT + 0x2348, H1);
    CHECK(w_capture(&ctx, ws.active[0], &v, &impact) && (v.flags & W_FOCUS)
          && v.focus == W_PARTNER);
    ctx.down = false;
    step(190);
    CHECK(!f_score(B1, .25f));
    ctx.peer_down = true;
    step(222);
    CHECK(f_expected == H0 && f_score(B0, .25f) > 0 && !f_score(B1, .25f));
    puts("both roles, reordered intents, actor lifetime, fail-open handoff, suspension, "
         "cancellation and actual cache readback.");
}

/* A deliberately adversarial selector always starts each AI update with
   the opposite preference. Never infer convergence from an offer counter. */
static void f_stress(void) {
    unsigned tested = 0, authorized = 0, steady = 0, settled = 0, flips = 0;
    const unsigned rates[][2] = {{60, 60}, {24, 120}, {120, 24}, {30, 45}, {60, 30}, {45, 90}};
    for (unsigned k = 0; k < W_COUNT(rates); k++)
        for (unsigned phase = 0; phase < 9; phase++) {
            f_start(false);
            unsigned seq = 0, last_sent = 0, last_role = 0, cycle = 0, changed = 0;
            for (unsigned frame = 0; frame < rates[k][1] * 6; frame++) {
                unsigned ms = 1000u * frame / rates[k][1], now = 150 + ms;
                unsigned tx = 1 + ms * rates[k][0] / 1000;
                unsigned role = 1 + ((ms / 750 + phase) & 1);
                if (tx != last_sent) {
                    last_sent = tx;
                    if ((tx + phase) % 9 && !(ms >= 2900 && ms < 3420)) {
                        f_push(now, ++seq, role, 17);
                        if (role != last_role) {
                            last_role = role;
                            changed = now;
                            ++flips;
                        }
                        if (seq > 1 && (tx + phase) % 13 == 0)
                            f_push(now, seq - 1, 3 - role, 17);
                    }
                }
                step(now);
                float pilot = last_role == W_PLAYER ? 1.f : .125f;
                float partner = last_role == W_PARTNER ? 1.f : .125f;
                float a = f_score(B0, pilot), b = f_score(B1, partner);
                CHECK(!(a && b));
                if (a || b) {
                    ++authorized;
                    CHECK((a ? W_PARTNER : W_PLAYER) == last_role);
                    CHECK(w_remote(ws.active[0])->when + W_AUTH_MS > now);
                }
                if (ms >= 3290 && ms < 3420)
                    CHECK(!a && !b);
                pilot += a;
                partner += b;
                f32(B0 + 0x38, pilot);
                f32(B1 + 0x38, partner);
                u64(AGENT + 0x2348, pilot > partner ? H0 : H1);
                if (ms >= 3550 || ms < 2900) {
                    if (last_role && now > changed + 220) {
                        ++steady;
                        if ((pilot > partner ? W_PARTNER : W_PLAYER) == last_role)
                            ++settled;
                    }
                }
                ++tested;
                ++cycle;
            }
            CHECK(cycle && ws.focus_samples > 0);
        }
    printf("%u paired ticks, %u host focus edges, %u leased decisions, %u/%u settled despite "
           "opposite rank; stale grants 0.\n",
           tested, flips, authorized, settled, steady);
    CHECK(steady && settled == steady && authorized);
}

static unsigned f_records;
static int64_t f_fields[3];

static void f_record(const char *name, int64_t a, int64_t b, int64_t c) {
    if (strcmp(name, "npc.aim-sample"))
        return;
    f_records++;
    f_fields[0] = a;
    f_fields[1] = b;
    f_fields[2] = c;
}

static void f_trace(void) {
    for (unsigned host = 0; host < 2; host++) {
        f_start(host);
        if (!host)
            f_confirm(166, W_PLAYER);
        ctx.report = f_record;
        f_records = 0;
        uint64_t key = world_key(&ctx, HA);
        unsigned i = ws.active[0];
        CHECK(key);
        unsigned stage = host ? WA_SOURCE : WA_RESIDENT;
        u64(AGENT + 0x2348, host ? H0 : H1);
        u64(NPC + 0x2f0, host ? H1 : H0);
        world_trace_aim(&ctx, key, 52, stage, 2, host ? H1 : H0);
        CHECK(f_records == 1 && ((unsigned)f_fields[0] & 0xffffu) == i
              && f_fields[0] >> 16 == w_launch_life(&ctx, i)
              && f_fields[1] == ((52 << 16) | (stage << 12) | (2 << 8) | 2)
              && (f_fields[2] & 255) == 0x21);
        world_trace_aim(&ctx, key ^ (UINT64_C(1) << 32), 53, stage, 2, H1);
        CHECK(f_records == 1);
        u8(AGENT + 0x3461, 1);
        for (unsigned j = 0; j < 30; j++)
            world_trace_aim(&ctx, key, j + 51, stage, 2, 0);
        CHECK(f_records == 6 && !(f_fields[2] & 255));
        ctx.report = NULL;
    }
    puts("D6 aim evidence: inverted local roles, distinct retained aim, scripted unknowns, "
         "throttling and lifetime.");
}

static void f_host_threat(void) {
    unsigned accepted = 0, denied = 0;
    for (unsigned who = 0; who < 2; who++)
        for (unsigned control = 0; control < 10; control++) {
            f_start(true);
            unsigned i = ws.active[0];
            WTrack *s = w_track(i);
            u64(AGENT + 0x2348, who ? H0 : H1);
            game.xyz1000[0] = who ? 300000 : 10000;
            ctx.peer_xyz[0] = who ? 10000 : 300000;
            if (control == 1 || control == 2 || control == 7)
                game.xyz1000[0] = ctx.peer_xyz[0] = 200000;
            if (control == 3)
                u64(CMD + 0x1d8, H0); /* direct script target */
            if (control == 4)
                u64(B1 + 0x10, TARGET);
            if (control == 5)
                u8((who ? B1 : B0) + 0x6c, 0);
            if (control == 6)
                u8((who ? B1 : B0) + 0x71, 1);
            if (control == 8)
                allied = true;
            if (control == 9)
                u64(AGENT + 0x2348, HA + 9);
            WFrame f;
            for (unsigned n = 1; n <= 42; n++) {
                ctx.now = w_test_time = 100 + 100 * n;
                w_publish_party(&ctx);
                if ((control == 1 || control == 7) && (n == 28 || n == 33))
                    w_contact_pressure(&ctx, i, control == 7 ? 3 : 1u << who);
                WImpact impact = {0};
                CHECK(w_capture(&ctx, i, &f, &impact));
                if (n <= 35)
                    CHECK(!s->attention.window);
            }
            allied = false;
            if (control == 0 || control == 1) {
                CHECK(ws.focus_offers && s->attention.window);
                CHECK(f_score(who ? B1 : B0, .3f) > 0 && !f_score(who ? B0 : B1, .2f));
                CHECK(f.focus == (who ? W_PLAYER : W_PARTNER)); /* no forged readback */
                u64(AGENT + 0x2348, who ? H1 : H0);
                WImpact impact = {0};
                CHECK(w_capture(&ctx, i, &f, &impact) && f.focus == (who ? W_PARTNER : W_PLAYER));
                CHECK(!s->attention.window && !f_score(who ? B1 : B0, .3f));
                ++accepted;
            } else {
                CHECK(!ws.focus_offers && !s->attention.window);
                ++denied;
            }
        }
    printf("Threat: %u symmetric close/attacker preferences, %u equal, priorities, unknown, "
           "unrecognized and extra controls\n",
           accepted, denied);
}

#include "tests/world/threat.inc"

static void f_suite(void) {
    unsigned prior = hook_count;
    for (unsigned j = 0; j < W_COUNT(w_bias_slices); j++) {
        f_bad = IMAGE + w_bias_slices[j].rva;
        w_bias_install(IMAGE, f_read);
        CHECK(!w_bias.installed && hook_count == prior);
    }
    f_bad = 0;
    w_bias_install(IMAGE, f_read);
    CHECK(w_bias.installed && hook_count == prior + 1);
    w_bias.stock = f_stock;
    w_path.attention = f_hint;
    CHECK(w_bias.react);
    for (unsigned j = 0; j <= W_COUNT(w_react_slices); j++) {
        f_bad = IMAGE + (j == W_COUNT(w_react_slices) ? WV_OWNER + 0x50 : w_react_slices[j].rva);
        w_react_install(IMAGE, f_read);
        CHECK(w_bias.installed && !w_bias.react);
    }
    f_bad = 0;
    w_react_install(IMAGE, f_read);
    CHECK(w_bias.react);
    w_bias.react = NULL;
    f_delays();
    f_guards();
    f_handoff();
    f_stress();
    f_trace();
    f_host_threat();
    f_slow_turn();
    w_path.attention = attention;
    w_bias_stop();
    CHECK(!w_bias.installed && hook_count == prior);
}
