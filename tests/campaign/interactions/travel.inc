static void test_spectator_does_not_need_to_board(void) {
    for (unsigned k = 0; k < 2; k++) {
        unsigned pilot = 1 - k;
        prepare_pad();
        rigs[k].c.down = true;
        rigs[k].state.xyz1000[0] = 1400000;
        /* The far pilot need not be rendered in the same streaming cell. */
        rigs[pilot].c.synced = false;
        rigs[pilot].c.guest = NULL;
        rigs[k].c.scene = rigs[pilot].c.peer_scene = 0x32000000;
        spin(4);
        assert(admitted(0) && admitted(1));
        /* A live peer and a working camera aren't evidence that the
           downed game has loaded the event. Never send the survivor
           alone, even if the worker runs past the advice timer. */
        assert(!input(pilot, ACCESS_DONE, true));
        for (unsigned n = 0; n < 95; n++) {
            spin(1);
            assert(!input(pilot, ACCESS_DONE, false));
        }
        assert(!rigs[k].out.boarding_stage && rigs[pilot].out.boarding_stage == BOARDING_PRESENT);
        assert(rigs[pilot].cache.cue == CUE_STALLED_TRANSFER);
        assert(!input(k, ACCESS_DONE, false));
        spin(4);
        assert(rigs[k].out.boarding_stage == BOARDING_BOTH_PRESENT
               && rigs[pilot].out.boarding_stage == BOARDING_BOTH_PRESENT);
        /* The event polls once, gets a permit, then unloads. */
        for (unsigned n = 0; n < 8; n++) {
            assert(!input(pilot, ACCESS_DONE, false));
            spin(1);
        }
        assert(!rigs[k].out.boarding_stage);
        assert(!input(k, ACCESS_DONE, false));
        spin(4);
        assert(!input(pilot, ACCESS_DONE, false));
        assert(input(k, ACCESS_DONE, false));
        /* Device disappears when the first copy starts its local film. */
        rigs[k].c.engine = false;
        rigs[pilot].c.synced = false;
        spin(2);
        assert(input(pilot, ACCESS_DONE, false));
        assert(!input(k, ACCESS_DONE, false) && !input(pilot, ACCESS_DONE, true));
        spin(4);
        assert(rigs[k].c.down && !rigs[pilot].c.down
               && rigs[k].out.boarding_stage == BOARDING_DEPARTED
               && rigs[pilot].out.boarding_stage == BOARDING_DEPARTED && !rigs[k].retries
               && !rigs[pilot].retries);
        prepare_pad();
        rigs[k].forbidden = true;
        for (unsigned n = 0; n < 16; n++) {
            assert(!input(k, ACCESS_DONE, false) && !input(pilot, ACCESS_DONE, true));
            spin(1);
        }
        assert(!rigs[k].out.boarding_stage && rigs[pilot].out.boarding_stage == BOARDING_PRESENT);
        rigs[k].forbidden = false;
        assert(!input(k, ACCESS_DONE, false));
        spin(4);
        assert(input(k, ACCESS_DONE, false));
        rigs[pilot].c.engine = false;
        spin(2);
        assert(input(pilot, ACCESS_DONE, false));
    }
    prepare_pad();
    rigs[0].c.down = rigs[1].c.down = true;
    for (unsigned n = 0; n < 16; n++) {
        assert(!input(0, ACCESS_DONE, true) && !input(1, ACCESS_DONE, true));
        spin(1);
    }
    assert(!rigs[0].out.boarding_stage && !rigs[1].out.boarding_stage);
    prepare_pad();
    rigs[0].c.linked = rigs[1].c.linked = false;
    spin(5);
    assert(!rigs[0].mail.active && rigs[0].mail.listening);
    assert(!input(0, ACCESS_DONE, true));
    assert(input(0, ASSET_BUTTON, true));
    assert(!input(1, ASSET_BUTTON, false) && !input(1, ACCESS_DONE, false));
    rigs[1].state.xyz1000[0] = 120000;
    rigs[0].c.linked = rigs[1].c.linked = true;
    spin(4);
    assert(input(1, ASSET_BUTTON, false));
    for (unsigned j = 0; j < 8; j++) {
        assert(!input(0, ACCESS_DONE, false) && !input(1, ACCESS_DONE, false));
        spin(1);
    }
    rigs[1].state.xyz1000[0] = 0;
    spin(4);
    assert(input(1, ACCESS_DONE, false) && input(0, ACCESS_DONE, false));
    rigs[0].c.linked = false;
    spin(2);
    assert(rigs[0].mail.listening);
    cycle(CAMPAIGN_LEAVE, 0);
    assert(!rigs[0].mail.listening && !rigs[0].mail.active);
    puts("travel: each role, KO passenger, no visitor in cell, one activation, shape veto, outage, "
         "no ride on wipe");
}
