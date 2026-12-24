/* The body streaming the scene is not a recovery request. Run both
   host roles with real collision queries against the synthetic map. */
static void spectate(unsigned steps, int x) {
    while (steps--) {
        assert(!step(0, 721, x, 0));
        player_spectator(&c);
        assert(!arrival.spent && !arrival.settled && !arrival.requested.when);
        assert(!arrival.recovery.samples && c.down);
    }
}

static void spectator_ground_cases(void) {
    for (unsigned role = 0; role < 2; role++) {
        fresh_terrain(role, F_CLEAR);
        unsigned before = moved;
        watching = 721;
        paired_view = false;
        spectate(16, 817000);
        paired_view = true;
        watching = 720; /* a camera from an earlier knockout */
        spectate(16, 817000);
        watching = 721;
        c.peer_down = true;
        spectate(16, 817000);
        c.peer_down = false;
        movie = true;
        spectate(16, 817000);
        movie = false;
        paused = true;
        spectate(16, 817000);
        paused = false;
        c.peer_scene++;
        spectate(16, 817000);
        c.peer_scene--;
        spectate(16, 90000);
        assert(moved == before && rays == 0);
        blocked = true;
        spectate(18, 817000);
        blocked = false;
        scenario = F_DROP;
        spectate(18, 817000);
        scenario = F_CLEAR;
        changed_cell = true;
        spectate(18, 817000);
        assert(moved == before);
        changed_cell = false;
        spectate(18, 817000);
        assert(moved == before + 1 && state.xyz1000[0] <= 817000 && state.xyz1000[0] > 755000
               && !arrival.stream.pending.when);
        spectate(40, 817000);
        assert(moved == before + 1);
        /* The normal checkpoint placement still has its own full ticket. */
        assert(step(910, 721, 1050000, c.now - 500));
        assert(moved == before + 2 && arrival.spent && arrival.settled);
        player_spectator(&c);
        assert(moved == before + 2);

        fresh_terrain(role, F_CLEAR);
        waiting = true;
        spectate(16, 90000);
        waiting = false;
        assert(moved == before + 3 && !arrival.stream.pending.when);
        fresh_terrain(role, F_CLEAR);
        defer = true;
        spectate(70, 817000);
        assert(moved == before + 4 && arrival.stream.failed);
        defer = false;
        c.down = false;
        player_spectator(&c);
        assert(moved == before + 4);
    }
    puts("Spectator ground: live KO only, local terrain, same cell, bounded readback, separate "
         "recovery.");
}
