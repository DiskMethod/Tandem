static void volley_table(void) {
    emitter = WE_VOLLEY;
    unsigned b = table(0x1c, 3069, 208, NPC_BEHAVIOR, 121000006);
    unsigned bytes = b + 208 - NPC_BEHAVIOR, index = NPC_BEHAVIOR + ((bytes + 15) & ~15u);
    for (unsigned k = 0; k < 7; k++) {
        unsigned key = 121000006 - k;
        put(index + (3068 - k) * 8, 4, key);
        put(NPC_BEHAVIOR + 64 + 24 * (3068 - k), 4, key);
        put(NPC_BEHAVIOR + 72 + 24 * (3068 - k), 8, bytes - (k + 1) * 208);
        put(b - 208 * k + 13, 1, 1);
        put(b - 208 * k + 16, 4, 40001010);
    }
}

static CShot volley_shot(CShot base, unsigned first, unsigned i) {
    base.behavior = 121000000 + i;
    base.dummy = 11300;
    base.slot = 0;
    base.hand = 0;
    base.target_kind = CS_GROUND;
    base.bone = -1;
    base.target = 0;
    base.flags = CS_AIM;
    memset(base.joint, 0, sizeof base.joint);
    base.serial = base.series = first + i;
    base.match = cs_tag(base.behavior, 40001010);
    REQUIRE(cs_valid(&base));
    return base;
}

static void volley_turn(CShot base, unsigned first, const unsigned *frames, unsigned lag,
                        unsigned here, unsigned drop) {
    cy_attempt();
    cy_reset();
    volley_table();
    graph_reads = 0;
    unsigned expected = 0;
    for (unsigned t = 0; t <= 300; t++) {
        c.now = 5000 + t;
        bool activity = false;
        for (unsigned j = 0; j < 7; j++) {
            CShot s = volley_shot(base, first, j);
            if (t == frames[j]) {
                CSalvo note = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {s}};
                REQUIRE(launch_receive(&c, CP_LAUNCH, &note, cs_bytes(1), c.now));
                REQUIRE(launch_receive(&c, CP_LAUNCH, &note, cs_bytes(1), c.now));
                activity = true;
            }
            if (t == frames[j] + lag && (here & (1u << j))) {
                remember(&s, c.now);
                ++expected;
                activity = true;
            }
        }
        if (drop && t >= drop)
            emitter = WE_AC;
        if (activity || !(t % 17))
            launch_tick(&c);
    }
    REQUIRE(!state.n && !state.proofs && !calls && state.rx == first + 6 && !state.lost
            && !state.discarded);
    REQUIRE(graph_reads == 7);
    REQUIRE(!state.native_missing && !state.native_pairs);
    if (!drop)
        REQUIRE(state.rack_pairs == expected && state.rack_missing == 7 - expected);
}

static void proof_load(CShot base) {
    cy_attempt();
    cy_reset();
    volley_table();
    graph_reads = 0;
    for (unsigned i = 0; i < CS_PROOFS + 1; i++) {
        CShot s = volley_shot(base, 143 + i - i % 7, i % 7);
        s.series = 12; /* queue pressure, no local births, one series */
        CSalvo note = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {s}};
        REQUIRE(launch_receive(&c, CP_LAUNCH, &note, cs_bytes(1), c.now));
    }
    launch_tick(&c);
    REQUIRE(state.proofs == CS_PROOFS && state.n == 1 && !calls);
    c.now++;
    launch_tick(&c);
    REQUIRE(!state.n && state.proof_gaps == 1 && !calls && graph_reads == CS_PROOFS + 1);
    /* A genuine missing shot on the same series has no dependency
       on diagnostics, even with a full proof table and a stowed rack. */
    unsigned b = table(0x1c, 3069, 208, NPC_BEHAVIOR, 13001);
    put(b + 13, 1, 1);
    put(b + 16, 4, 40001010);
    base.serial = 500;
    base.series = 12;
    base.behavior = 13001;
    base.slot = 3;
    base.match = cs_tag(base.behavior, 40001010);
    base.order = 0;
    cy_playing = 0;
    CSalvo note = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {base}};
    REQUIRE(launch_receive(&c, CP_LAUNCH, &note, cs_bytes(1), c.now));
    launch_tick(&c);
    REQUIRE(calls == 1 && state.proofs == CS_PROOFS && !state.n);
    c.now += 116;
    launch_tick(&c);
    REQUIRE(graph_reads == CS_PROOFS + 1 && !state.proofs && !state.n && calls == 1);
    REQUIRE(state.rack_missing == CS_PROOFS && !state.native_missing);
    cy_attempt();
    cy_reset();
    volley_table();
    CShot first = volley_shot(base, 81, 0);
    note.v[0] = first;
    REQUIRE(launch_receive(&c, CP_LAUNCH, &note, cs_bytes(1), c.now));
    launch_tick(&c);
    REQUIRE(state.proofs == 1 && !state.n);
    c.now += 20;
    interrupt_queue(&c, false);
    REQUIRE(!state.proofs && state.proof_gaps == 1 && !state.rack_missing);
    remember(&first, c.now);
    launch_tick(&c);
    REQUIRE(!calls && !state.observed[0].used && !state.rack_pairs);
    puts("Graph proof: one inspection per stage. Full observation queue never stalls the next "
         "shot.");
}

static void volley_trials(CShot base) {
    proof_load(base);
    const unsigned ticks[] = {0, 0, 34, 67, 67, 100, 100};
    for (unsigned m = 0; m < 128; m++)
        volley_turn(base, 143, ticks, 34, m, 0);
    volley_turn(base, 143, ticks, 0, 0, 101); /* no late reclassification */
    cy_attempt();
    cy_reset();
    CShot s = volley_shot(base, 143, 0);
    REQUIRE(emitter == WE_AC && receive_one(&c, &s) == NF_ACCEPTED && calls == 1);
    emitter = WE_ORDINARY;
    REQUIRE(receive_one(&c, &s) == NF_ACCEPTED && calls == 2);
    puts("Volley: 128 subsets of seven births, stale rack, missing qualification and ordinary "
         "non-AC.");
}
