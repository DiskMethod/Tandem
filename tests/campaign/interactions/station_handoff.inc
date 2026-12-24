/* The partner can already have acted on phase two when our next
   sample loses its view of the guest. A movie may keep that sample
   unavailable until our copy starts. Only a prior offer for this handle
   can complete this transaction. */
static void supply_handoff_test(void) {
    unsigned completed = 0, refused = 0;
    for (unsigned side = 0; side < 2; side++)
        for (unsigned mode = 0; mode < 5; mode++) {
            unsigned early = !side;
            stations_ready(564);
            station_idle(5);
            assert(!station_call(side, true) && !station_call(early, true));
            for (unsigned j = 0; j < 4; j++)
                station_tick();
            Fixture *a = rigs + side, *b = rigs + early;
            assert(a->cache.me.supply == 2 && b->cache.me.supply == 2);
            assert(station_call(early, false));
            select_rig(early);
            talk_step(215, 0);
            save_rig();
            b->drops = 2;
            a->c.guest = NULL;
            put32(b->movie_data, 0x150, 3);
            put32(b->item, 0xb8, 1000);
            b->c.world = false;
            station_tick();
            assert(a->cache.me.supply == 1);
            /* Lose the polling site for longer than the 320 ms poll
               lease. The completed side is still in the film. */
            for (unsigned j = 0; j < 32; j++)
                station_tick();
            assert(a->cache.peer.supply == 3 && a->cache.peer.film);
            if (mode == 1) {
                /* Same physical index in a new generation, same ordinal. */
                uint64_t h = ((uint64_t)key(story_map(3011)) << 32) | UINT64_C(0x60100001);
                put64(a->query, 0x28, h);
                put64(a->command, 0x28, h);
                put64(a->device, 8, h);
                put64(a->talks, 0x60, h);
                put64(a->button_row, 16, h);
            } else if (mode == 2) {
                a->c.down = true;
                for (unsigned j = 0; j < 5; j++)
                    station_tick();
                a->c.down = false;
            } else if (mode == 3) {
                ++a->c.epoch;
            } else if (mode == 4) {
                /* The station vanished, although we remember a press. */
                put64(a->objects, 8, 0);
            }
            if (mode)
                assert(!station_call(side, false));
            a->c.guest = &a->guest;
            unsigned count = 0;
            for (unsigned j = 0; j < 14; j++) {
                station_tick();
                bool open = station_call(side, (mode == 1 || mode == 2) && j == 4);
                if (open) {
                    assert(!mode && !count);
                    count++;
                }
            }
            if (!mode) {
                assert(count == 1);
                select_rig(side);
                talk_step(215, 0);
                talk_step(239, 0);
                save_rig();
                select_rig(early);
                talk_step(239, 0);
                save_rig();
                completed++;
            } else {
                assert(!count);
                refused++;
            }
            b->c.world = true;
            put32(b->movie_data, 0x150, 0);
            for (unsigned j = 0; j < 25; j++) {
                station_tick();
                assert(!station_call(side, false));
            }
            if (!mode)
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    assert(story_supply_used(&active->c) == 1 && !story_supply_used(&active->c));
                    save_rig();
                }
        }
    printf("Station handoff: %u late starts, %u stale/KO/epoch/missing refusals, no repeat.\n",
           completed, refused);
}
