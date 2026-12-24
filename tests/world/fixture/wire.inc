static inline void capture(void) {
    initialize(true);
    CHECK(count == 2 && kind[0] == W_MOTION && kind[1] == W_IMPACT);
    const WFrame *f = emitted[0].row;
    CHECK(f->key == opener && f->point[0] == 30000 && f->health == 90 && f->focus == W_PLAYER);
    CHECK(f->body.rows == 8 && f->arms[0].entries == 2 && f->lifetime);
    int32_t point[3] = {0};
    CHECK(world_position(&ctx, opener, point) && point[0] == 50000
          && world_handle(&ctx, opener) == HA);
    CHECK(world_nearest(&ctx, point, 1) == opener && !world_nearest(&ctx, point, 0));
    point[1] += 500;
    CHECK(!world_nearest(&ctx, point, 499) && world_nearest(&ctx, point, 501) == opener);
    ws.active[1] = ws.active[0];
    ws.units = 2;
    CHECK(!world_nearest(&ctx, point, 501));
    ws.units = 1;
    allied = true;
    CHECK(!world_nearest(&ctx, point, 501));
    allied = false;
    CHECK(!world_key(&ctx, H0) && !world_key(&ctx, H1)
          && world_handle(&ctx, opener + 1) == UINT64_MAX);
    LaunchPermit p = {.behavior = 203000000,
                      .projectile = 30000000,
                      .attack = -1,
                      .alternate = -1,
                      .hand = 255,
                      .dummy = 300};
    uintptr_t actor;
    uint64_t h;
    uint64_t shot = world_key(&ctx, HA);
    CHECK(shot && shot != opener && world_handle(&ctx, shot) == HA
          && world_position(&ctx, shot, point));
    CHECK(!world_projectile(&ctx, opener, &p, &actor, &h));
    CHECK(world_projectile(&ctx, shot, &p, &actor, &h) && actor == NPC && h == HA);
    p.projectile = 60500000;
    CHECK(!world_projectile(&ctx, shot, &p, &actor, &h) && !actor && h == UINT64_MAX);
    p.behavior = 206050000;
    CHECK(!world_projectile(&ctx, shot, &p, &actor, &h));
    CHECK(w_claim(0, DMG, PILOT, HIT, &(WContact){0}, 0) == W_WATCH);
    w_enemy_hit(DMG, PILOT, HIT);
    CHECK(forwarded == 1 && !claims);
    recover = true;
    w_ac_hit(EXTRA + 0x4000, PARTNER, HIT);
    CHECK(forwarded == 1);
    recover = false;
    w_ac_hit(EXTRA + 0x4000, PARTNER, HIT);
    CHECK(forwarded == 2);
    u8(HIT + 0x288, 1);
    w_enemy_hit(DMG, PARTNER, HIT);
    u8(HIT + 0x288, 0);
    u64(DMG + 0x230, H0);
    w_enemy_hit(DMG, PARTNER, HIT);
    u64(DMG + 0x230, UINT64_MAX);
    CHECK(forwarded == 4 && !claims);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(claims == 1 && hp() == 74 && atomic_load(&w_observed_loss) == 1);
    CHECK(!world_receive(&ctx, W_MOTION, emitted, length[0]));
    step(152);
    CHECK(count == 3 && kind[2] == W_EDGE && emitted[2].row[0].health == 74 && turn_calls == 1);
    i32(DATA + 0x278, 0);
    u8(NPC + 0x366, 1);
    step(222);
    CHECK(count == 4 && kind[3] == W_EDGE && (emitted[3].row[0].flags & W_DEFEAT));
    w_test_time += 1000;
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(claims == 1 && forwarded == 5);
    puts("exact NPC placement and projectile relation, host-only collision routing, AC recovery "
         "chain, edge captures.");
}

static bool recv_at(unsigned j) {
    return world_receive(&ctx, kind[j], emitted + j, length[j]);
}

static inline bool recv_source(unsigned j) {
    WArmors record = {0};
    CHECK((kind[j] == W_PHASE || kind[j] == W_ARMOR) && length[j] <= sizeof record);
    memcpy(&record, emitted + j, length[j]);
    CHECK(record.header.count == 1 && record.row->frame);
    for (unsigned i = 0; i < j; i++)
        if (emitted[i].header.serial == record.row->frame)
            return (kind[i] == W_EDGE || kind[i] == W_MOTION) && recv_at(i);
    return false;
}
