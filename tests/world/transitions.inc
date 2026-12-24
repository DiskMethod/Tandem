static void test_activation_needs_two_observations(void) {
    initialize(false);
    WPacket p = emitted[0];
    p.row[0].flags = W_HIDDEN;
    p.row[0].focus = 0;
    p.row[0].placement = 1;
    for (unsigned i = 0; i < 2; i++) {
        CHECK(world_receive_aged(&ctx, W_EDGE, &p, length[0], 700, 3500 + i));
        step(124 + i * 4);
        CHECK(!wake_calls);
        ++p.header.serial;
    }
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(135);
    CHECK(!wake_calls);
    ++p.header.serial;
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(170);
    CHECK(wake_calls == 1 && !world_key(&ctx, HA));
    p.row[0].flags = W_ACTIVE;
    p.row[0].placement = 0;
    ++p.header.serial;
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(192);
    CHECK(wake_calls == 1);
    ++p.header.serial;
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(239);
    CHECK(wake_calls == 2 && world_handle(&ctx, opener) == HA && !world_key(&ctx, HA));
    ++p.header.serial;
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(272);
    CHECK(world_key(&ctx, HA) && world_handle(&ctx, world_key(&ctx, HA)) == HA);
    CHECK(w_resolve(get, ACT, true, 0, p.row[0].body) == 3);
    p.row[0].body.stamp++;
    CHECK(w_resolve(get, ACT, true, 0, p.row[0].body) < 0);
    u8(GRAPH + 0x400 + 256 + 160 * 3 + 0x70, 1);
    CHECK(w_resolve(get, ACT, true, 0, emitted[0].row[0].body) < 0);
    puts("two-observation map activation, local spawn-anchor gates and action table validation.");
}

static void test_gauge_requires_the_active_pilot(void) {
    initialize(false);
    WingImpact x;
    f32(BOOK + 0x4000 + 0x12c, 30.f);
    i32(BOOK + 0x4000 + 0x130, 30);
    CHECK(world_impact(&ctx, false, &x) && world_valid_impact(&x) && x.total == 30
          && x.maximum == 8080);
    CHECK(world_restore_impact(&ctx, &x) && integer(EXTRA + 0x4000 + 0x130) == 30);
    x.total++;
    CHECK(!world_valid_impact(&x) && !world_restore_impact(&ctx, &x));
    x.total--;
    x.maximum++;
    CHECK(!world_restore_impact(&ctx, &x));
    x.maximum--;
    x.count = 32;
    CHECK(!world_valid_impact(&x));
    x.count = 0;
    x.count = 1;
    x.entries[0] = (WCharge){1, 450};
    x.total++;
    CHECK(!world_restore_impact(&ctx, &x));
    x.entries[0].centiseconds = 51;
    ctx.engine = false;
    CHECK(!world_restore_impact(&ctx, &x));
    puts("pilot gauge validates the active actor, capacity, timers and engine thread.");
}

static uintptr_t round_at(unsigned group, unsigned shot, unsigned gen, bool projected) {
    uint32_t serial = 0x4000u | group;
    uint64_t id = 0x30000000ULL + gen * 0x4000 + shot;
    uintptr_t g = GROUPS + group * W_GROUP, b = PROJECTILES + shot * W_INST, p = g + 0x480;
    u64(BULLETS, PROJECTILES);
    u64(BULLETS + 0x20, GROUPS);
    i32(g + 0x418, serial);
    i32(g + 0x41c, projected ? 0x400f : serial);
    i32(g + 0xac4, projected ? 0x400f : -1);
    u8(g + 0x434, projected ? 9 : 1);
    i32(g + 0x420, 1);
    u64(g + 0x18, id);
    u64(b, IMAGE + W_PROJECTILE);
    u64(b + 8, id);
    i32(b + 0x170, serial);
    u64(b + 0xce0, HA);
    i32(p, 203000000);
    i32(p + 4, 30000000);
    i32(p + 8, 300);
    i32(p + 0x1c, -1);
    i32(p + 0x24, -1);
    u64(p + 0x10, HA);
    u8(p + 0x628, 255);
    i32(p + 0x62c, -1);
    f32(p + 0x5f0 + 40, 1.f);
    f32(p + 0x5f0 + 12, 25.f);
    u8(p + 0x120, 1);
    u64(p + 0x128, H0);
    u64(HIT + 0x1e8, b);
    u64(HIT + 0x1f0, PILOT);
    return b;
}

/* Complete the second observation in the collision fixture. Read from
   the fixture pool, never from a received message. */
static LaunchClaim make_claim(const Campaign *c, uint64_t key, uint32_t serial, LaunchMembers *r) {
    uintptr_t g = GROUPS + (serial & 0x3fff) * W_GROUP;
    LaunchClaim t = {.room = c->room,
                     .epoch = c->epoch,
                     .peer = c->peer_epoch,
                     .at = c->now,
                     .revision = world_launch_revision(),
                     .scene = c->scene,
                     .subject = key,
                     .manager = BULLETS,
                     .pool = PROJECTILES,
                     .group = g,
                     .serial = serial,
                     .tag = 0x400f,
                     .kind = 1,
                     .target = H0,
                     .actor = key == W_PLAYER ? PARTNER : NPC,
                     .owner = key == W_PLAYER ? H1 : HA,
                     .behavior = 203000000,
                     .bullet = 30000000,
                     .dummy = 300};
    r->count = 1;
    CHECK(get(g + 0x18, &r->ids[0], 8));
    return t;
}
