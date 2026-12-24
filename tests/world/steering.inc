/* A second AI trying to go backwards, not just uneven packet spacing.
   A callback consumed by the wrong caller must never count as guidance. */
static uintptr_t drive_bad;
static unsigned drive_calls_input, drive_calls_native, drive_speed_reads, drive_dest_reads;
static float drive_original_speed, drive_axis[4];

static bool drive_read(uintptr_t a, void *dst, size_t n) {
    if (a == drive_bad)
        return false;
    for (unsigned j = 0; j < W_COUNT(drive_sites); j++)
        if (a == IMAGE + drive_sites[j].rva && n == 16) {
            uint64_t v[2] = {drive_sites[j].a, drive_sites[j].b};
            memcpy(dst, v, 16);
            return true;
        }
    for (unsigned j = 0; j < W_COUNT(drive_calls); j++)
        if (a == IMAGE + drive_calls[j].site && n == 8) {
            uintptr_t v = IMAGE + drive_calls[j].method;
            memcpy(dst, &v, 8);
            return true;
        }
    return get(a, dst, n);
}

static uintptr_t drive_original(uintptr_t command, float dt) {
    CHECK(command == CMD && dt > 0);
    drive_calls_native++;
    return 17;
}

static float drive_speed(uintptr_t command) {
    CHECK(command == CMD || command == CMD + 16);
    drive_speed_reads++;
    return drive_original_speed;
}

static float *drive_target(uintptr_t command, float *out) {
    CHECK(command == CMD || command == CMD + 16);
    drive_dest_reads++;
    out[0] = -7;
    out[1] = 9;
    out[2] = 3;
    out[3] = 1;
    return out;
}

static uint8_t drive_vector(uintptr_t command, const float *v) {
    CHECK(command == CMD && !((uintptr_t)v & 15u) && !v[1] && !v[3]);
    memcpy(drive_axis, v, 16);
    drive_calls_input++;
    return 1;
}

static void drive_install_test(void) {
    unsigned before = hook_count;
    for (unsigned k = 0; k < W_COUNT(drive_sites) + 3; k++) {
        drive_bad = IMAGE + (k < 3 ? drive_calls[k].site : drive_sites[k - 3].rva);
        steering_install(IMAGE, drive_read);
        CHECK(!atomic_load(&steering.ready) && hook_count == before);
    }
    drive_bad = 0;
    steering_install(IMAGE, drive_read);
    CHECK(atomic_load(&steering.ready) && hook_count == before + 3);
    steering.update = drive_original;
    steering.target = drive_target;
    steering.speed = drive_speed;
    steering.motion = drive_vector;
    _Alignas(16) float out[4];
    CHECK(steer_update(CMD, .02f) == 17 && drive_calls_native == 1 && !drive_calls_input);
    CHECK(steer_target(CMD, out) == out && out[0] == -7 && !steer_speed(CMD));
    CHECK(drive_speed_reads == 1 && drive_dest_reads == 1 && !drive_step.phase);
}

static void drive_packets(WPacket pkt, size_t size) {
    CHECK(sizeof(WPacket) == 1000 && size == sizeof(WHeader) + sizeof(WFrame));
    for (unsigned j = 1; j <= 224; j++) {
        float v[4];
        steer_decode((uint8_t)j, v);
        CHECK(steer_encode(v) == j);
    }
    CHECK(!steer_encode((float[]){0, 0, 0, 0}) && !steer_encode((float[]){0, .4f, 1, 0})
          && !steer_encode((float[]){NAN, 0, 1, 0}) && !steer_encode((float[]){1, 0, 1, 0}));
    count = 0;
    initialize(true);
    float in[] = {.6f, 0, .8f, 0};
    CHECK(!steer_pack(&ctx, &pkt));
    put(CMD + 0x10, in, 16);
    put(CMD + 0xd0, in, 16);
    CHECK(!steer_pack(&ctx, &pkt));
    put(CMD + 0xe0, in, 16);
    allied = true;
    CHECK(!steer_pack(&ctx, &pkt));
    allied = false;
    u8(AGENT + 0x3461, 1);
    CHECK(!steer_pack(&ctx, &pkt));
    u8(AGENT + 0x3461, 0);
    WPacket full = pkt;
    CHECK(steer_pack(&ctx, &pkt) == 1 && pkt.header.unused == WD_DIRECTION);
    uint8_t code = steer_encode(in);
    CHECK(*((uint8_t *)&pkt + size) == code);
    full.header.count = 8;
    unsigned used = 1;
    for (unsigned i = 0; used < 8 && i < W_MAX; i++) {
        if (!w_slots[i] || w_slots[i] == opener)
            continue;
        full.row[used] = full.row[0];
        full.row[used++].key = w_slots[i];
    }
    CHECK(used == 8 && steer_pack(&ctx, &full) == 1 && full.tail[0] == code && !full.tail[7]);
    count = 0;
    initialize(false);
    unsigned i = ws.active[0];
    CHECK(!world_receive(&ctx, W_MOTION, &pkt, size));
    CHECK(!world_receive(&ctx, W_MOTION, &pkt, size + 2));
    CHECK(!world_receive(&ctx, W_IMPACT, &pkt, size + 1));
    uint8_t raw[1001];
    full.tail[7] = 225;
    memcpy(raw + 1, &full, sizeof(full));
    CHECK(!world_receive(&ctx, W_EDGE, raw + 1, 1000) && !w_remote(i)->frame);
    full.tail[7] = 224;
    memcpy(raw + 1, &full, sizeof(full));
    CHECK(world_receive(&ctx, W_MOTION, raw + 1, 1000) && w_remote(i)->direction == code);
    pkt.header.serial++;
    pkt.row[0].flags |= W_ACS_HELD | W_ACS_KNOWN;
    CHECK(!world_receive(&ctx, W_EDGE, &pkt, size + 1));
    pkt.row[0].flags &= ~W_ACS_HELD;
    CHECK(world_receive(&ctx, W_EDGE, &pkt, size + 1));
    pkt.header.serial++;
    pkt.header.unused = 0;
    CHECK(world_receive(&ctx, W_MOTION, &pkt, size) && !w_remote(i)->direction);
}

static void drive_push(WPacket *pkt, unsigned t, unsigned n, int axis) {
    ctx.now = w_test_time = t;
    pkt->header.serial++;
    pkt->header.unused = WD_DIRECTION;
    pkt->row[0].point[axis] = (axis ? 0 : 30000) + 30 * (int)n;
    *((uint8_t *)pkt + sizeof(WHeader) + sizeof(WFrame)) = axis ? 0 : 193;
    CHECK(
        world_receive_aged(&ctx, W_MOTION, pkt, sizeof(WHeader) + sizeof(WFrame) + 1, 0, 700 + n));
    step(t);
}

#define DRIVE_CHECK() steer_speed_at(CMD, IMAGE + WD_CHECK_RET)
#define DRIVE_SPEED() steer_speed_at(CMD, IMAGE + WD_LIMIT_RET)
#define DRIVE_UNIT(v) steer_point_at(CMD, (v), IMAGE + WD_UNIT_RET)
#define DRIVE_LENGTH(v) steer_point_at(CMD, (v), IMAGE + WD_LENGTH_RET)

static void drive_guard_test(WPacket pkt) {
    initialize(false);
    unsigned i = ws.active[0];
    drive_push(&pkt, 120, 0, 0);
    CHECK(!DRIVE_CHECK());
    drive_push(&pkt, 153, 33, 0);
    drive_push(&pkt, 186, 66, 0);
    WDGoal goal;
    CHECK(steer_get(CMD, &goal));
    /* A late gait request for the same initial step is not another
       frame. Once physics has sampled, a second job advances normally. */
    WDGoal probe = goal;
    CHECK(!probe.sampled && steer_destination(&probe, goal.issued + 12));
    CHECK(!memcmp(goal.target, probe.target, sizeof probe.target));
    probe.sampled = goal.issued + 12;
    CHECK(steer_destination(&probe, goal.issued + 19));
    CHECK(fabsf(probe.target[0] - goal.target[0] - .21f) < .001f);
    _Alignas(16) float a[4], b[4];
    steer_after(CMD, .016f, IMAGE + WD_INPUT_RET + 1);
    steer_after(CMD, NAN, IMAGE + WD_INPUT_RET);
    CHECK(!drive_calls_input);
    steer_after(CMD, .016f, IMAGE + WD_INPUT_RET);
    CHECK(drive_calls_input == 1 && drive_axis[0] == 1 && drive_axis[2] == 0);
    drive_original_speed = 9;
    f32(CMD + 0x2d4, 9);
    CHECK(DRIVE_CHECK() == 9 && DRIVE_UNIT(a) == a && a[0] == -7);
    steer_after(CMD, .016f, IMAGE + WD_INPUT_RET);
    CHECK(drive_calls_input == 1);
    drive_original_speed = 0;
    f32(CMD + 0x2d4, 0);
    CHECK(DRIVE_CHECK() > 0 && DRIVE_LENGTH(b) == b && b[0] == -7 && !DRIVE_SPEED());
    CHECK(DRIVE_CHECK() > 0 && steer_point_at(CMD + 16, b, IMAGE + WD_UNIT_RET) == b && b[0] == -7);
    CHECK(!DRIVE_SPEED() && !atomic_load(&steering.used_at[i]));
    i32(BODY + 0x310, 41);
    i32(BODY + 0x6ec, 41);
    f32(BODY + 0x6f0, 1.25f);
    CHECK(DRIVE_CHECK() > 0 && DRIVE_UNIT(a) == a && a[1] == 1.25f);
    w_test_time += 3;
    CHECK(DRIVE_LENGTH(b) == b && !memcmp(a, b, sizeof a));
    /* 20,33,33 ms between local ticks estimates 23 ms. The two
       requests read a single point even across the next 3 ms. */
    CHECK(goal.lead == 23 && fabsf(a[0] - 33.17f) < .001f && DRIVE_SPEED() == 42 && !DRIVE_SPEED());
    CHECK(atomic_load(&steering.used_at[i]) == w_test_time);
    CHECK(DRIVE_CHECK() > 0 && DRIVE_UNIT(a) == a);
    u64(NPC + 8, HA + 2);
    CHECK(DRIVE_LENGTH(b) == b && !DRIVE_SPEED() && !DRIVE_CHECK());
    u64(NPC + 8, HA);
    u8(AGENT + 0x3461, 1);
    CHECK(!DRIVE_CHECK());
    u8(AGENT + 0x3461, 0);
    u64(CTRL + 0x6b8, CMD);
    CHECK(!DRIVE_CHECK());
    u64(CTRL + 0x6b8, 0);
    u64(LOGIC + 0x148, 1ULL << 53);
    CHECK(!DRIVE_CHECK());
    u64(LOGIC + 0x148, 0);
    u8(SEAT + 10, 2);
    CHECK(!DRIVE_CHECK());
    u8(SEAT + 10, 0);
    i32(DATA + 0x278, 0);
    CHECK(!DRIVE_CHECK());
    i32(DATA + 0x278, 90);
    CHECK(DRIVE_CHECK() > 0 && DRIVE_UNIT(a) == a);
    w_track(i)->unclaimed = w_track(i)->guide_seen = w_test_time;
    steer_retire(i);
    CHECK(!w_track(i)->unclaimed && !w_track(i)->guide_seen);
    CHECK(DRIVE_LENGTH(b) == b && b[0] == -7 && !DRIVE_SPEED() && !DRIVE_CHECK());
    drive_push(&pkt, 219, 99, 0);
    CHECK(DRIVE_CHECK() > 0);
    w_test_time += 70;
    CHECK(!DRIVE_CHECK());
    drive_push(&pkt, 300, 180, 0);
    CHECK(DRIVE_CHECK() > 0);
    w_cancel();
    CHECK(!DRIVE_CHECK());
}

static unsigned drive_trace(WPacket pkt, unsigned axis, bool on) {
    initialize(false);
    atomic_store(&steering.ready, on);
    unsigned start = pos_calls, used = 0;
    /* Same 30 m/s observer and local AI moving the opposite way.
       The normal game chooses its candidate unless all four reads agree. */
    for (unsigned n = 0; n < 180; n++) {
        unsigned t = n * 16;
        if (!(n % 2))
            drive_push(&pkt, 120 + t, t, (int)axis);
        else
            step(120 + t);
        float x;
        CHECK(get(BODY + 0x60 + 4 * axis, &x, 4));
        _Alignas(16) float a[4], b[4];
        if (DRIVE_CHECK() > 0) {
            CHECK(DRIVE_UNIT(a) == a && DRIVE_LENGTH(b) == b);
            float speed = DRIVE_SPEED();
            CHECK(speed > 0 && !memcmp(a, b, sizeof a));
            float d = a[axis] - x;
            x += copysignf(fminf(speed * .016f, fabsf(d)), d);
            used++;
        } else
            x -= .27f;
        f32(BODY + 0x60 + 4 * axis, x);
        if (n > 9 && on) {
            /* 32 ms samples, 340 ms observation, then one millisecond
               every two arrivals down to the 34+2 ms quiet band. */
            unsigned delay = n < 22 ? 50 : n >= 74 ? 36 : 49 - (n - 22) / 4;
            CHECK(wg_delay(&w_remote(ws.active[0])->glide) == delay);
            CHECK(fabsf(x - ((axis ? 0 : 32.f) + .03f * (t + 16 - delay))) < .07f);
        }
    }
    CHECK(used == (on ? 178u : 0u) && hp() == 90);
    return pos_calls - start;
}

static void drive_hover(WPacket pkt) {
    initialize(false);
    atomic_store(&steering.ready, true);
    drive_push(&pkt, 120, 0, 1);
    f32(BODY + 0x64, 1.1f);
    ctx.now = w_test_time = 152;
    pkt.header.serial++;
    CHECK(world_receive_aged(&ctx, W_MOTION, &pkt, sizeof(WHeader) + sizeof(WFrame) + 1, 0, 732));
    step(152);
    _Alignas(16) float a[4], b[4];
    CHECK(DRIVE_CHECK() == 6 && DRIVE_UNIT(a) == a && DRIVE_LENGTH(b) == b && DRIVE_SPEED() == 6);
    CHECK(a[1] == 0 && b[1] == 0);
    unsigned before = pos_calls;
    f32(BODY + 0x64, .28f);
    ctx.now = w_test_time = 184;
    pkt.header.serial++;
    CHECK(world_receive_aged(&ctx, W_MOTION, &pkt, sizeof(WHeader) + sizeof(WFrame) + 1, 0, 764));
    step(184);
    CHECK(pos_calls == before && DRIVE_CHECK() == 6);
    ctx.engine = false;
    world_tick(&ctx);
    CHECK(!DRIVE_CHECK());
}

#include "tests/world/playback.inc"

static void steering_test(WPacket pkt, size_t size) {
    drive_install_test();
    drive_packets(pkt, size);
    drive_guard_test(pkt);
    unsigned x = drive_trace(pkt, 0, false), y = drive_trace(pkt, 0, true);
    unsigned z = drive_trace(pkt, 1, false), w = drive_trace(pkt, 1, true);
    CHECK(x >= 175 && z >= 175 && y < 6 && w < 6);
    drive_hover(pkt);
    playback_test(pkt);
    steering_stop();
    CHECK(!atomic_load(&steering.ready) && !DRIVE_CHECK());
    printf("Native motion: opposing AI / 180 steps; absolute corrections ground %u -> %u, vertical "
           "%u -> %u. 224 directions, 1000 B ceiling, strict native consumer.\n",
           x, y, z, w);
}

#undef DRIVE_CHECK
#undef DRIVE_SPEED
#undef DRIVE_UNIT
#undef DRIVE_LENGTH
