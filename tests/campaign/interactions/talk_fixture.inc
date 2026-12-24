static uint64_t talk_owner(Fixture *f, unsigned script, bool actor) {
    uint32_t map = key(story_map(f->c.mission));
    uint64_t h = ((uint64_t)map << 32) | (actor ? 0x10000001u : 0x60000001u);
    put64(f->query, 0, IMAGE + 0x3b82e10);
    put64(f->command, 0, IMAGE + 0x3b84108);
    ptr(f->query, 8, f->talks);
    ptr(f->command, 8, f->talks);
    ptr(f->talks, 0x40, f->query);
    ptr(f->talks, 0x48, f->command);
    put32(f->talks, 0x50, script);
    put32(f->talks, 0x74, map);
    put64(f->talks, 0x60, h);
    put32(f->query, 0x10, script);
    put32(f->command, 0x18, script);
    put64(f->query, 0x20, IMAGE + 0x3b7d8a8);
    put64(f->command, 0x20, IMAGE + 0x3b7d8a8);
    put64(f->query, 0x28, h);
    put64(f->command, 0x28, h);
    ptr(f->button_owner, 8, f->button_row);
    put32(f->button_row, 8, 14);
    put32(f->button_row, 12, SUPPLY_BUTTON);
    put64(f->button_row, 16, h);
    put32(f->button_row, 24, actor ? 1 : 3);
    if (!actor) {
        ptr(f->misc, 0x20, f->geom_tree);
        ptr(f->geom_tree, 8, f->geom_node);
        ptr(f->geom_node, 0, f->geom_tree);
        ptr(f->geom_node, 0x10, f->geom_tree);
        put32(f->geom_node, 0x20, map);
        ptr(f->geom_node, 0x28, f->geom_cell);
        put8(f->geom_cell, 0x1a0, 1);
        ptr(f->geom_cell, 0x1e8, f->objects);
        ptr(f->geom_cell, 0x1f0, f->objects + 16);
        ptr(f->objects, 8, f->device);
        put64(f->device, 8, h);
        put32(f->device, 0x20, 1840900);
    } else {
        put64(f->target, 8, h);
        put32(f->target, 0x8c, 9980);
        put32(f->target, 0x380, 2100700700);
        for (unsigned j = 0; j < 10; j++)
            put16(f->label, 2 * j, "c9980_0002"[j]);
        for (unsigned j = 0; j < 2; j++) {
            unsigned at = j ? 0x1b8 : 0x2d0;
            ptr(f->vital, at + 0x88, f->label);
            put64(f->vital, at + 0x98, 10);
            put64(f->vital, at + 0xa0, 63);
        }
        ptr(f->modules, 0x1b0, f->component);
        put64(f->component, 0, IMAGE + 0x381c2f8);
        ptr(f->component, 8, f->target);
        put64(f->component, 0x10, IMAGE + 0x381c2c8);
        ptr(f->component, 0x18, f->target);
        ptr(f->component, 0x28, f->component + 0x10);
        put32(f->component, 0x30, 50);
        /* Parts and physics are distinct allocations. In a combined
           fixture body+68 is the Z float, not the button definition.
           A pointer there made position validity depend on ASLR. */
        put32(f->component, 0x38, 50);
        ptr(f->vital, 0x28, f->keys);
        ptr(f->keys, 0x68, f->keys + 0x80);
        /* Five Access placements share the actual interaction definition.
           Other tests use a deliberately synthetic action key. */
        put32(f->keys, 0x80, f->c.mission == 5100 ? 51000050 : 10000010);
    }
    return h;
}

static bool talk_query(unsigned code, bool positive) {
    uint64_t token = story.input.token;
    const Area *a = bridge_area(token);
    StoryTalkCall q = {.query = 1, .code = code, .positive = positive};
    if (code == 56) {
        q.arg[0] = SUPPLY_BUTTON;
        q.argc = q.known = 1;
    }
    uintptr_t target = talk_source(memory, IMAGE, a, (uintptr_t)active->query, &q);
    return target && share_talk_input(memory, IMAGE, a, token, target, &q, clock_ms) == TALK_ACCEPT;
}

static void talk_step(unsigned code, int index) {
    uint64_t token = story.input.token;
    const Area *a = bridge_area(token);
    StoryTalkCall q = {.code = code};
    if (code == 215) {
        q.argc = 2;
        q.known = 3;
        q.arg[0] = index;
        q.arg[1] = 5320;
    }
    if (talk_source(memory, IMAGE, a, (uintptr_t)active->command, &q))
        observe_talk_command(a, token, &q);
}
