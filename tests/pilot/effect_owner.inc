/* Two different locally resolved behavior rows, independent of whether
   both births reused the same muzzle. The table and bullet are fixtures. */
static void expansion_table(unsigned variant) {
    REQUIRE(variant < 2);
    core_fixture = 170000010 + 100 * (int32_t)variant;
    emitter = WE_AC;
    unsigned b = table(0x1c, 3069, 208, NPC_BEHAVIOR, (unsigned)core_fixture);
    unsigned bytes = b + 208 - NPC_BEHAVIOR;
    unsigned index = NPC_BEHAVIOR + ((bytes + 15) & ~15u);
    put(index + 3067 * 8, 4, (unsigned)core_fixture - 10);
    put(NPC_BEHAVIOR + 64 + 24 * 3067, 4, (unsigned)core_fixture - 10);
    put(NPC_BEHAVIOR + 72 + 24 * 3067, 8, bytes - 416);
    for (unsigned j = 0; j < 2; j++) {
        put(b - j * 208 + 13, 1, 1);
        put(b - j * 208 + 16, 4, 40001010);
    }
    table(0x1a, 2539, 888, NPC_BULLET, 40001010);
}

static CShot core_stage(CShot base, unsigned j, unsigned kind, uint32_t serial, bool peer) {
    base.behavior = core_fixture - 10 * (int32_t)j;
    base.dummy = 11300;
    base.slot = 13;
    base.serial = base.series = serial;
    base.target_kind = kind;
    if (kind == CS_GROUND) {
        base.flags = CS_AIM;
        base.bone = -1;
        base.target = 0;
        memset(base.joint, 0, sizeof base.joint);
    } else
        base.target = peer ? CS_PARTNER : CS_PILOT;
    base.match = cs_tag(base.behavior, 40001010);
    REQUIRE(cs_valid(&base));
    return base;
}

static void core_stages(CShot base) {
    for (unsigned i = 0; i < 8; i++) {
        expansion_table(i / 4);
        cy_attempt();
        cy_reset();
        base.order = (UINT64_C(41) << 32) | 608;
        CShot stage[2];
        for (unsigned k = 0; k < 2; k++) {
            stage[k] = core_stage(base, k, (i & (1u << k)) ? 5 : 3, 18 + k, true);
            CShot seen = core_stage(base, k, 3, 18 + k, false);
            remember(&seen, c.now);
        }
        REQUIRE(receive_one(&c, stage + 1) == NF_ACCEPTED);
        REQUIRE(!state.observed[0].used && state.observed[1].used);
        REQUIRE(receive_one(&c, stage) == NF_ACCEPTED);
        REQUIRE(state.native_pairs == 2 && !calls);
        REQUIRE((cy_missing(&c, stage) & 3) == 3);
        c.now += 250;
        REQUIRE(receive_one(&c, stage) == CS_GRAPH_OWNED && !calls);
    }
    price_fixture(base);
}

/* Model two distinct releases, not two copies of the same message.
   The submission test double counts requests; none of these are hits. */
static inline void effect_owner_cases(CShot native) {
    volley_trials(native);
    core_stages(native);
    uint64_t entry = (UINT64_C(7) << 32) | 678;
    for (unsigned core = 0; core < 2; core++)
        for (unsigned tagged = 0; tagged < 2; tagged++)
            for (unsigned same = 0; same < 2; same++)
                for (unsigned delay = 0; delay < 5; delay++) {
                    cy_attempt();
                    cy_playing = entry;
                    emitter = WE_AC;
                    core_fixture = core ? 170000010 : 0;
                    native.behavior = core ? core_fixture : 13001;
                    native.match = cs_tag(native.behavior, 40001010);
                    native.slot = core ? 13 : 3;
                    native.order = tagged ? entry : 0;
                    unsigned b = table(0x1c, 3069, 208, NPC_BEHAVIOR, (unsigned)native.behavior);
                    put(b + 13, 1, 1);
                    put(b + 16, 4, 40001010);
                    table(0x1a, 2539, 888, NPC_BULLET, 40001010);
                    unsigned lag = delay == 4 ? 1000 : delay * 17;
                    for (unsigned t = 0; t <= 170; t += 17) {
                        if (t == 0 || t == 34) {
                            CShot peer = native;
                            peer.serial = peer.series = 1 + t / 34;
                            peer.dummy = 11300 + (!same && t == 34);
                            peer.target = CS_PARTNER;
                            CSalvo f = {
                                .version = CS_VERSION, .to = c.epoch, .count = 1, .v = {peer}};
                            REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), c.now));
                            REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), c.now));
                        }
                        if (t == lag || t == lag + 34) {
                            CShot seen = native;
                            seen.dummy = 11300 + (!same && t > lag);
                            remember(&seen, c.now);
                        }
                        launch_tick(&c);
                        c.now += 17;
                    }
                    REQUIRE(!state.n && state.rx == 2 && !state.blocked && !state.lost);
                    unsigned matches = delay == 4 ? 0 : 2;
                    REQUIRE(state.collapsed == matches && calls == (core ? 0 : 2 - matches));
                    REQUIRE(state.native_pairs == (core ? matches : 0)
                            && state.native_missing == (core ? 2 - matches : 0));
                    REQUIRE(state.observed[0].used == (matches > 0)
                            && state.observed[1].used == (matches > 1));
                }
    /* New orders and changed targets are not evidence for earlier ones.
       Both legitimate core stages and a later activation remain distinct. */
    cy_attempt();
    native.order = entry;
    native.target_kind = CS_GROUND;
    native.target = 0;
    native.bone = -1;
    native.flags = CS_AIM;
    memset(native.joint, 0, sizeof native.joint);
    CShot remote = native;
    for (unsigned k = 0; k < 3; k++)
        remote.front[k] = -remote.front[k];
    REQUIRE(cs_valid(&native) && cs_valid(&remote));
    remember(&native, c.now);
    REQUIRE(receive_one(&c, &remote) == NF_ACCEPTED && state.diverged == 1);
    remote.order += UINT64_C(1) << 32;
    remember(&native, c.now);
    REQUIRE(receive_one(&c, &remote) == CS_GRAPH_OWNED && !calls && state.native_missing == 1);
    REQUIRE(receive_one(&c, &native) == NF_ACCEPTED && state.native_pairs == 2 && !calls);
    emitter = WE_EXPIRED;
    REQUIRE(receive_one(&c, &native) == CS_NO_PERMIT && !calls);
    emitter = WE_ORDINARY;
    REQUIRE(receive_one(&c, &native) == NF_ACCEPTED && calls == 1);
    core_fixture = 0;
    cy_playing = 0;
    unsigned b = table(0x1c, 3069, 208, NPC_BEHAVIOR, 13001);
    put(b + 13, 1, 1);
    put(b + 16, 4, 40001010);
    cy_attempt();
    /* No matching actuator and no label: the first authorized visit
       must supply a normal missing shot. This is not a blanket delay. */
    CShot ordinary = native;
    ordinary.behavior = 13001;
    ordinary.slot = 3;
    ordinary.order = 0;
    ordinary.match = cs_tag(13001, 40001010);
    ordinary.serial = ordinary.series = 1;
    CSalvo now = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {ordinary}};
    REQUIRE(launch_receive(&c, CP_LAUNCH, &now, cs_bytes(1), c.now));
    launch_tick(&c);
    REQUIRE(calls == 1 && !state.n && !state.checked_next);
    cy_attempt();
    puts("Effects: 40 two-release schedules, distinct actions, no core replay, ordinary fallback "
         "intact.");
}
