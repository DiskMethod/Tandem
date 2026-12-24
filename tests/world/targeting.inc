static void redeploy(void) {
    calibrated(1, false);
    i32(DATA + 0x278, 141751);
    ctx.epoch++;
    ctx.difficulty = 0;
    step(202);
    CHECK(integer(DATA + 0x27c) == 210000 && hp() == 105000 && !w_bonus_enemy(NPC));
    ctx.epoch++;
    ctx.difficulty = 2;
    step(225);
    CHECK(integer(DATA + 0x27c) == 346500 && hp() == 173250 && w_bonus_enemy(NPC) == 1063);
    allied = true;
    step(710);
    CHECK(integer(DATA + 0x27c) == 210000 && hp() == 105000 && !w_bonus_enemy(NPC));
    allied = false;
    i32(DATA + 0x27c, 346500);
    step(1220); /* not our previous capacity */
    CHECK(!w_bonus_enemy(NPC) && integer(DATA + 0x27c) == 346500 && hp() == 105000);
    ctx.epoch++;
    ctx.difficulty = 0;
    step(1300);
    CHECK(integer(DATA + 0x27c) == 346500 && hp() == 105000);
    ctx.epoch++;
    ctx.difficulty = 1;
    i32(DATA + 0x27c, 210000);
    i32(PARAM + 0x68c, 62500001);
    step(1350);
    CHECK(integer(DATA + 0x27c) == 210000 && !w_bonus_enemy(NPC));
    puts("returning to stock, retained injury, changed allegiance, unknown prior cap and unknown "
         "ACS profile.");
    count = 0;
    initialize(true);
    uint32_t old = w_track(ws.active[0])->life;
    defeat = true;
    w_enemy_hit(DMG, PILOT, HIT);
    defeat = false;
    step(135);
    WorldStatistics stats;
    CHECK(world_statistics(&ctx, &stats) && stats.host.defeats == 1 && stats.host.damage == 90);
    CHECK(w_track(ws.active[0])->terminal);
    i32(DATA + 0x278, 102);
    u8(NPC + 0x366, 0);
    step(191);
    CHECK(w_track(ws.active[0])->life > old && !w_track(ws.active[0])->terminal && hp() == 102);
    defeat = true;
    w_enemy_hit(DMG, PILOT, HIT);
    defeat = false;
    step(237);
    CHECK(world_statistics(&ctx, &stats) && stats.host.defeats == 2 && stats.host.damage == 192);
    puts(
        "stock resurrection with reused actor and handle gets a new lifetime and separate credit.");
}

static void selected(void) {
    count = 0;
    initialize(true);
    const uintptr_t fcs = START + 0x90000, candidate = fcs + 0x4000, point = fcs + 0x5000;
    u8(fcs + 0x3180, 1);
    u64(fcs + 0x3030, candidate);
    u64(candidate + 0xa0, point);
    u8(point + 0x75, 1);
    u64(point + 0x80, HA);
    CHECK(world_lock(&ctx) == opener);
    u64(point + 0x80, H1);
    CHECK(!world_lock(&ctx));
    u64(point + 0x80, HA);
    u8(point + 0x75, 0);
    CHECK(!world_lock(&ctx));
    u8(point + 0x75, 1);
    u8(fcs + 0x3180, 0);
    CHECK(!world_lock(&ctx));
    u8(fcs + 0x3180, 1);
    allied = true;
    CHECK(!world_lock(&ctx));
    allied = false;
    i32(DATA + 0x278, 0);
    CHECK(!world_lock(&ctx));
    i32(DATA + 0x278, 90);
    missing = point + 0x80;
    CHECK(!world_lock(&ctx));
    missing = 0;
    ctx.engine = false;
    CHECK(!world_lock(&ctx));
    puts("selected FCS target restricted to an active hostile point on the same living map "
         "identity.");
}
