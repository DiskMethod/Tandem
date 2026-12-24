static unsigned run_node(const Area *a, unsigned i, bool local, uint8_t *node) {
    uint8_t *event = active->sensor_event;
    const InputRule *r = story_rule(a, i);
    assert(r);
    uint32_t tables[] = {0,         0x387bf20, 0x3877540, 0x3878b30, 0x3878b30,
                         0x387c1a0, 0x3878b30, 0x3879f00, 0x3878e50, 0x3876720,
                         0x3876340, 0x387bf20, 0x3876340, 0x38755e8, 0x38755e8};
    put64(node, 0, IMAGE + tables[r->kind]);
    put32(event, 0x28, story_map_base(a) + r->event);
    put16(event, 0x2c, r->slot);
    put32(event, 0x88, key(a));
    if (r->kind == ASSET_BUTTON || r->kind == MAP_RIDE) {
        if (r->kind == MAP_RIDE) {
            put32(event, 0x88, 0x0a0a0000);
            put32(event, 0x28, 10102100);
        }
        put32(node, 0x28, r->threshold);
        put32(node, 0x2c, r->object);
        put16(node, 0x34, UINT16_MAX);
    } else if (r->kind == REGION || r->kind == RANGE_INPUT) {
        put8(node, 0x29, 1);
        put32(node, 0x2c, r->test * 10000);
        put32(node, 0x38, story_map_base(a) + r->object);
        put32(node, 0x44, r->kind == REGION ? 0x3f800000 : r->threshold);
        if (r->kind == RANGE_INPUT)
            put32(node, 0x48, 0x3f800000);
    } else if (r->kind == WAVE_REGION) {
        put8(node, 0x29, 1);
        put32(node, 0x2c, story_map_base(a) + r->object);
        put32(node, 0x38, story_map_base(a) + r->threshold);
        put32(node, 0x44, 0x3f800000);
    } else if (r->kind == BOSS_EFFECT) {
        put8(node, 0x29, 1);
        put32(node, 0x2c, story_map_base(a) + r->object);
        put32(node, 0x38, r->threshold);
        put32(node, 0x40, 0x3f800000);
    } else if (r->kind == BOSS_SHIELD || r->kind == BOSS_HEALTH || r->kind == WAVE_COUNT) {
        put32(node, 0x28, story_map_base(a) + r->object);
        put8(node, 0x34, r->test);
        if (r->kind == WAVE_COUNT) {
            put8(node, 0x3c, 4);
            put32(node, 0x40, r->threshold);
        } else {
            put32(node, 0x38, r->threshold);
            put32(node, 0x40, 0x3f800000);
        }
    } else if (r->kind == TARGET_INPUT) {
        put32(node, 0x28, story_map_base(a) + r->object);
        put32(node, 0x34, (r->test / 4) * 10000);
        put8(node, 0x40, r->test % 4);
    } else if (r->kind == FILM_END) {
        put32(node, 0x28, UINT32_MAX);
    } else {
        put8(node, 0x28, r->kind == ACCESS_DONE ? 2 : r->kind == ACCESS_RATIO);
        put32(node, 0x2c, story_map_base(a) + r->object);
        put8(node, 0x38, r->test);
        put32(node, r->kind == ACCESS_RATIO ? 0x40 : 0x3c, r->threshold);
    }
    put8(node, 0x18, 0xf0 | local);
    unsigned kind = r->kind == WAVE_REGION ? REGION : r->kind == WAVE_COUNT ? BOSS_HEALTH : r->kind;
    if (kind == ASSET_BUTTON || kind == MAP_RIDE)
        asset_result((uintptr_t)node, (uintptr_t)event, false);
    else
        share_input((uintptr_t)node, (uintptr_t)event, kind, tables[r->kind], registering);
    assert((node[0x18] & 0xfe) == 0xf0);
    return node[0x18] & 1;
}

static unsigned run_probe(const Area *a, unsigned i, bool local) {
    uint8_t node[0x60] = {0};
    return run_node(a, i, local, node);
}

static inline unsigned input(unsigned peer, unsigned kind, bool original) {
    select_rig(peer);
    /* Radio fixtures run the two pilots on independent local clocks.
       A native poll uses the same clock as that pilot's permit. */
    if (callback_clock < active->c.now)
        callback_clock = active->c.now;
    const Area *a = story_map(active->c.mission);
    assert(a && (bridge.active || bridge.listening));
    for (unsigned i = 0; i < a->n_input; i++) {
        if (sensors[a->input + i].kind != kind || phase_member(sensors + a->input + i))
            continue;
        unsigned r = run_probe(a, i, original);
        save_rig();
        return r;
    }
    abort();
}
