static void gauge_test(void) {
    prepare_pad();
    put8(rigs[0].component, 0x3c, 1);
    for (unsigned j = 0; j < 3; j++) {
        put32(rigs[0].component, 0x30, 111 - j * 9);
        input(0, ACCESS_DONE, false);
        input(1, ACCESS_DONE, false);
        cycle(0, 0);
        assert(rigs[0].out.gauge.rule && !rigs[1].out.gauge.rule);
    }
    assert(!rigs[0].pulses && rigs[1].pulses == 1); /* unconsumed requests cannot replay */
    put8(rigs[1].component, 0x3d, 0);
    put32(rigs[1].component, 0x30, 110);
    put8(rigs[1].component, 0x3c, 1);
    input(0, ACCESS_DONE, false);
    input(1, ACCESS_DONE, false);
    cycle(0, 0);
    assert(rigs[1].pulses == 2 && !rigs[1].out.gauge.rule);
    rigs[1].state.xyz1000[0] = 81000;
    for (unsigned n = 0; n < 320; n++) {
        assert(!input(0, ACCESS_DONE, true) && !input(1, ACCESS_DONE, false));
        cycle(n == 15 ? CAMPAIGN_DECLINE : 0, 0);
    }
    rigs[1].state.xyz1000[0] = 0;
    rigs[0].state.xyz1000[0] = 81000;
    spin(4);
    assert(!input(1, ACCESS_DONE, false) && !input(0, ACCESS_DONE, true));
    rigs[0].state.xyz1000[0] = 0;
    spin(4);
    assert(input(1, ACCESS_DONE, false) && !input(1, ACCESS_DONE, false));
    assert(input(0, ACCESS_DONE, true) && !input(0, ACCESS_DONE, true));
    spin(5);
    assert(!input(1, ACCESS_DONE, false) && !input(0, ACCESS_DONE, false));
    puts("Access: shrinking meter, request ownership, no echo, deferred travel gate");
}

static void handoff_test(void) {
    flight(4030);
    assert(contract(4030)->follow == 4200 && !contract(4035)->follow && !contract(4100)->follow);
    rigs[0].c.world = false;
    rigs[0].state.selection = 4200;
    spin(4);
    assert(!rigs[0].cache.me.plan.kind && !rigs[1].cache.me.plan.kind);
    enter(&rigs[0], 4200, 10);
    rigs[0].state.selection = UNKNOWN;
    spin(3);
    assert(!admitted(0) && strstr(story_status(), "continuing directly"));
    enter(&rigs[1], 4200, 11);
    spin(3);
    assert(admitted(0) && admitted(1) && !rigs[0].launches && !rigs[1].launches);
    rigs[1].c.linked = false;
    spin(25);
    assert(!admitted(1) && !admitted(0) && !bridge.active);
    rigs[1].c.linked = true;
    spin(6);
    assert(admitted(1) && admitted(0));
    puts("handoff: 4030 story only, no extra warp, one-sided loss, same-room reconnect");
}
