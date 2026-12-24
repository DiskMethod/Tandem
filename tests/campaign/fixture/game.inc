static bool memory(uintptr_t p, void *out, size_t n) {
    uintptr_t base = (uintptr_t)active;
    if (p >= base && n <= sizeof(*active) && p - base <= sizeof(*active) - n) {
        memcpy(out, (void *)p, n);
        return true;
    }
    if (n != sizeof(uintptr_t))
        return false;
#ifdef TANDEM_PILOT_SCENE
    if (pilot_floor_read(p, out))
        return true;
#endif
    static const uint64_t api[][2] = {{0xaf80d0, 0x56415618245c8948},
                                      {0x8a80e0, 0x36b007e920c18348},
                                      {0xc130f0, 0x548948c3011d41c6},
                                      {0xc131ac, 0x480000a5a0928b48},
                                      {0xc134dc, 0x001f47c6001d47c6}};
    for (unsigned i = 0; i < 5; i++)
        if (p == IMAGE + api[i][0]) {
            memcpy(out, &api[i][1], n);
            return true;
        }
    for (unsigned i = 0; i < sizeof access_code / sizeof *access_code; i++)
        if (p == IMAGE + access_code[i].rva) {
            memcpy(out, &access_code[i].sig, n);
            return true;
        }
    for (unsigned i = 0; i < sizeof reading_abi / sizeof *reading_abi; i++)
        if (p == IMAGE + reading_abi[i].at) {
            memcpy(out, &reading_abi[i].word, n);
            return true;
        }
    for (unsigned i = 0; i < sizeof reel_abi / sizeof *reel_abi; i++)
        if (p == IMAGE + reel_abi[i].at) {
            memcpy(out, &reel_abi[i].word, n);
            return true;
        }
    for (unsigned i = 0; i < sizeof back_abi / sizeof *back_abi; i++)
        if (p == IMAGE + back_abi[i].at) {
            memcpy(out, &back_abi[i].word, n);
            return true;
        }
    for (unsigned i = 0; i < sizeof retire_abi / sizeof *retire_abi; i++)
        if (p == IMAGE + retire_abi[i].at) {
            memcpy(out, &retire_abi[i].word, n);
            return true;
        }
    for (unsigned i = 0; i < STORY_SLOTS; i++)
        if (p == IMAGE + story_slots[i].slot) {
            uintptr_t v = IMAGE + story_slots[i].rva;
            memcpy(out, &v, n);
            return true;
        }
    void *q = NULL;
    switch (p - IMAGE) {
        case PREPARE_TABLE + 0xd0:
            q = (void *)(IMAGE + PREPARE_BACK);
            break;
        case PREPARE_TABLE + 0xb8:
            q = (void *)(IMAGE + 0x1021640);
            break;
        case PREPARE_TABLE + 0xc0:
            q = (void *)(IMAGE + 0xc87860);
            break;
        case REEL_MANAGER:
            q = active->cinema_manager;
            break;
#ifdef TANDEM_PILOT_SCENE
        case 0x4e09e80:
            q = active->scene.camera;
            break;
#endif
        case AC6_WORLD_RVA:
            q = active->world;
            break;
        case AC6_FLOW_RVA:
            q = active->flow;
            break;
        case AC6_PROFILES_RVA:
            q = active->profiles;
            break;
        case 0x4e27300:
            q = active->backend.repo;
            break;
        case AC6_CHARS_RVA:
            q = active->chars;
            break;
        case AC6_SESSION_RVA:
            q = active->session;
            break;
        case STORY_MGR:
            q = active->journal;
            break;
        case STORY_MOVIE:
            q = active->movie;
            break;
        case STORY_MESSAGES:
            q = active->text_root;
            break;
        case STORY_DIALOG:
            q = active->manager;
            break;
        case 0x4e17710:
            q = active->helper;
            break;
        case 0x4e12440:
            q = active->keys;
            break;
        case 0x4e14008:
            q = active->inventory;
            break;
        case 0x4e178a8:
            q = active->button_owner;
            break;
        case RADIO_HUB:
            q = active->radio_hub;
            break;
        case 0x4e12b20:
        case 0x4e29cc0:
        case 0x4e23028:
        case 0x4e2e5f0:
        case 0x4e142c8:
            q = active->misc;
            break;
        case AC6_FLAGS_RVA:
            q = active->flags;
            break;
        default:
            return false;
    }
    memcpy(out, &q, n);
    return true;
}

int tandem_flag(uintptr_t image, TandemRead read, uint32_t id) {
    assert(image == IMAGE && read == memory);
    if (id == 3135)
        return 1;
    if (id == 2101102300)
        return active->door_open;
    if (id == 2101102820)
        return active->door_started;
    if (id == witness_flag)
        return active == &rigs[0];
    return id % 3 == 0 ? UNKNOWN : id & 1 ? 1 : 0;
}

bool campaign_slot(uintptr_t image, uint32_t slot, uint32_t rva, void *method, bool install) {
    assert(image == IMAGE && slot >= 0x3700000 && rva && method);
    if (install && deny_slot == slot)
        return false;
    for (unsigned i = 0; i < STORY_SLOTS; i++)
        if (story_slots[i].slot == slot) {
            assert(!!(hook_mask & (UINT64_C(1) << i)) != install);
            hook_mask ^= UINT64_C(1) << i;
        }
    return true;
}

static bool move_row(uintptr_t image, uintptr_t view, unsigned index) {
    assert(image == IMAGE && view == (uintptr_t)active->view && index < 5);
    active->moves++;
    put32(active->view, 0x5c4, index);
    return true;
}

static uintptr_t talk_actor(uintptr_t image, uintptr_t owner) {
    assert(image == IMAGE
           && (owner == (uintptr_t)active->query || owner == (uintptr_t)active->command));
    return (uintptr_t)active->target;
}

static bool controller_active(uintptr_t image, uintptr_t target, uintptr_t gauge) {
    assert(image == IMAGE && target == (uintptr_t)active->target
           && gauge == (uintptr_t)active->component);
    return active->component[0x3e] == 1;
}

static bool wing_reach(TandemRead read, uintptr_t image, uintptr_t actor, uintptr_t wing,
                       uintptr_t gauge, uint32_t button_id) {
    assert(read == memory && image == IMAGE && actor == (uintptr_t)active->target
           && (wing == active->guest.actor || wing == active->pilot.actor));
    if (!gauge)
        assert(button_id == 21800000 && wing == active->pilot.actor);
    else
        assert(gauge == (uintptr_t)active->component
               && button_id == (active->c.mission == 5100 ? 51000050u : 10000010u));
    return !active->forbidden;
}

static void activate_row(uintptr_t image, uintptr_t view) {
    assert(image == IMAGE && view == (uintptr_t)active->view);
    assert(active->c.mission_view == view || is_node(view, STORY_GARAGE)
           || is_node(view, 0x39c23f8));
    active->launches++;
}

static bool reload_here(uintptr_t image, bool checkpoint) {
    assert(active->c.engine && image == IMAGE);
    active->retries++;
    if (checkpoint)
        active->cp_retries++;
    return !active->refuse_reload;
}

static void preparation_back(uintptr_t image, uintptr_t view) {
    assert(image == IMAGE && view == (uintptr_t)active->view);
    active->backed++;
    put8(active->view, 0x258, 1);
}

static bool retire_here(uintptr_t image) {
    Fixture *f = active;
    assert(image == IMAGE && f->c.state->gate == GATE_INACTIVE);
    f->retirements++;
    if (f->refuse_exit)
        return false;
    if (f->corrupt_exit)
        put32(f->flow, 0x14, 0x123);
    else
        put32(f->flow, 0x14, 0xa0000);
    put32(f->flow, AC6_SELECTION, 9001);
    put8(f->flow, 0x10, 1);
    put32(f->flow, 0xb4, 0);
    return true;
}

static bool pause_open(uintptr_t image, PauseTicket *ticket) {
    Fixture *f = active;
    assert(image == IMAGE);
    if (f->forbidden)
        return false;
    ++f->pauses;
    *ticket = (PauseTicket){
        .type = image + 0x386e0c8, .action = (uintptr_t)f->misc, .generation = f->pauses};
    put64(f->root, 0x68, ticket->action);
    put64(f->root, 0x70, ticket->generation);
    return true;
}

static void pause_release(uintptr_t image, PauseTicket *ticket) {
    assert(current_ticket(memory, image, (uintptr_t)active->root, ticket));
    put64(active->root, 0x68, 0);
    active->resumes++;
}

static bool can_skip(uintptr_t image, uintptr_t mgr, uint32_t id) {
    assert(image == IMAGE && mgr == (uintptr_t)active->movie
           && id == node_u32((uintptr_t)active->item, 0xb8));
    return !active->forbidden;
}

static void do_skip(uintptr_t image, uintptr_t mgr, uint32_t id) {
    assert(can_skip(image, mgr, id));
    active->skips++;
    put32(active->movie_data, 0x150, 0x1003);
}

static uintptr_t resolve_entity(uintptr_t image, const uint32_t key[3]) {
    assert(image == IMAGE && key[1] == 0 && key[2] == UINT16_MAX);
    const Area *a = bridge_area(bridge.active);
    assert(a && (local_id(a, key[0]) > 0 || (a->mst == 850 && key[0] == 10100291)));
    return (uintptr_t)active->target;
}

static void request_access(uintptr_t image, uintptr_t component) {
    assert(image == IMAGE && active->c.engine && component == (uintptr_t)active->component);
    active->pulses++;
    put8(active->component, 0x3d, 1);
}

static void notice(const char *s, unsigned ms) {
    assert(ms && s && strlen(s) <= 120);
    active->notes++;
}

static bool send_frame(uint16_t type, const void *buf, size_t n, bool reliable) {
    if (type == NOMINATE) {
        assert(n == sizeof active->advice && reliable);
        memcpy(&active->advice, buf, n);
        active->advice_pending = true;
        return true;
    }
    assert(type == STORY_PACKET && n == sizeof(StoryFrame));
    memcpy(&active->out, buf, n);
    assert(frame_valid(&active->out));
    active->sends++;
    if (active->drops) {
        active->drops--;
        active->fresh = false;
    } else
        active->fresh = true;
    return true;
}
