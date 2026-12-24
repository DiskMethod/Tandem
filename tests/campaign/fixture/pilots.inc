static void select_rig(unsigned i) {
    active = &rigs[i];
    story = active->cache;
    memcpy(&bridge, &active->mail, sizeof bridge);
    memcpy(&control, &active->controls, sizeof control);
    memcpy(station, active->stations, sizeof station);
    memcpy(&scan, &active->scanner, sizeof scan);
    owned = active->owner;
    projector = active->projection;
    callback_clock = clock_ms;
}

static void save_rig(void) {
    active->cache = story;
    memcpy(&active->mail, &bridge, sizeof bridge);
    memcpy(&active->controls, &control, sizeof control);
    memcpy(active->stations, station, sizeof station);
    memcpy(&active->scanner, &scan, sizeof scan);
    active->owner = owned;
    active->projection = projector;
}

static void setup_retry(Fixture *f) {
    RetryBackend *r = &f->backend;
    f->pilot.record = (uintptr_t)r->record;
    put64(f->actor, 0, IMAGE + AC6_PLAYER_TYPE);
    put64(f->actor, 8, 0x1100);
    ptr(f->actor, 0x320, r->pilot_modules);
    ptr(r->pilot_modules, 0, r->pilot_data);
    put64(r->pilot_data, 0, IMAGE + VITAL_TYPE);
    ptr(r->pilot_data, 8, f->actor);
    put32(r->pilot_data, 0x278, 1);
    put32(r->pilot_data, 0x27c, 9200);
    ptr(f->profiles, 0x80, r->tree);
    ptr(r->tree, 8, r->root);
    ptr(r->root, 8, r->root);
    put8(r->root, 0x19, 1);
    put32(r->repo, 0x91 * 0x48 + 0x80, 1);
    ptr(r->repo, 0x91 * 0x48 + 0x88, r->file);
    ptr(r->file, 0x80, r->resource);
    ptr(r->resource, 0x80, r->param + 16);
    put32(r->param, 0, 41912);
    put32(r->param, 4, 111);
    uint8_t *p = r->param + 16;
    put16(p, 10, 111);
    put16(p, 0x2d, 0x785);
    for (unsigned n = 0; n < 111; n++) {
        unsigned id = n < CONTRACTS    ? contracts[n].id
                      : n == CONTRACTS ? 9001
                                       : 9200 + n,
                 index = 110 - n;
        put32(p, 41920 + 8 * n, id);
        put32(p, 41924 + 8 * n, index);
        put32(p, 64 + 24 * index, id);
        put64(p, 72 + 24 * index, route_at(n));
        if (n < CONTRACTS) {
            put16(p, route_at(n) + 4, areas[contracts[n].area].mst);
            put32(p, route_at(n) + 8, retry_starts[n].prefix * 10000u);
            put8(p, route_at(n) + 21, contracts[n].alt);
        } else if (n == CONTRACTS) {
            put16(p, route_at(n) + 4, 600);
            put32(p, route_at(n) + 8, 100000);
        }
    }
}

static int settle_local(const Campaign *c, bool apply) {
    assert(c->engine && c->down && story.me.knockout && story.peer.knockout);
    if (active->block_ko)
        return 0;
    if (apply) {
        assert(story.me.defeat == story.peer.knockout && story.peer.defeat == story.me.knockout);
        assert(story_approved(c) && !result_preempts_retry(false));
        active->defeats++;
        if (active->reject_ko)
            return -1;
    }
    return 1;
}

static void reset(void) {
    memset(rigs, 0, sizeof rigs);
    clock_ms = 10000;
    witness_flag = 0;
    encounter_ok = entity_ok = registering = false;
    shield_ok = aligned_ok = true;
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c = (Campaign){.image = IMAGE,
                          .read = memory,
                          .self = &f->pilot,
                          .state = &f->state,
                          .now = clock_ms,
                          .room = 257,
                          .host = i == 0,
                          .linked = true,
                          .send = send_frame,
                          .notice = notice,
                          .settle = settle_local};
        f->pilot = (TandemIdentity){.world = (uintptr_t)f->world,
                                    .manager = (uintptr_t)f->chars,
                                    .actor = (uintptr_t)f->actor};
        f->state = (TandemState){
            .mission = UNKNOWN, .selection = UNKNOWN, .replay = UNKNOWN, .gate = GATE_INACTIVE};
        f->c.mission = f->c.peer_mission = UNKNOWN;
        setup_retry(f);
        ptr(f->chars, 0xa5a0, f->actor);
        ptr(f->helper, 0x10, f->misc);
        put32(f->flow, 0xcbc, UINT32_MAX); /* independent profile request empty */
        put32(f->flow, 0xea0, UINT32_MAX);
        put32(f->flow, 0xeb0, UINT32_MAX);
        ptr(f->movie, 8, f->movie_data);
        ptr(f->manager, 0x18, f->root);
        ptr(f->root, 8, f->manager);
        ptr(f->movie_data, 0xb0, f->slide);
        put64(f->movie_data, 0xb8, 1);
        ptr(f->slide, 0, f->slide + 8);
        ptr(f->slide, 0x18, f->item);
        put64(f->item, 0, IMAGE + 0x3a3d098);
        ptr(f->flow, 0xe88, f->misc);
        put32(f->profiles, 0x88, 9001);
        ptr(f->journal, 0, f->entries);
        put32(f->journal, 8, 5);
        put32(f->journal, 12, 1);
        int ids[] = {2010, 2020, 2080, 2250, 2025};
        memcpy(f->ids, ids, sizeof ids);
        put64(f->ctx, 0, IMAGE + STORY_CONTEXT);
        ptr(f->ctx, 0x20, f->ids);
        ptr(f->ctx, 0x28, f->ids + 5);
        put64(f->view, 0, IMAGE + STORY_LIST);
        ptr(f->view, 0x1da0, f->ctx);
        ptr(f->view, 0xd98, f->rows);
        ptr(f->view, 0xda0, f->rows + 5);
        for (unsigned j = 0; j < 5; j++) {
            put32(f->entries[j], 0, 1);
            put32(f->entries[j], 4, ids[j]);
            put64(f->rows[j], 0, IMAGE + STORY_ITEM);
            put32(f->rows[j], 0x98, ids[j]);
            ptr(f->rows[j], 0x130, f->lambda[j]);
            put64(f->lambda[j], 0, IMAGE + STORY_ROW_CLICK);
            put32(f->lambda[j], 8, ids[j]);
            ptr(f->lambda[j], 16, f->ctx);
        }
        f->mail.image = IMAGE;
        f->mail.read = memory;
        put64(f->target, 0, IMAGE + 0x3833bb8);
        put64(f->target, 8, 20 + i);
        ptr(f->target, 0x10, f->slot);
        ptr(f->slot, 0, f->target);
        ptr(f->target, 0x320, f->modules);
        ptr(f->modules, 0, f->vital);
        put64(f->vital, 0, IMAGE + VITAL_TYPE);
        ptr(f->vital, 8, f->target);
        put32(f->vital, 0x278, 90);
        put32(f->vital, 0x27c, 100);
    }
}

static void step(unsigned i, unsigned action) {
    select_rig(i);
    Fixture *other = &rigs[1 - i];
    active->c.action = action;
    active->c.now = clock_ms;
    active->c.peer_down = !active->pose_gap && other->c.down;
    active->c.peer_epoch = other->c.epoch;
    active->c.peer_mission = other->c.mission;
    if (other->advice_pending) {
        assert(story_receive(&active->c, NOMINATE, &other->advice, sizeof other->advice));
        other->advice_pending = false;
    }
    if (other->fresh) {
        bool ok = story_receive(&active->c, STORY_PACKET, &other->out, sizeof other->out);
        assert(ok || !active->c.linked || other->out.room != active->c.room);
        other->fresh = false;
    }
    if (active->bind_press) {
        story_guarded(&active->c, &active->bound);
        active->bind_press = false;
    } else
        story_tick(&active->c);
    manage_menu(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root, &owned,
                clock_ms);
    if (!active->skip_exit && story_retire_pending()) {
        Campaign menu = active->c;
        menu.engine = true;
        story_retire_menu(&menu, (uintptr_t)active->root);
    }
    save_rig();
}

static void cycle(unsigned h, unsigned g) {
    clock_ms += 120;
    step(0, h);
    step(1, g);
}

static void spin(unsigned n) {
    while (n--)
        cycle(0, 0);
}

static inline void menus(unsigned host, unsigned guest) {
    reset();
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.mission_view = (uintptr_t)rigs[i].view;
        put32(rigs[i].view, 0x5c4, i ? guest : host);
    }
    spin(6);
}

static inline void set_checkpoint(Fixture *f, uint16_t id) {
    const Area *a = story_map(f->c.mission);
    assert(story_marker(a, id));
    ptr(f->flow, 0xe90, f->misc);
    ptr(f->flow, 0xe98, f->misc);
    put32(f->flow, 0xea0, f->c.mission);
    put32(f->flow, 0xea4, story_map_base(a) + id);
    put32(f->flow, 0xeac, 0xffff);
    put32(f->flow, 0xeb0, key(a));
}

static void enter(Fixture *f, uint16_t id, unsigned slot) {
    f->c.mission_view = 0;
    f->c.world = f->c.engine = true;
    f->c.mission = f->state.mission = f->pilot.mission = id;
    put32(f->backend.record, 0x48, id);
    f->c.epoch = 100 + slot;
    f->state.replay = 0;
    f->state.positioned = true;
    /* Real mission.enter samples always carry a valid physical cell.
       Keep an explicit cell override for the rebase/unequal-pad cases. */
    if (!f->c.scene && story_map(id))
        f->c.scene = f->c.peer_scene = key(story_map(id));
}

static inline void flight(uint16_t id) {
    reset();
    spin(5);
    for (unsigned i = 0; i < 2; i++)
        enter(&rigs[i], id, i);
    spin(5);
}

static bool admitted(unsigned i) {
    select_rig(i);
    return story_approved(&active->c);
}

static inline bool preplay_at(unsigned side, uint32_t id, uint64_t wall) {
    select_rig(side);
    put32(active->movie_data, 0x150, 3);
    put64(active->item, 8, IMAGE + 0x4e17d50);
    put32(active->item, 0x40, 1);
    put32(active->item, 0x44, 1);
    put32(active->item, 0xb8, id);
    bool held = cine_defer(memory, IMAGE, &projector, (uintptr_t)active->item, wall);
    save_rig();
    return held;
}
