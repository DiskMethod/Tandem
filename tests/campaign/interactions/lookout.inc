/* Exercise the real, read-only story callback with two consoles. */
static void lookout_test(void) {
    flight(2170);
    for (unsigned side = 0; side < 2; side++) {
        select_rig(side);
        const Area *area = story_map(2170);
        uint8_t node[0x60] = {0}, *event = active->sensor_event;
        uintptr_t n = (uintptr_t)node, e = (uintptr_t)event;
        active->c.synced = true;
        put64(node, 0, IMAGE + 0x3878e50);
        put8(node, 0x29, 1);
        put16(node, 0x34, 65535);
        put32(node, 0x38, 2170029);
        put32(event, 0x28, story_map_base(area) + 2800);
        put32(event, 0x88, key(area));
        for (unsigned j = 0; j < 48; j++) {
            uint64_t bit = UINT64_C(1) << j;
            put32(node, 0x2c, story_map_base(area) + 630 + j);
            put8(node, 0x18, 1);
            put32(node, 0x40, 0x3f800000);
            put16(event, 0x2c, (j + 1) % 48);
            lookout_observe(n, e, MOMENT_FIRST);
            put16(event, 0x2c, j);
            lookout_observe(n, e, 42);
            assert(!story_lookout(&active->c));
            uint8_t saved[0x60];
            memcpy(saved, node, sizeof saved);
            lookout_observe(n, e, MOMENT_FIRST);
            assert(!memcmp(saved, node, sizeof saved));
            assert(story_lookout(&active->c) == bit);
            assert(!lookout_read(story.input.token + 256));
            active->c.epoch++;
            assert(!story_lookout(&active->c));
            active->c.epoch--;
            put32(node, 0x40, 0);
            put8(node, 0x18, 0);
            lookout_observe(n, e, MOMENT_POLL);
            assert(story_lookout(&active->c) == bit);
            put8(node, 0x18, 1);
            lookout_observe(n, e, MOMENT_POLL);
            assert(!story_lookout(&active->c));
            put8(node, 0x18, 0);
            lookout_observe(n, e, MOMENT_POLL);
            assert(!story_lookout(&active->c));
        }
        put32(node, 0x40, 0x3f800000);
        put8(node, 0x18, 1);
        put32(node, 0x38, 2010140);
        lookout_observe(n, e, MOMENT_FIRST);
        assert(!story_lookout(&active->c));
        put32(node, 0x38, 2170029);
        lookout_observe(n, e, MOMENT_FIRST);
        assert(story_lookout(&active->c));
        callback_clock += 146;
        assert(!story_lookout(&active->c));
        callback_clock -= 146;
        save_rig();
    }
    puts("Lookout reader: 96 genuine actor/slot pairs, inverse releases, expiry, wrong caller, "
         "alias and old attempt ignored.");
}
