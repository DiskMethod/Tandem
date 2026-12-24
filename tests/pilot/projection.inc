
static int test_projection(void) {
    state.manager = MANAGER;
    state.pool = POOL;
    state.room = c.room;
    state.scene = c.scene;
    state.peer = c.peer_epoch;
    state.epoch = c.epoch;
    state.ready = 1;
    unsigned b = table(0x1b, 722, 208, PC_BEHAVIOR, 130210000);
    put(b + 13, 1, 1);
    put(b + 16, 4, 30210000);
    unsigned v = table(0x19, 568, 888, PC_BULLET, 30210000);
    put(v + 4, 4, 30210000);
    unsigned x = table(0x1c, 3069, 208, NPC_BEHAVIOR, 13001);
    put(x + 13, 1, 1);
    put(x + 16, 4, 40001010);
    table(0x1a, 2539, 888, NPC_BULLET, 40001010);
    put(MANAGER, 8, POOL);
    put(MANAGER + 0x20, 8, BASE);
    put(MANAGER + 0x28, 8, BASE);
    put(PC + 8, 8, 71);
    put(RC + 8, 8, 72);
    put(NPC + 8, 8, 77);
    group(0, 71, 0x4001, 1, false);
    scan(&c, true);
    scan(&c, false);
    REQUIRE(!envelopes);
    /* Identical low bits, new live lifetime. Different position between
       samples, no dependence on stillness or arm motion. */
    group(0, 71, 0x8001, 1, false);
    sample.xyz1000[0] += 18000;
    scan(&c, false);
    scan(&c, false);
    REQUIRE(envelopes == 1 && sent[0].count == 1);
    CShot s = sent[0].v[0];
    REQUIRE(s.muzzle[0] == -18000 && s.origin[0] == 98000 && s.aim[2] == 25000 && s.slot == 3);
    CTransform decoded;
    REQUIRE(cs_transform(&s, (float[]){20, 0, -200}, &decoded));
    REQUIRE(fabs(decoded.matrix[3] - 100) < .01 && fabs(decoded.point[0] - 1174) < .01);
    LaunchPermit allow;
    uintptr_t actor;
    uint64_t handle;
    REQUIRE(cs_permit(&c, &s, true, &allow, &actor, &handle) && handle == 72 && actor == RC);
    REQUIRE(allow.projectile == 30210000 && allow.behavior == 130210000);
    s.match ^= 1;
    REQUIRE(!cs_permit(&c, &s, true, &allow, &actor, &handle));
    s.match ^= 1;
    put(b + 13, 1, 0);
    REQUIRE(!cs_permit(&c, &s, true, &allow, &actor, &handle));
    put(b + 13, 1, 1);
    group(0, 71, 0xc001, 1, true);
    scan(&c, false);
    REQUIRE(envelopes == 2 && sent[1].v[0].series == s.series && sent[1].v[0].target == 0x562b);
    /* A remote shadow cannot be echoed back. */
    group(0, 72, 0x10001, 1, false);
    scan(&c, false);
    group(0, 71, 0x14001, 1, false);
    put(BASE + 0x434, 1, 9);
    scan(&c, false);
    REQUIRE(envelopes == 2);
    group(0, 77, 0x18001, 1, true);
    scan(&c, false);
    REQUIRE(envelopes == 3);
    CShot bot = sent[2].v[0];
    REQUIRE(bot.actor == 0x562b && bot.target == CS_PILOT);
    REQUIRE(cs_cut(&bot).fields == 5);
    REQUIRE(!cs_permit(&c, &bot, true, &allow, &actor, &handle));
    c.host = false;
    REQUIRE(cs_permit(&c, &bot, true, &allow, &actor, &handle) && handle == 77 && actor == NPC);
    group(0, 77, 0x1c001, 1, true);
    scan(&c, false);
    REQUIRE(envelopes == 3 && local_seen == 1 && !projected);
    /* Both groups say PILOT. These are DIFFERENT pilots. A real local
       shot can't be undone; neither claim an exact match nor create a
       second attack. Its actual receipt may still arrive out of order. */
    REQUIRE(receive_one(&c, &bot) == CS_HOLD_LOCAL);
    REQUIRE(state.conflicts == 1 && !state.collapsed && !state.checked && !projected);
    CShot other = bot;
    other.target = CS_PARTNER;
    REQUIRE(receive_one(&c, &other) == NF_ACCEPTED && state.collapsed == 1 && !projected);
    REQUIRE(predicted(&other, c.now + 50) == CS_ABSENT);
    /* An older (wrong) target or muzzle lane cannot steal the exact
       match. Cross the shadow ring edge in both receive orders. */
    unsigned matched = 0;
    for (unsigned i = 0; i < 2 * CS_CACHE; i++) {
        uint64_t stamp = c.now + 1000u + i * 300u;
        CShot lane = other;
        lane.node++;
        remember(&bot, stamp);
        remember(&lane, stamp + 2);
        remember(&other, stamp + 3);
        CShot requested = bot;
        requested.node++;
        REQUIRE(predicted(i & 1 ? &bot : &other, stamp + 5) == CS_PREDICTED);
        REQUIRE(predicted(&requested, stamp + 6) == CS_PREDICTED);
        REQUIRE(predicted(i & 1 ? &other : &bot, stamp + 7) == CS_PREDICTED);
        REQUIRE(predicted(&requested, stamp + 8) == CS_ABSENT);
        matched += 3;
    }
    REQUIRE(matched == 6 * CS_CACHE);
    CShot typed = other;
    typed.target_kind = 3;
    remember(&bot, c.now);
    REQUIRE(predicted(&typed, c.now + 5) == CS_CONFLICT);
    REQUIRE(predicted(&typed, c.now + 6) == CS_ABSENT);
    REQUIRE(predicted(&other, c.now + 7) == CS_PREDICTED);
    typed = other;
    typed.bone++;
    remember(&bot, c.now);
    REQUIRE(predicted(&typed, c.now + 8) == CS_CONFLICT);
    REQUIRE(predicted(&other, c.now + 9) == CS_PREDICTED);
    typed = other;
    typed.flags ^= CS_OFFSET;
    remember(&bot, c.now);
    REQUIRE(predicted(&typed, c.now + 10) == CS_CONFLICT);
    REQUIRE(predicted(&other, c.now + 11) == CS_PREDICTED);
    CShot stored = bot;
    stored.target = 0x97a1;
    remember(&stored, c.now);
    REQUIRE(predicted(&stored, c.now + 1) == CS_PREDICTED);
    stored.target ^= UINT64_C(1) << 32;
    remember(&stored, c.now);
    stored.target ^= UINT64_C(1) << 32;
    REQUIRE(predicted(&stored, c.now + 1) == CS_CONFLICT);
    remember(&bot, c.now);
    REQUIRE(!predicted(&bot, c.now + 400));
    sent[2].to = c.epoch;
    REQUIRE(launch_receive(&c, CP_LAUNCH, sent + 2, cs_bytes(1), c.now + 40));
    REQUIRE(launch_receive(&c, CP_LAUNCH, sent + 2, cs_bytes(1), c.now + 40) && state.n == 1);
    c.host = true;
    REQUIRE(!launch_receive(&c, CP_LAUNCH, sent + 2, cs_bytes(1), c.now + 40));
    group(0, 71, 0x20001, 1, true);
    put(BASE + 0x5a8, 8, 78);
    scan(&c, false);
    CShot lock = sent[3].v[0];
    REQUIRE(envelopes == 4 && lock.target == 0x97a1 && target_handle(&c, lock.target) == 78);
    REQUIRE(lock.aim[0] == 57000 && lock.aim[1] == 13000 && lock.aim[2] == 380000);
    REQUIRE(!participant(&c, 78) && target_handle(&c, 0x97a2) == UINT64_MAX);
    group(0, 78, 0x24001, 1, true);
    scan(&c, false);
    REQUIRE(envelopes == 4);
    group(0, 71, 0x28001, 1, true);
    put(BASE + 0x5a8, 8, 79);
    scan(&c, false);
    REQUIRE(envelopes == 5 && !sent[4].v[0].target && sent[4].v[0].target_kind == CS_FREE);
    /* A KO while a shot is queued cannot yield a new homing target.
       No substitution with the survivor on capture or delivery. */
    REQUIRE(target_handle(&c, CS_PILOT) == 72 && target_handle(&c, CS_PARTNER) == 71);
    c.down = true;
    REQUIRE(target_handle(&c, CS_PILOT) == 72 && target_handle(&c, CS_PARTNER) == UINT64_MAX);
    group(0, 77, 0x2c001, 1, true);
    scan(&c, false);
    REQUIRE(envelopes == 6 && sent[5].v[0].target_kind == CS_FREE && !sent[5].v[0].target);
    c.down = false;
    c.peer_down = true;
    REQUIRE(target_handle(&c, CS_PILOT) == UINT64_MAX && target_handle(&c, CS_PARTNER) == 71);
    group(0, 77, 0x30001, 1, true);
    put(BASE + 0x5a8, 8, 72);
    scan(&c, false);
    REQUIRE(envelopes == 7 && sent[6].v[0].target_kind == CS_FREE && !sent[6].v[0].target);
    REQUIRE(state.unlocked == 2);
    c.peer_down = false;
    /* Never feed a fresh shot into a group with the wrong retained lock. */
    put(BASE + 0x434, 1, 9);
    put(BASE + 0x41c, 4, nr_source_tag(bot.series));
    ShotLocal same_target = {.kind = 2, .target = 72};
    REQUIRE(group_match(test_read, 0x44000, 77, bot.series, &allow, &same_target));
    same_target.target = 71;
    REQUIRE(!group_match(test_read, 0x44000, 77, bot.series, &allow, &same_target));
    same_target.kind = CS_FREE;
    REQUIRE(!group_match(test_read, 0x44000, 77, bot.series, &allow, &same_target));
    REQUIRE(!pilot_targets);
    c.host = false;
    group(0, 71, 0x34001, 1, true);
    scan(&c, false);
    scan(&c, false);
    REQUIRE(pilot_targets == 1);
    c.host = true;
    arrival_tests(&sent[1].v[0], &bot);
    delivery_cases(&sent[1].v[0], &bot);
    resurvey_cases();
    cy_check_orders(&s, &bot);
    effect_owner_cases(bot);
    pilot_core_cases(s);
    printf("%u role-normalized NPC shadow claims, crossed pilot/rack/target-kind conflicts, KO ray "
           "fallback and no stale group lock.\n",
           matched);
    puts("PASS shot scanner: full key reuse, moving rack + lock, target-only objective, active "
         "local binding, role gating, duplicate and stale NPC shots");
    return 0;
}
