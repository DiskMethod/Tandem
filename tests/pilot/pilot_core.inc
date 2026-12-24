/* One expansion activation, two legitimate stages, no NPC.
   The stock submission test double counts independent projection calls.
   Deliberately do not infer hits, actual animation or visible lifetime. */
static unsigned pc_source, pc_owned, pc_native;

static void pc_note(const char *name, int64_t a, int64_t b, int64_t d) {
    if (!strcmp(name, "pilot.core-source")) {
        REQUIRE(a > 0 && td_core_action((int32_t)b) && d);
        ++pc_source;
    }
    if (!strcmp(name, "pilot.core-owned")) {
        REQUIRE(a > 0 && td_core_action((int32_t)b) && d);
        ++pc_owned;
    }
    if (!strcmp(name, "pilot.core-local")) {
        REQUIRE(a > 0 && td_core_action((int32_t)b) && d);
        ++pc_native;
    }
}

static void pc_begin(bool host) {
    cy_attempt();
    c.host = host;
    c.report = pc_note;
    pc_source = pc_owned = pc_native = 0;
    pilot_expansion[0] = pilot_expansion[1] = true;
}

static void pc_table(int32_t behavior, int32_t bullet) {
    unsigned b = table(0x1b, 722, 208, PC_BEHAVIOR, (unsigned)behavior);
    put(b + 13, 1, 1);
    put(b + 16, 4, (unsigned)bullet);
    unsigned p = table(0x19, 568, 888, PC_BULLET, (unsigned)bullet);
    put(p + 4, 4, (unsigned)bullet);
}

static inline void pilot_core_cases(CShot pilot) {
    unsigned submissions = 0, receipts = 0;
    for (unsigned host = 0; host < 2; host++)
        for (unsigned alternate = 0; alternate < 2; alternate++) {
            pc_begin(host);
            for (unsigned j = 0; j < 2; j++) {
                CShot x = pilot;
                x.serial = x.series = 1 + j;
                x.behavior = 170000010 + 100 * (int)alternate - 10 * (int)j;
                int32_t bullet = j ? 70000001 : 70000010;
                x.slot = 13;
                x.match = cs_tag(x.behavior, bullet);
                pc_table(x.behavior, bullet);
                CSalvo f = {.to = c.epoch, .version = CS_VERSION, .count = 1, .v = {x}};
                REQUIRE(cs_valid(&x));
                REQUIRE(launch_timed(&c, CP_LAUNCH, &f, cs_bytes(1), c.now + 22, c.now, 4000));
                REQUIRE(launch_timed(&c, CP_LAUNCH, &f, cs_bytes(1), c.now + 22, c.now, 4000));
                REQUIRE(state.n == 1);
                launch_tick(&c);
                c.now += 33;
                launch_tick(&c);
                REQUIRE(!state.n && state.rx == j + 1 && !state.blocked && !state.discarded);
            }
            submissions += calls;
            receipts += pc_owned;
        }
    printf("Pilot expansion: 2 roles x 2 variants x 2 stages: %u independent submissions, %u graph "
           "decisions.\n",
           submissions, receipts);
    REQUIRE(!submissions && receipts == 8);
    /* Observe, don't submit, a peer-owned physical group. The local
       pilot can use the very same expansion without consuming that
       observation. Stale groups at entry never count as new. */
    for (unsigned host = 0; host < 2; host++) {
        pc_begin(host);
        const int32_t behavior = 170000010, bullet = 70000010;
        pc_table(behavior, bullet);
        unsigned prev = envelopes;
        put(MANAGER + 0x28, 8, BASE);
        group(0, 72, 0x4001, 1, false);
        put(BASE + 0x480, 4, behavior);
        put(BASE + 0x484, 4, bullet);
        scan(&c, true);
        scan(&c, false);
        REQUIRE(!pc_native && !pc_source && envelopes == prev);
        put(BASE + 0x18, 8, 0x8001);
        scan(&c, false); /* torn: still old in pool */
        REQUIRE(!pc_native);
        put(POOL + SHOT_BYTES + 8, 8, 0x8001);
        scan(&c, false);
        scan(&c, false);
        REQUIRE(pc_native == 1 && !pc_source && envelopes == prev);
        group(0, 71, 0xc001, 1, false);
        put(BASE + 0x480, 4, behavior);
        put(BASE + 0x484, 4, bullet);
        scan(&c, false);
        scan(&c, false);
        REQUIRE(pc_source == 1 && pc_native == 1 && envelopes == prev + 1);
        CShot x = sent[prev].v[0];
        REQUIRE(x.actor == CS_PILOT && x.behavior == behavior && !calls);
        pilot_expansion[1] = false;
        REQUIRE(receive_one(&c, &x) == CS_NO_PERMIT && !pc_owned && !calls);
        pilot_expansion[1] = true;
        x.match ^= 1;
        REQUIRE(receive_one(&c, &x) == CS_NO_PERMIT && !pc_owned && !calls);
        x.match ^= 1;
        c.peer_down = true;
        REQUIRE(receive_one(&c, &x) == CS_WRONG_OWNER && !pc_owned && !calls);
        c.peer_down = false;
        REQUIRE(receive_one(&c, &x) == CS_GRAPH_OWNED && pc_owned == 1 && !calls);
        c.report = NULL;
        REQUIRE(receive_one(&c, &x) == CS_GRAPH_OWNED && !calls);
        c.report = pc_note;
        /* The normal projectile following the graph-owned release
           must still enter the usual submission path, on either side. */
        pc_table(130210000, 30210000);
        REQUIRE(receive_one(&c, &pilot) == NF_ACCEPTED && calls == 1 && pc_owned == 1);
    }
    puts("Pilot expansion: real scanner, native group readback, no echo, wrong equipment, invalid "
         "tag, down, no logger, ordinary shot.");
    pilot_expansion[0] = pilot_expansion[1] = false;
    c.report = drop_report;
}
