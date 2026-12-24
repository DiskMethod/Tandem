static void test_removal_is_not_proof_of_death(void) {
    count = 0;
    initialize(true);
    CHECK(count == 2);
    uint32_t old = emitted[0].row[0].lifetime;
    defeat = true;
    w_enemy_hit(DMG, PILOT, HIT);
    defeat = false;
    CHECK(w_signals_in && hp() == 0);
    u64(SEAT, 0);
    step(302); /* terminal contact left the roster before the next census */
    CHECK(!ws.units && count == 4 && kind[2] == W_EDGE && kind[3] == W_TOTALS && ws.archived == 1);
    CHECK(emitted[2].row[0].lifetime == old && (emitted[2].row[0].flags & W_DEFEAT));
    step(1020);
    CHECK(count == 5 && kind[4] == W_EDGE && ws.retired == 2);
    u64(SEAT, NPC);
    u64(NPC + 8, HA + 1);
    i32(DATA + 0x278, 102);
    u8(NPC + 0x366, 0);
    step(1251);
    CHECK(ws.units && kind[5] == W_MOTION && emitted[5].row[0].lifetime > old);
    unsigned seen = count;
    step(2600);
    for (unsigned i = seen; i < count; i++)
        CHECK(kind[i] != W_EDGE);
    CHECK(ws.retired == 2);
    uint32_t serial = ws.serial, life = ws.spawn;
    ctx.world = false;
    step(2700);
    CHECK(!ws.room && !atomic_load(&w_live_lease));
    ctx.world = true;
    step(2740);
    CHECK(ws.serial > serial && ws.spawn > life && !ws.finals);
    seen = count;
    u64(SEAT, 0);
    step(3010);
    for (unsigned k = seen; k < count; k++)
        CHECK(kind[k] == W_TOTALS);
    CHECK(!ws.finals); /* empty alone cannot mean defeated */
    puts("confirmed defeat survives immediate disappearance; no inferred deaths or stale replays "
         "on replacement.");
}

static void add_limb(unsigned lane) {
    uintptr_t p = ACT + 0x2700 + 0x1340 * lane;
    unsigned char arm[0x200];
    CHECK(get(ACT + 0x2700, arm, sizeof(arm)));
    put(p, arm, sizeof(arm));
    u8(p + 0x88, (uint8_t)lane);
}

static void articulated(void) {
    count = 0;
    initialize(true);
    add_limb(5);
    add_limb(45);
    int i = w_find(opener);
    w_track(i)->examine = 0;
    step(155);
    CHECK(count == 4 && kind[3] == W_LIMBS && ws.wire_parts == 1);
    w_track(i)->examine = 41;
    step(201);
    CHECK(kind[count - 1] == W_LIMBS && ws.wire_parts == 2);
    unsigned final = count - 1;
    WLimbs packet = {0};
    memcpy(&packet, emitted + final, length[final]);
    CHECK(packet.row[0].lane == 45);
    initialize(false);
    add_limb(5);
    add_limb(45);
    packet.row[0].lane = 46;
    CHECK(!world_receive(&ctx, W_LIMBS, &packet, length[final]));
    packet.row[0].lane = 2;
    CHECK(!world_receive(&ctx, W_LIMBS, &packet, length[final]));
    CHECK(recv_at(3) && recv_at(final));
    step(151);
    CHECK(!limb_calls && ws.queued_parts == 2); /* no authoritative body yet */
    CHECK(recv_at(0));
    step(161);
    CHECK(!limb_calls && ws.queued_parts == 2); /* earlier same life is insufficient */
    CHECK(recv_at(2));
    step(190);
    CHECK(limb_calls == 1 && ws.queued_parts == 1);
    CHECK(kind[final - 1] == W_IMPACT && recv_at(final - 1));
    step(211);
    CHECK(limb_calls == 1 && ws.queued_parts == 1); /* neither a gauge nor time is proof */
    CHECK(kind[final - 2] == W_MOTION && recv_at(final - 2));
    step(233);
    CHECK(limb_calls == 2 && ws.played_parts == 2 && !ws.queued_parts);
    CHECK(recv_at(3) && recv_at(final));
    step(260);
    CHECK(limb_calls == 2 && !ws.queued_parts);
    puts(
        "sparse character lanes 5 and 45 wait for a bound body, reject slot 46 and do not replay.");
}
