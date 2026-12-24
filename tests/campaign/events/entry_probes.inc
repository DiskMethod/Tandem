/* The environmental layer has its own event number, rather than an
   Access reader in the mission map. Feed the actual two button results
   and a zero-delay inverse on the later one-shot handoff. */
static void ocean_pair(void) {
    flight(2180);
    load_pad();
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.scene = f->c.peer_scene = 0x0a0a0000u;
        put32(f->target, 0x380, 10100291);
    }
    spin(2);
}

static bool map_button(unsigned side, bool pressed, unsigned malformed) {
    select_rig(side);
    uint8_t node[0x60] = {0}, *event = active->sensor_event;
    put64(node, 0, IMAGE + 0x38755e8);
    put32(event, 0x28, 10102100 + (malformed == 1));
    put16(event, 0x2c, malformed == 2);
    put32(event, 0x88, 0x0a0a0000 + (malformed == 3 ? 256 : 0));
    put32(node, 0x28, 21800000 + (malformed == 4));
    put32(node, 0x2c, 10100291 + (malformed == 5));
    put16(node, 0x34, UINT16_MAX - (malformed == 6));
    if (malformed == 7)
        put32(event, 0x88, key(story_map(2180)));
    if (malformed == 8)
        put32(event, 0x28, 10112100);
    put8(node, 0x18, 0xe0 | pressed);
    asset_result((uintptr_t)node, (uintptr_t)event, malformed == 9);
    assert((node[0x18] & 0xfe) == 0xe0);
    save_rig();
    return node[0x18] & 1;
}

static bool landing_gate(unsigned side, bool inside, bool negative, unsigned other) {
    select_rig(side);
    const Area *a = story_map(2180);
    uint8_t node[0x60] = {0}, *event = active->sensor_event;
    put64(node, 0, IMAGE + 0x387bf20);
    put32(event, 0x28, story_map_base(a) + 3003 + (other == 1));
    put16(event, 0x2c, other == 2);
    put32(event, 0x88, key(a));
    put8(node, 0x29, !negative);
    put32(node, 0x2c, 10000);
    put32(node, 0x38, story_map_base(a) + 2602 + (other == 3));
    put32(node, 0x44, 0x3f800000);
    put8(node, 0x18, 0xc0 | (inside != negative));
    share_input((uintptr_t)node, (uintptr_t)event, REGION, 0x387bf20, false);
    assert((node[0x18] & 0xfe) == 0xc0);
    save_rig();
    return node[0x18] & 1;
}

static bool threshold(unsigned pilot, unsigned rule, bool source) {
    select_rig(pilot);
    bool result = run_probe(story_map(2180), rule, source);
    save_rig();
    return result;
}
