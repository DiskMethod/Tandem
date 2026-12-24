static void projected_members(const Campaign *c, uint64_t key, uint32_t serial) {
    LaunchMembers r;
    LaunchClaim t = make_claim(c, key, serial, &r);
    world_note_arrival(c, &t, &r);
}

static void test_duplicate_damage_credit(void) {
    count = 0;
    initialize(true);
    uint64_t shot = world_key(&ctx, HA);
    initialize(false);
    CHECK(!world_note_local(&ctx, shot, 0x4000));
    CHECK(recv_at(0));
    step(112);
    CHECK(world_key(&ctx, HA) == shot);
    const uintptr_t damage = BOOK + 0x4000;
    unsigned before = forwarded;
    uintptr_t first = round_at(0, 1, 1, false);
    CHECK(world_note_local(&ctx, shot, 0x4000));
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 1); /* local first */
    uintptr_t authored = round_at(1, 2, 1, true);
    projected_members(&ctx, shot, 0x4001);
    CHECK(atomic_load(&w_seen) == 1);
    u8(GROUPS + W_GROUP + 0x434, 1);
    CHECK(!world_note_local(&ctx, shot, 0x4001)); /* engine cleared transient bit */
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 2);
    u64(HIT + 0x1e8, first);
    CHECK(!world_note_local(&ctx, shot, 0x4000));
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 3);
    step(116);
    uintptr_t later = round_at(2, 3, 1, false);
    CHECK(!world_note_local(&ctx, shot, 0x4002));
    CHECK(atomic_load(&w_pairs) == 1);
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 3 && atomic_load(&w_dropped) == 1);
    w_ac_hit(damage, PARTNER, HIT);
    CHECK(forwarded == before + 4);
    u64(HIT + 0x1e8, authored);
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 5);
    u64(HIT + 0x1e8, later);
    u64(later + 0xce0, H0);
    w_ac_hit(damage, NPC, HIT);
    u64(later + 0xce0, HA);
    u64(HIT + 0x1f0, PARTNER);
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 7);
    round_at(2, 3, 2, false);
    w_ac_hit(damage, NPC, HIT);
    CHECK(forwarded == before + 8);              /* reused pool index */
    CHECK(world_note_local(&ctx, shot, 0x4002)); /* distinct burst */
    round_at(1, 2, 2, true);
    projected_members(&ctx, shot, 0x4001);
    round_at(2, 3, 3, false);
    u64(GROUPS + 2 * W_GROUP + 0x5a8, H1); /* different lock */
    CHECK(world_note_local(&ctx, shot, 0x4002));
    round_at(2, 3, 4, false);
    f32(GROUPS + 2 * W_GROUP + 0xa70 + 12, 78.f);
    CHECK(world_note_local(&ctx, shot, 0x4002)); /* different muzzle */
    step(320);
    round_at(2, 3, 5, false);
    CHECK(world_note_local(&ctx, shot, 0x4002)); /* late */
    round_at(1, 2, 3, true);
    projected_members(&ctx, shot, 0x4001);
    round_at(3, 4, 1, true);
    projected_members(&ctx, shot, 0x4003);
    round_at(2, 3, 6, false);
    CHECK(world_note_local(&ctx, shot, 0x4002)); /* ambiguous */
    CHECK(atomic_load(&w_pairs) == 1 && atomic_load(&w_dropped) == 1);
    ctx.synced = false;
    step(330);
    ctx.synced = true;
    step(419);
    round_at(2, 3, 7, false);
    CHECK(world_note_local(&ctx, shot, 0x4002)); /* revision revoked */
    puts("projected-first direct NPC duplicate; local-first, repeated groups, ambiguity, recycle "
         "and expiry pass through.");
}
