static bool powered_wait(unsigned pilot, const TdCircuit *p, unsigned stage, bool original,
                         bool wrong) {
    select_rig(pilot);
    callback_clock = clock_ms;
    const Area *a = story_map(active->c.mission);
    uint8_t node[0x60] = {0}, *event = active->sensor_event;
    put64(node, 0, IMAGE + 0x3878e50);
    put8(node, 0x29, 1);
    put16(node, 0x34, 65535);
    put32(node, 0x2c, story_map_base(a) + p->actor);
    put32(node, 0x38, p->effect);
    put32(node, 0x40, stage ? 0 : 0x3f800000);
    put32(event, 0x28, story_map_base(a) + p->event);
    put32(event, 0x88, key(a));
    put16(event, 0x2c, p->slot + (wrong ? 1 : 0));
    put8(node, 0x18, 0xf0 | original);
    put8(node, 0x19, stage ? 254 : 0);
    bool handled = circuit_read((uintptr_t)node, (uintptr_t)event, MOMENT_POLL);
    assert(handled == !wrong && (node[0x18] & 0xfe) == 0xf0);
    save_rig();
    return node[0x18] & 1;
}

static void powered_controls(void) {
    for (unsigned n = 0; n < TD_CIRCUITS; n++)
        for (unsigned lead = 0; lead < 2; lead++) {
            const TdCircuit *p = td_circuits + n;
            moment_live(5010);
            const Area *a = story_map(5010);
            assert(circuit_for(a, p->input) == p);
            unsigned i = p->input;
            assert(!powered_wait(!lead, p, 0, false, false));
            select_rig(lead);
            assert(run_probe(a, i, true));
            save_rig();
            spin(3);
            select_rig(!lead);
            assert(run_probe(a, i, false));
            save_rig();
            spin(3);
            assert(!powered_wait(!lead, p, 0, false, false)); /* marker is not activation */
            assert(powered_wait(lead, p, 0, true, false));
            spin(3);
            assert(!powered_wait(!lead, p, 0, false, true));  /* neighboring event slot */
            assert(!powered_wait(!lead, p, 0, false, false)); /* no early guns */
            assert(!powered_wait(!lead, p, 1, false, false)); /* never supply inverse */
            assert(!rigs[!lead].out.cycles[i] && rigs[lead].out.cycles[i] == 1);
            spin(100); /* simulated twelve-second leg, not real time */
            assert(powered_wait(lead, p, 1, true, false));
            spin(3);
            assert(!powered_wait(!lead, p, 0, false, false) && rigs[lead].out.cycles[i] == 1);
            const WaveArm *arm = wave_arms + wave_span(a)->base + p->arm;
            const WaveRule *r = wave_rules + arm->rule;
            rigs[lead].wave_state[arm->placement] = WO_DIFFERENT;
            wave_local(lead, r, WT_NORMAL);
            spin(3);
            assert(!powered_wait(!lead, p, 0, false, false)); /* invocation alone is not enough */
            rigs[lead].wave_state[arm->placement] = WO_MATCH;
            spin(4);
            assert(rigs[lead].out.cycles[i] == 3);
            assert(!powered_wait(!lead, p, 0, false, true));
            assert(powered_wait(!lead, p, 0, false, false));
            spin(2);
            assert(!powered_wait(!lead, p, 0, false, false)); /* single use */
            assert(!powered_wait(!lead, p, 1, false, false));
            assert(powered_wait(!lead, p, 1, true, false));
            wave_local(!lead, r, WT_NORMAL);
            spin(4);
            for (unsigned side = 0; side < 2; side++) {
                select_rig(side);
                assert(story.input.waves.row[p->arm].met);
                save_rig();
            }
            assert(!rigs[!lead].out.cycles[i]); /* no feedback into source */
        }
    /* Same physical wing, real shrinking meter. The first sample is not
       proof; the second can request an ordinary tick without a primary. */
    flight(5010);
    load_pad();
    Fixture *f = rigs + 1;
    bind_wing(f);
    uint64_t h = talk_owner(f, 510, true);
    put8(f->component, 0x3e, 0);
    put32(f->target, 0x380, 2104800826);
    spin(3);
    select_rig(1);
    const Area *a = story_map(5010);
    const unsigned i = td_circuits[0].input;
    uint64_t t = story.input.token;
    uintptr_t actor = (uintptr_t)f->target;
    story_button_handler(accept_button);
    story_button_probe(probe_pending);
    assert(talk_query(325, false));
    GaugeState g = {0};
    f->state.xyz1000[0] = 200000;
    g.seen[i] = clock_ms;
    GaugeWire meter = {
        .rule = (uint16_t)(i + 1), .left = 48, .maximum = 50, .serial = 1, .scene = f->c.scene};
    gauge_follow(&f->c, a, &g, &meter);
    assert(!g.holding && !duty_scan(t, h, clock_ms));
    meter.left--;
    meter.serial++;
    gauge_follow(&f->c, a, &g, &meter);
    assert(g.holding && duty_scan(t, h, clock_ms));
    BorrowedReach b;
    f->forbidden = true;
    assert(!borrow_reach(memory, IMAGE, actor, t, clock_ms, &b));
    f->forbidden = false;
    assert(!f->pulses && borrow_reach(memory, IMAGE, actor, t, clock_ms, &b));
    restore_reach(&b);
    assert(f->pulses == 1 && !f->component[0x3e] && !f->component[0x3f]);
    put8(f->component, 0x3d, 0);
    assert(!borrow_reach(memory, IMAGE, actor, t, clock_ms + 170, &b) && f->pulses == 1);
    story_button_handler(NULL);
    story_button_probe(NULL);
    puts("Controls: two separate actors, both roles, timed effect checks, real wing-only hold "
         "request.");
}
