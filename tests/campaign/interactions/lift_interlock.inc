/* Replay the native arm and its independent entrance condition. Test
   both identities, including a single activation under repeated polls. */
static unsigned cabin_rule(void) {
    const Area *a = story_map(2030);
    for (unsigned i = 0; i < a->n_input; i++)
        if (story_lift(sensors + a->input + i))
            return i;
    abort();
}

static bool cabin_press(unsigned pilot, bool original) {
    select_rig(pilot);
    bool result = run_probe(story_map(2030), cabin_rule(), original);
    save_rig();
    return result;
}

static bool cabin_wall(unsigned pilot, bool original, unsigned mutation) {
    select_rig(pilot);
    const Area *a = story_map(2030);
    const LiftGate *g = story_lift(sensors + a->input + cabin_rule());
    uint8_t node[0x60] = {0}, *event = active->sensor_event;
    put64(node, 0, IMAGE + 0x3878b30);
    put32(event, 0x28, story_map_base(a) + g->lock + (mutation == 1));
    put16(event, 0x2c, mutation == 2);
    put32(event, 0x88, key(a) + (mutation == 3 ? 256 : 0));
    put8(node, 0x28, mutation == 4 ? 0 : 1);
    put32(node, 0x2c, story_map_base(a) + g->actor + (mutation == 5));
    put8(node, 0x38, mutation == 6 ? 0 : 1);
    put32(node, 0x40, 0x3f800000 - (mutation == 7));
    put8(node, 0x18, 0xb4 | original);
    share_input((uintptr_t)node, (uintptr_t)event, ACCESS_INT, 0x3878b30, registering);
    assert((node[0x18] & 0xfe) == 0xb4);
    save_rig();
    return (node[0x18] & 1) != 0;
}

static void cabin_setup(void) {
    flight(2030);
    load_pad();
    for (unsigned k = 0; k < 2; k++)
        rigs[k].c.scene = rigs[k].c.peer_scene = 0x321e0000;
    spin(2);
}

static void cabin_wait(unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        for (unsigned k = 0; k < 2; k++) {
            assert(!cabin_wall(k, true, 0));
            assert(!cabin_press(k, false));
        }
        spin(1);
    }
}

static void cabin_ready(void) {
    unsigned j = cabin_rule();
    for (unsigned frame = 0; frame < 18; frame++) {
        if (rigs[0].mail.permit[j] && rigs[1].mail.permit[j])
            return;
        for (unsigned k = 0; k < 2; k++) {
            if (!rigs[k].mail.permit[j])
                assert(!cabin_press(k, false));
            assert(!cabin_wall(k, true, 0));
        }
        spin(1);
    }
    assert(false && "both copies should have a fresh departure");
}

static void cabin_depart(unsigned first) {
    cabin_ready();
    for (unsigned k = 0; k < 2; k++) {
        unsigned pilot = k ^ first;
        assert(!cabin_wall(pilot, true, 0));
        assert(cabin_press(pilot, false));
        assert(cabin_wall(pilot, false, 0));
        assert(!cabin_press(pilot, true));
    }
    spin(3);
    for (unsigned k = 0; k < 2; k++) {
        assert(rigs[k].out.boarding_stage == BOARDING_DEPARTED
               && rigs[k].out.boarding_site == cabin_rule() + 1);
        assert(!rigs[k].retries && !rigs[k].pulses);
    }
}

static void test_lift_entrance_lock(void) {
    for (unsigned first = 0; first < 2; first++) {
        unsigned second = 1 - first, slot = cabin_rule();
        cabin_setup();
        for (unsigned j = 1; j <= 7; j++)
            for (unsigned b = 0; b < 2; b++)
                assert(cabin_wall(first, b, j) == (bool)b);
        /* Ordinary exit is a separate actor and still a one-pilot door. */
        select_rig(first);
        const Area *a = story_map(2030);
        assert(sensors[a->input + slot + 1].event == 2745 && run_probe(a, slot + 1, true));
        save_rig();
        registering = true;
        assert(!cabin_wall(first, true, 0));
        assert(!cabin_press(first, true));
        registering = false;
        rigs[second].state.xyz1000[2] = 73250; /* just outside */
        cabin_wait(155);
        assert(rigs[first].out.boarding_stage == BOARDING_PRESENT
               && !rigs[second].out.boarding_stage);
        rigs[second].state.xyz1000[2] = 0;
        rigs[second].forbidden = true; /* near but outside the native button shape */
        cabin_wait(5);
        rigs[second].forbidden = false;
        cabin_wait(1);
        rigs[second].state.xyz1000[0] = 73000;
        cabin_wait(4); /* a fly-through was not a pass */
        rigs[second].state.xyz1000[0] = 0;
        rigs[second].c.peer_scene = 0x1000000;
        cabin_wait(5);
        rigs[second].c.peer_scene = rigs[second].c.scene;
        cabin_ready();
        /* No cached permission to leave after somebody steps back out. */
        rigs[second].state.xyz1000[0] = 85000;
        spin(2);
        assert(!rigs[0].mail.permit[slot] && !rigs[1].mail.permit[slot]);
        cabin_wait(3);
        rigs[second].state.xyz1000[0] = 0;
        cabin_ready();
        clock_ms += 195;
        callback_clock = clock_ms;
        assert(!cabin_press(second, false)); /* stalled coordinator */
        spin(1);
        cabin_depart(second);
        cabin_setup();
        rigs[second].c.down = true;
        rigs[second].state.xyz1000[0] = 1100000;
        rigs[first].c.guest = NULL;
        rigs[first].c.synced = false;
        spin(3);
        assert(!cabin_press(first, true));
        bool passenger = false, survivor = false;
        for (unsigned n = 0; n < 24 && !survivor; n++) {
            assert(!cabin_wall(first, true, 0));
            survivor = cabin_press(first, false);
            assert(!survivor || passenger);
            if (!passenger)
                passenger = cabin_press(second, false);
            spin(1);
        }
        assert(passenger && survivor && cabin_wall(first, false, 0)
               && cabin_wall(second, false, 0));
        cabin_setup();
        rigs[0].c.linked = rigs[1].c.linked = false;
        spin(3);
        assert(!cabin_press(first, true) && !cabin_wall(first, true, 0));
        rigs[0].c.linked = rigs[1].c.linked = true;
        spin(2);
        cabin_depart(first);
        cabin_setup();
        rigs[0].c.down = rigs[1].c.down = true;
        assert(!cabin_press(first, true));
        cabin_wait(12);
        assert(!rigs[0].out.boarding_stage && !rigs[1].out.boarding_stage);
        cabin_setup();
        cabin_wait(12); /* neither pilot pressed Interact */
        assert(!rigs[0].out.boarding_stage && !rigs[1].out.boarding_stage);
    }
    puts("lift: one press, two independent locks, both orders, shape, dropout, withdrawal, stale "
         "grant, KO, wipe, exit");
}
