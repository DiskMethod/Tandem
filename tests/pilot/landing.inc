static void fresh_terrain(unsigned role, unsigned choice) {
    ++c.epoch;
    c.host = role;
    c.down = true;
    c.peer_down = false;
    c.synced = true;
    c.scene = c.peer_scene = 0x32000000;
    c.image = TEST_RVA;
    passage = 0;
    ground = paused = blocked = movie = changed_cell = defer = block_recent = false;
    memset(state.xyz1000, 0, sizeof(state.xyz1000));
    memset(state.candidate_xyz, 0, sizeof(state.candidate_xyz));
    memset(c.peer_xyz, 0, sizeof(c.peer_xyz));
    scenario = choice;
    floor_y = 0;
    rays = 0;
}

static void terrain_cases(void) {
    static const unsigned refuse[] = {
        F_DROP,    F_CLIFF, F_CEILING, F_CROSSBAR, F_STEEP,       F_BUMP,     F_SIDE,   F_GARBAGE,
        F_INVALID, F_SWAP,  F_OWNER,   F_LOST,     F_OTHER_FLOOR, F_OVERHANG, F_METHOD, F_NATIVE};
    for (unsigned role = 0; role < 2; role++) {
        for (unsigned j = 0; j < sizeof refuse / sizeof *refuse; j++) {
            fresh_terrain(role, refuse[j]);
            unsigned before = moved;
            assert(!step(910, 150, 200000, c.now - 650));
            assert(moved == before && rays <= 16);
            /* Terrain unavailable or faulted. No placement at an unknown
               address, even on a timeout. Recovery can still proceed. */
            assert(step(910, 150, 200000, c.now - 4100));
            assert(moved == before);
        }
        fresh_terrain(role, F_CLEAR);
        unsigned before = moved;
        assert(!step(0, 151, 200000, 0));
        assert(!step(911, 151, 200000, c.now - 800) && !rays);
        assert(step(910, 151, 200000, c.now - 800));
        assert(moved == before + 1 && rays == 15 && state.xyz1000[1] == 250
               && abs(state.xyz1000[0] - 221000) <= 1 && arrival.recovery.source == 2);
        ++leader.handle;
        state.xyz1000[0] = 0;
        assert(!step(910, 151, 200000, c.now - 1000) && moved == before + 1);
        fresh_terrain(role, F_CLEAR);
        assert(step(910, 152, 15000, c.now - 1000) && !rays);
        state.xyz1000[1] = -10000;
        assert(step(910, 153, 15000, c.now - 1000) && rays == 15 && moved == before + 2);
        fresh_terrain(role, F_CLEAR);
        blocked = true;
        assert(!step(910, 154, 200000, c.now - 500));
        unsigned reads = rays;
        for (unsigned i = 0; i < 60; i++) {
            c.now++;
            assert(!recovery_landing(&c, 154, 910, c.now - 650));
        }
        assert(reads == rays && moved == before + 2);
        blocked = false;
        changed_cell = true;
        assert(!step(910, 154, 200000, c.now - 850));
        changed_cell = false;
        state.candidate_xyz[2] = 49000;
        assert(!step(910, 154, 200000, c.now - 900));
        state.candidate_xyz[2] = 0;
        assert(step(910, 154, 200000, c.now - 1100));
        assert(moved == before + 3);
        fresh_terrain(role, F_ANCHOR);
        assert(!step(910, 155, 200000, c.now - 500));
        for (unsigned i = 0; i < 2; i++)
            assert(!step(910, 155, 248000, c.now - 1000));
        assert(step(910, 155, 248000, c.now - 1300));
        assert(moved == before + 4 && arrival.recovery.source == 3
               && abs(state.xyz1000[0] - 200000) <= 1);
        fresh_terrain(role, F_CLEAR);
        c.down = false;
        passage = 530;
        floor_y = 78.f;
        state.candidate_xyz[1] = c.peer_xyz[1] = 78000;
        state.candidate_xyz[0] = 200000;
        c.peer_xyz[0] = 187000;
        for (unsigned i = 0; i < 30; i++) {
            scenario = i < 26 ? F_AIR : F_FAR;
            c.now += 100;
            player_ascent(&c);
        }
        assert(moved == before + 4 && !rays);
        scenario = F_CLEAR;
        c.now += 100;
        player_ascent(&c);
        assert(moved == before + 5 && rays == 15 && state.xyz1000[1] == 78250);
        for (unsigned i = 0; i < 32; i++) {
            c.now += 100;
            state.xyz1000[1] = 0;
            player_ascent(&c);
        }
        assert(moved == before + 5);
    }
    puts("PASS terrain: 32 refusals; both roles stationary, ascent, stale handle, contact, "
         "adjacent floor, occupancy and checkpoint anchor");
}
