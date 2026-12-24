static void test_one_pilot_can_open_a_shared_door(void) {
    const Area *a = story_map(2010);
    InputRule key2300 = {
        .event = 2300, .kind = ASSET_BUTTON, .object = 2110000500, .threshold = 20100050};
    int index = rule_index(a, &key2300);
    assert(index >= 0 && sensors[a->input + index].witness);
    for (unsigned sender = 0; sender < 2; sender++) {
        unsigned receiver = 1 - sender;
        flight(2010);
        /* Lose the first three packets, arrive at the door much later. */
        rigs[sender].drops = 3;
        assert(input(sender, ASSET_BUTTON, true));
        spin(110);
        assert(input(receiver, ASSET_BUTTON, false));
        assert(!input(receiver, ASSET_BUTTON, false));
        spin(8);
        assert(!input(sender, ASSET_BUTTON, false) && !rigs[receiver].out.hit[index]);
        /* A received interaction can't survive an epoch change. */
        flight(2010);
        assert(input(sender, ASSET_BUTTON, true));
        spin(5);
        assert(rigs[receiver].mail.permit[index]);
        rigs[receiver].c.epoch++;
        spin(6);
        assert(!admitted(receiver));
        select_rig(receiver);
        assert(!run_probe(a, index, false));

        /* Missed-press recovery: never infer it from the generic field
           bit alone. The opener's paired latch and completion must agree. */
        flight(2010);
        rigs[sender].door_open = true;
        spin(32);
        assert(!input(receiver, ASSET_BUTTON, false));
        rigs[sender].door_started = true;
        spin(32);
        assert(input(receiver, ASSET_BUTTON, false));
        spin(50);
        assert(!input(receiver, ASSET_BUTTON, false));
        /* Both pressing together must not trigger either side twice. */
        flight(2010);
        assert(input(0, ASSET_BUTTON, true) && input(1, ASSET_BUTTON, true));
        spin(12);
        assert(!input(0, ASSET_BUTTON, false) && !input(1, ASSET_BUTTON, false));
    }
    flight(2010);
    assert(input(1, ASSET_BUTTON, true));
    spin(5);
    select_rig(0);
    uint8_t node[0x38] = {0}, *event = active->sensor_event;
    put64(node, 0, IMAGE + 0x38755e8);
    put32(node, 0x28, 20100050);
    put32(node, 0x2c, 2110000500);
    put16(node, 0x34, UINT16_MAX);
    put32(event, 0x28, 2101102300);
    put16(event, 0x2c, 0);
    put32(event, 0x88, key(a));
    /* Same map, wrong asset or button. Neither can spend a real edge. */
    for (unsigned i = 0; i < 7; i++) {
        uint8_t *p = i < 4 ? node : event;
        unsigned byte[] = {0x28, 0x2c, 0x30, 0x19, 0x28, 0x2c, 0x89};
        p[byte[i]] ^= 1;
        asset_result((uintptr_t)node, (uintptr_t)event, false);
        p[byte[i]] ^= 1;
        assert(!(node[0x18] & 1) && bridge.permit[index]);
    }
    asset_result((uintptr_t)node, (uintptr_t)event, false);
    assert(node[0x18] == 1 && !bridge.permit[index]);
    asset_result((uintptr_t)node, (uintptr_t)event, true);
    assert(!bridge.raised[index]); /* sticky native success is not a press */
    puts("door: both roles, delayed receiver, loss, exact asset pairing, latch witness, duplicate, "
         "stale attempt and no echo");
}

static void catchup_test(void) {
    flight(2010);
    const Area *a = story_map(2010);
    unsigned i = 0;
    for (; i < a->n_input; i++)
        if (sensors[a->input + i].witness)
            break;
    assert(i < a->n_input);
    const InputRule *r = &sensors[a->input + i];
    assert(observed_flags[a->flag + r->witness - 1] == r->event);
    witness_flag = story_map_base(a) + r->event;
    spin(8);
    select_rig(1);
    assert(!run_probe(a, i, false));
    save_rig();
    spin(24);
    select_rig(1);
    assert(run_probe(a, i, false) && !run_probe(a, i, false));
    save_rig();
    spin(60);
    select_rig(1);
    assert(!run_probe(a, i, false));
    puts("catchup: stable host field corroborates one missed, single-condition entrance only");
}
