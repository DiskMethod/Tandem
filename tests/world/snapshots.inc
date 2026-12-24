static void test_guest_applies_motion_damage_and_defeat_once(void) {
    initialize(false);
    CHECK(recv_at(0) && recv_at(1));
    CHECK(hp() == 102 && !body_calls && !pos_calls); /* no engine calls in receive */
    ctx.engine = false;
    step(111);
    CHECK(hp() == 102 && !body_calls && !pos_calls);
    ctx.engine = true;
    step(178);
    CHECK(hp() == 90 && heal_calls == 1 && pos_calls == 1 && q_calls == 1 && turn_calls == 2);
    CHECK(body_calls == 1 && part_calls == 1 && integer(ACT + 0x30) == 3
          && integer(ACT + 0x2700) == 4);
    CHECK(gauge_calls == 1 && integer(DMG + 0x130) == 90);
    int32_t q[3];
    CHECK(world_position(&ctx, opener, q) && q[0] == 32000);
    CHECK(recv_at(0) && recv_at(1) && ws.stale == 2);
    step(212);
    CHECK(heal_calls == 1 && body_calls == 1 && part_calls == 1 && gauge_calls == 1);
    w_enemy_hit(DMG, PILOT, HIT);
    CHECK(hp() == 90 && protected_calls == 2 && integer(DATA + 0x384) == 0 && claims == 1);
    CHECK(recv_at(2));
    step(255);
    CHECK(hp() == 74); /* only the host changes replica AP */
    i32(DATA + 0x2c4, 13);
    u8(DATA + 0x384, 4);
    w_enemy_hit(DMG, PILOT, HIT);
    CHECK(hp() == 13 && protected_calls == 2 && integer(DATA + 0x2c4) == 13);
    u8(DATA + 0x384, 0);
    i32(DATA + 0x2c4, 0);
    CHECK(recv_at(3));
    step(275);
    CHECK(hp() == 0 && death_calls == 1 && ws.kill == 1);
    CHECK(recv_at(3));
    step(310);
    CHECK(death_calls == 1 && !world_key(&ctx, HA));
    ctx.linked = false;
    step(330);
    CHECK(!ws.room && !atomic_load(&w_live_lease));
    puts("cell conversion, motion, action, focus, ACS, guarded local hit, authoritative AP and one "
         "defeat.");
}

static void test_guest_rejects_invalid_world_packets(void) {
    initialize(false);
    WPacket p = emitted[0];
    size_t length2 = sizeof(WHeader) + 2 * sizeof(WFrame);
    p.header.count = 2;
    p.row[1] = p.row[0];
    CHECK(!world_receive(&ctx, W_MOTION, &p, length2));
    p.row[1].key = w_slots[w_map(0x01010a00) + 1] + 25;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length2));
    CHECK(!ws.rx);
    p = emitted[0];
    p.header.destination++;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.header.scene++;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.row[0].health = 103;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.row[0].parameter = NAN;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.row[0].point[0] = INT32_MIN;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.row[0].rotation[1] = INT16_MIN;
    CHECK(!world_receive(&ctx, W_MOTION, &p, length[0]));
    p = emitted[0];
    p.row[0].maximum++;
    CHECK(world_receive(&ctx, W_MOTION, &p, length[0]));
    step(145);
    CHECK(hp() == 102 && ws.refused);
    i32(NPC + 0x4720, 30001022);
    CHECK(!world_key(&ctx, HA));
    i32(NPC + 0x4720, 30001021);
    label("c3000_0001");
    CHECK(!world_key(&ctx, HA));
    label("c3000_0000");
    missing = NPC + 0x320;
    CHECK(!world_key(&ctx, HA));
    missing = 0;
    CHECK(!world_key(&ctx, HA) && world_handle(&ctx, opener) == HA);
    CHECK(recv_at(2));
    u64(NPC + 8, HA + 9);
    step(175);
    CHECK(hp() == 102 && world_handle(&ctx, opener) == UINT64_MAX);
    ctx.epoch++;
    step(320);
    CHECK(!recv_at(3) && hp() == 102);
    CHECK(world_handle(&ctx, opener) == HA + 9 && !world_key(&ctx, HA) && !world_key(&ctx, HA + 9));
    puts("malformed rows, mixed-identity batches, stale epochs, occupant recycling and missing "
         "data rejected.");
}
