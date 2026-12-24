static uint16_t door_mission(const DoorSite *d) {
    for (unsigned j = 0; j < CONTRACTS; j++)
        if (areas[contracts[j].area].mst == d->mst)
            return contracts[j].id;
    abort();
}

static uint64_t place_door(Fixture *f, const DoorSite *d, unsigned side) {
    const Area *a = story_map(f->c.mission);
    uint8_t before[12];
    memcpy(before, f->body + 0x60, sizeof before);
    uint64_t h = talk_owner(f, 510, true);
    assert(!memcmp(before, f->body + 0x60, sizeof before));
    put32(f->target, 0x380, side ? story_map_base(a) + d->actor : d->actor);
    char name[16];
    snprintf(name, sizeof name, "c9980_%04u", d->placement % 10000);
    for (unsigned k = 0; k < 10; k++)
        put16(f->label, 2 * k, (uint16_t)name[k]);
    return h;
}

static bool prompt_hidden(uintptr_t owner, uintptr_t caller) {
    door_query = (DoorQuery){.owner = (uintptr_t)active->query};
    bool ok = door_unavailable(IMAGE, owner, caller);
    assert(door_query.retired == ok);
    door_query = (DoorQuery){0};
    return ok;
}

static void test_redundant_prompt_is_retired(void) {
    unsigned treated = 0, refused = 0, single = 0;
    for (unsigned j = 0; j < DOOR_SITES; j++)
        for (unsigned i = 0; i < 2; i++) {
            const DoorSite *d = doors + j;
            uint16_t mission = door_mission(d);
            const Area *a = story_map(mission);
            unsigned at = d->sensor - a->input;
            assert(at < a->n_input && !story_travel(sensors + d->sensor));
            flight(mission);
            load_pad();
            for (unsigned k = 0; k < 2; k++) {
                Fixture *f = rigs + k;
                f->c.scene = f->c.peer_scene = key(a);
                place_door(f, d, i);
            }
            spin(2);
            if (!admitted(0) || !admitted(1)) {
                cycle(CAMPAIGN_CONFIRM, 0);
                spin(3);
                cycle(0, CAMPAIGN_CONFIRM);
                spin(3);
            }
            select_rig(i);
            assert(bridge.active && !story_shutter_wait(&active->c, d->actor, d->placement));
            assert(!run_probe(a, at, false)); /* first the actual local wait */
            assert(story_shutter_wait(&active->c, d->actor, d->placement) == !!d->single);
            assert(!story_shutter_wait(&active->c, d->actor, d->placement + 1));
            ++active->c.peer_epoch;
            assert(!story_shutter_wait(&active->c, d->actor, d->placement));
            --active->c.peer_epoch;
            if (d->single)
                single++;
            save_rig();
            spin(1);
            select_rig(i);
            assert(story_shutter_wait(&active->c, d->actor, d->placement) == !!d->single);
            save_rig();
            spin(4);
            select_rig(i);
            assert(!story_shutter_wait(&active->c, d->actor, d->placement));
            assert(run_probe(a, at, true));
            save_rig();
            spin(2);
            select_rig(i);
            assert(!story.input.door[j].since && !atomic_load(&bridge.doors[j].token));
            save_rig();
            select_rig(!i);
            Fixture *f = active;
            uintptr_t owner = (uintptr_t)f->component + 16, caller = IMAGE + 0xc12e2e;
            uint64_t token = story.input.token, h = place_door(f, d, i);
            assert(!prompt_hidden(owner, caller)); /* offered, not consumed */
            assert(run_probe(a, at, false));
            assert(!prompt_hidden(owner, caller));
            if (i)
                put16(f->label, 2, 'x'); /* first read has no trustworthy placement */
            save_rig();
            spin(1);
            select_rig(!i);
            DoorReceipt *r = bridge.doors + j;
            if (i) {
                assert(!atomic_load(&r->token) && !prompt_hidden(owner, caller));
                place_door(f, d, i);
                save_rig();
                spin(1);
                select_rig(!i);
            }
            if (atomic_load(&r->token) != token || atomic_load(&r->handle) != h) {
                Target observed = {0};
                fprintf(stderr,
                        "Door fixture: m=%u slot=%u side=%u consumed=%u live=%u sync=%u scene=%u "
                        "actor=%u label=%d vs %u match=%u\n",
                        mission, at, i, !!story.input.door[j].since,
                        atomic_load(&bridge.active) == token, f->c.synced, access_scene(&f->c),
                        read_target(&f->c, a, sensors + d->sensor, &observed),
                        enemy_call(memory, (uintptr_t)f->target, (uintptr_t)f->modules),
                        d->placement, atomic_load(&r->handle) == h);
                exit(1);
            }
            uint8_t copy[sizeof f->component];
            memcpy(copy, f->component, sizeof copy);
            assert(!door_unavailable(IMAGE, owner, caller)); /* outside Talk */
            assert(!prompt_hidden(owner, caller + 1));
            assert(!prompt_hidden((uintptr_t)f->component, caller));
            put32(f->talks, 0x50, 515);
            put32(f->query, 0x10, 515);
            assert(!prompt_hidden(owner, caller)); /* archive scan */
            place_door(f, d, i);
            put32(f->talks, 0x74, key(a) ^ 256);
            assert(!prompt_hidden(owner, caller));
            place_door(f, d, i);
            put32(f->target, 0x380, d->actor + 1);
            assert(!prompt_hidden(owner, caller));
            place_door(f, d, i);
            put64(f->target, 8, h + 1);
            assert(!prompt_hidden(owner, caller));
            put64(f->target, 8, h);
            put64(f->talks, 0x60, h + 1);
            assert(!prompt_hidden(owner, caller));
            put64(f->talks, 0x60, h);
            f->target[0x90] = 4;
            assert(!prompt_hidden(owner, caller));
            f->target[0x90] = 5;
            atomic_store(&bridge.active, token + 256);
            assert(!prompt_hidden(owner, caller));
            atomic_store(&bridge.active, token);
            callback_clock += FRESH;
            assert(!prompt_hidden(owner, caller));
            callback_clock -= FRESH;
            assert(!atomic_load(&r->omitted));
            assert(prompt_hidden(owner, caller) && prompt_hidden(owner, caller));
            assert(atomic_load(&r->omitted) == token && !memcmp(copy, f->component, sizeof copy));
            save_rig();
            spin(1);
            select_rig(!i);
            assert(story.input.door[j].reported);
            /* Beyond the old 16-second window: same attempt only. */
            if (d->mst == 370) {
                save_rig();
                spin(140);
                select_rig(!i);
                assert(prompt_hidden(owner, caller));
            }
            reset_inputs();
            assert(!prompt_hidden(owner, caller));
            treated++;
            refused += 14 + i;
        }
    assert(single == 36);
    printf("door prompts: %u mirrored gate completions, %u controls, %u completion-only starts, no "
           "meter writes\n",
           treated, refused, single);
}
