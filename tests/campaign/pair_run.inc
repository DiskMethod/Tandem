/* Synthetic two-pilot sequence with unequal loading times, delayed input, packet loss and both role
 * assignments. */
static void paired_run_test(void) {
    const uint32_t roof = 0x32000000, entry = 0x0a000000;
    for (unsigned iteration = 0; iteration < 12; iteration++) {
        unsigned early = iteration & 1, other = !early;
        bool knocked = iteration & 2;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 2801 * (iteration + 7);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 80213 + iteration * 11 + i, !i, clock_ms));
        }
        travel(5000, 0, 0);
        assert(rigs[0].cache.me.duo.armed && rigs[1].cache.me.duo.armed);
        enter(&rigs[early], 2010, early);
        travel(12000 + 300 * iteration, 0, 0);
        assert(rigs[early].controls.waiting);
        enter(&rigs[other], 2010, other);
        travel(1700, 0, 0);
        assert(admitted(0) && admitted(1));
        /* An early movie must not start on one side or pause the pilot
           who still has to approach it. */
        for (unsigned n = 0; n < 250; n++) {
            assert(preplay_at(early, 10000020, rigs[early].c.now));
            travel(20, 0, 0);
        }
        assert(!rigs[other].controls.waiting);
        bool open[2] = {false, false};
        for (unsigned n = 0; n < 100; n++) {
            for (unsigned i = 0; i < 2; i++)
                if (!open[i])
                    open[i] = !preplay_at(i, 10000020, rigs[i].c.now);
            travel(20, 0, 0);
            if (open[0] && open[1])
                break;
        }
        assert(open[0] && open[1]);
        put32(rigs[early].movie_data, 0x150, 0);
        travel(1500, 0, 0);
        assert(rigs[early].controls.waiting && !rigs[other].controls.waiting);
        put32(rigs[other].movie_data, 0x150, 0);
        travel(1500, 0, 0);
        assert(!rigs[early].controls.waiting && !rigs[other].controls.waiting);
        /* Only one side activates the door. */
        assert(input(other, ASSET_BUTTON, true));
        travel(800, 0, 0);
        assert(input(early, ASSET_BUTTON, false));
        assert(!input(early, ASSET_BUTTON, false));
        load_pad();
        travel(600, 0, 0);
        rigs[other].state.xyz1000[0] = 1500000;
        if (knocked)
            rigs[other].c.down = true;
        const unsigned board_tick = 480 + iteration * 10;
        unsigned departed[2] = {0, 0};
        for (unsigned n = 0; n < 740; n++) {
            if (n == board_tick && !knocked)
                rigs[other].state.xyz1000[0] = 0;
            for (unsigned i = 0; i < 2; i++) {
                if (!departed[i] && input(i, ACCESS_DONE, i == early && !n)) {
                    assert(knocked || n >= board_tick);
                    departed[i] = n + 1;
                }
            }
            travel(20, 0, 0);
            if (departed[0] && departed[1])
                break;
        }
        assert(departed[0] && departed[1]);
        if (knocked)
            assert(departed[other] < departed[early]);
        assert(!input(early, ACCESS_DONE, true) && !input(other, ACCESS_DONE, false));
        travel(500, 0, 0);
        assert(rigs[0].cache.me.boarding_stage == BOARDING_DEPARTED
               && rigs[1].cache.me.boarding_stage == BOARDING_DEPARTED);
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            set_checkpoint(f, 910);
            f->c.scene = roof;
            put32(f->flow, 0xeb0, roof);
        }
        travel(1200, 0, 0);
        if (knocked) {
            assert(rigs[other].c.down && !rigs[early].c.down);
            select_rig(other);
            assert(story_recovery(&active->c) == 910);
            rigs[other].c.down = false; /* separate life/landing fixture */
        }
        travel(1200, 0, 0);
        rigs[early].c.down = true;
        travel(33000, 0, 0);
        assert(!rigs[0].retries && !rigs[1].retries);
        rigs[other].c.down = true;
        travel(2700, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].defeats == 1 && !rigs[i].retries);
        travel(4100, CAMPAIGN_RETRY, CAMPAIGN_RETRY);
        assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
        /* AC6 accepts but never loads. Both must escape to the menus;
           retry on different screens 7.5s apart with a bad first origin. */
        travel(9000, 0, 0);
        assert(rigs[0].controls.waiting && rigs[1].controls.waiting);
        for (unsigned i = 0; i < 2; i++) {
            unsigned side = i ? other : early;
            unseat(side);
            travel(i ? 2420 : 2080, 0, 0);
            enter(&rigs[side], 2010, 4 + side);
            rigs[side].c.scene = roof;
            rigs[side].state.xyz1000[0] = 8821620;
            travel(40, 0, 0);
            rigs[side].state.xyz1000[0] = -117000;
            travel(i ? 1850 : 5360, 0, 0);
            if (!i)
                assert(!admitted(0) && !admitted(1));
        }
        assert(admitted(0) && admitted(1));
        /* Different restart choices; only the second pilot retries again. */
        unseat(0);
        unseat(1);
        travel(1800, 0, 0);
        for (unsigned i = 0; i < 2; i++) {
            enter(&rigs[i], 2010, 8 + i);
            rigs[i].c.scene = i ? entry : roof;
            rigs[i].state.xyz1000[0] = i ? 117620 : -117000;
        }
        travel(2400, 0, 0);
        assert(!admitted(0) && !admitted(1));
        unseat(0);
        travel(1400, 0, 0);
        enter(&rigs[0], 2010, 11);
        rigs[0].c.scene = entry;
        rigs[0].state.xyz1000[0] = 117804;
        travel(2100, 0, 0);
        assert(admitted(0) && admitted(1) && rigs[0].retries == 1 && rigs[1].retries == 1);
    }
    puts("12 simulated sequences with loss from title through movie, door, living or KO travel, "
         "shared CP, wipe and unequal native retries");
}
