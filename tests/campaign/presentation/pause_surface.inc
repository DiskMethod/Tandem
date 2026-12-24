/* Reproduce the physical controller's MainTop shapes. Both System
   and the Yes/No question keep the same Back predicate and ticket. */
static void model_pause(unsigned side, unsigned block) {
    select_rig(side);
    Fixture *f = active;
    put64(f->root, 0, IMAGE + 0x3918238);
    put64(f->misc, 0, IMAGE + 0x3b3a0d8);
    ptr(f->root, 0x180, f->button_owner);
    put64(f->button_owner, 0, IMAGE + 0x3918378);
    put64(f->root, 0x138, 0);
    put64(f->root, 0x78, 0);
    put64(f->root, 0x1e8, 0);
    put8(f->root, 0x140, 0);
    ptr(f->manager, 0xa0, f->active_menu[0]);
    f->active_menu[0][0x19] = 1;
    ptr(f->active_menu[0], 8, f->active_menu[1]);
    ptr(f->active_menu[1], 0, f->active_menu[0]);
    ptr(f->active_menu[1], 16, f->active_menu[0]);
    ptr(f->active_menu[1], 0x28, f->panel_name[1]);
    for (unsigned i = 0; i < sizeof("01_MainMenu"); i++)
        f->panel_name[1][i] = "01_MainMenu"[i];
    put8(f->manager, 0x11, 1);
    put8(f->manager, 0x70, 7);
    put8(f->manager, 0x76, 0);
    put8(f->manager, 0x4f, 3);
    ptr(f->view, 0xce0, f->panel_name[1]);
    put64(f->view, 0, IMAGE + STORY_GARAGE_XML);
    put64(f->view, 0x60, 1);
    put32(f->view, 0x5c0, 5);
    put32(f->view, 0x5c4, 0);
    ptr(f->view, 0xd98, f->rows);
    ptr(f->view, 0xda0, f->rows + 5);
    const unsigned captions[] = {120004, 120002, 120003, 0, 120001};
    for (unsigned i = 0; i < 5; i++)
        put32(f->rows[i], 0x10, captions[i]);
    switch (block) {
        case 1:
            put8(f->manager, 0x70, 3);
            put8(f->manager, 0x4f, 7);
            break;
        case 2:
            put8(f->manager, 0x70, 3);
            put8(f->manager, 0x76, 7);
            break;
        case 3:
            put8(f->manager, 0x76, 1);
            break;
        case 4:
            put8(f->manager, 0x4f, 7);
            break;
        case 5:
            put64(f->root, 0, IMAGE + 0x3918230);
            break;
        case 6:
            put64(f->button_owner, 0, IMAGE + 0x3918370);
            break;
        case 7:
            put64(f->misc, 0, IMAGE + 0x3b3a0d0);
            break;
        case 8:
            put64(f->root, 0x78, 1);
            break;
        case 9:
            put64(f->root, 0x138, 1);
            break;
        case 10:
            put64(f->root, 0x1e8, 1);
            break;
        case 11:
            put8(f->root, 0x140, 1);
            break;
        case 12:
            put8(f->manager, 0x11, 0);
            break;
        case 13:
            put32(f->rows[2], 0x10, 0);
            break;
        case 14:
            put64(f->view, 0x60, 2);
            break;
        case 15:
            ptr(f->active_menu[1], 0x28, f->panel_name[0]);
            break;
        case 16:
            put8(f->manager, 0x70, 3);
            break;
    }
    atomic_fetch_add(&control.menu_turn, 1);
    owned.plain_turn = owned.plain_generation = 0;
    xml_observe((uintptr_t)f->view, (uintptr_t)f->misc);
    if (block == 17)
        atomic_fetch_add(&control.menu_turn, 1);
    if (block == 18)
        owned.plain_generation++;
    if (block == 19)
        pause_view(memory, IMAGE, (uintptr_t)f->rows, (uintptr_t)(f->rows + 5), clock_ms, false);
    save_rig();
}

/* One pilot dismisses their own pause while the other is looking at
   System, a question or the CO-OP child. Run actual map steps without
   a native stop on the returning side: the menu owner and the map vote
   are independent, so counting menu closes alone misses a split. */
static void nested_step(unsigned side, unsigned shape, unsigned button) {
    clock_ms += 16;
    for (unsigned i = 0; i < 2; i++) {
        if (rigs[i].owner.ticket.action)
            read_covered(i);
        else
            read_local(i, 0);
    }
    if (rigs[side].owner.ticket.action)
        model_pause(side, shape);
    for (unsigned i = 0; i < 2; i++)
        step(i, i == side ? 0 : button);
}

static void nested_pause_test(void) {
    unsigned tests = 0, spills = 0, split = 0, stuck = 0;
    for (unsigned side = 0; side < 2; side++)
        for (unsigned native = 0; native < 2; native++)
            for (unsigned shape = 0; shape < 3; shape++)
                for (unsigned lost = 0; lost < 3; lost++) {
                    flight(7920);
                    read_owners();
                    native_start_button(side, 7, 1);
                    Fixture *owner = rigs + side, *other = rigs + !side;
                    for (unsigned n = 0; n < 24; n++)
                        nested_step(side, 0, 0);
                    assert(owner->controls.opened && other->controls.opened);
                    other->drops = lost;
                    if (native)
                        put64(other->root, 0x68, 0);
                    unsigned before = read_run[!side];
                    bool unpaused = false;
                    /* The cover appears on the SAME turn as Escape. It can remain
                       longer than the normal pause menu acquisition timeout. */
                    for (unsigned i = 0; i < 390; i++) {
                        nested_step(side, shape == 2 ? 19 : shape + 1,
                                    !i && !native ? CAMPAIGN_PAUSE : 0);
                        unpaused |=
                            !owner->cache.me.pause || !other->cache.me.pause || owner->resumes;
                    }
                    spills += read_run[!side] - before;
                    split += unpaused;
                    assert(other->cache.me.opened == PAUSE_BACK
                           && other->cache.cue == CUE_PAUSE_BACK);
                    assert(!owner->cache.cue && other->controls.pages.pause_ack
                           && other->controls.pages.pause_ack == other->cache.pause_token);
                    assert(frame_valid(&other->out));
                    StoryFrame bad = other->out;
                    bad.opened++;
                    assert(!frame_valid(&bad));
                    bad = other->out;
                    bad.pause = 0;
                    assert(!frame_valid(&bad));
                    bad = other->out;
                    bad.film = 1;
                    assert(!frame_valid(&bad));
                    owner->drops = lost;
                    for (unsigned i = 0; i < 38; i++)
                        nested_step(side, 0, 0);
                    stuck +=
                        !!(owner->cache.me.pause || other->cache.me.pause || owner->resumes != 1
                           || other->resumes != !native || other->controls.pages.hold
                           || owner->controls.pages.hold || other->cache.cue
                           || read_run[!side] == before || !read_run[side]);
                    tests++;
                }
    printf("Pause handoff: %u child overlaps, %u early advances, %u split, %u stuck.\n", tests,
           spills, split, stuck);
    fflush(stdout);
    assert(tests == 36 && !spills && !split && !stuck);
    for (unsigned side = 0; side < 2; side++) {
        flight(7920);
        read_owners();
        native_start_button(side, 7, 1);
        Fixture *owner = rigs + side, *other = rigs + !side;
        for (unsigned n = 0; n < 24; n++)
            nested_step(side, 0, 0);
        put64(other->root, 0x68, 0);
        for (unsigned n = 0; n < 24; n++)
            nested_step(side, 2, 0);
        unsigned start = read_run[!side];
        assert(other->cache.me.opened == PAUSE_BACK && owner->controls.resume);
        owner->drops = other->drops = 500;
        for (unsigned n = 0; n < 100; n++) {
            nested_step(side, 2, 0);
            /* The archive reader normally retires after 650 ms. No
               uncovered step until the departure hold takes custody. */
            assert(read_run[!side] == start && !owner->resumes && !other->resumes);
        }
        assert(!owner->controls.resume && owner->controls.waiting && other->controls.waiting);
    }
}

static void pause_surface_test(void) {
    nested_pause_test();
    for (unsigned side = 0; side < 2; side++)
        for (unsigned test = 0; test < 3; test++) {
            flight(7920);
            spin(6);
            native_start_button(side, 7, 1);
            spin(7);
            Fixture *owner = rigs + side, *other = rigs + !side;
            assert(owner->controls.opened && other->controls.opened);
            owner->c.engine = other->c.engine = false;
            model_pause(side, 0);
            assert(pause_uncovered(memory, IMAGE, (uintptr_t)owner->manager, (uintptr_t)owner->root,
                                   &owned));
            assert(!menu_empty(memory, (uintptr_t)owner->manager, (uintptr_t)owner->root));
            for (unsigned n = 1; n <= 19; n++) {
                model_pause(side, n);
                assert(!pause_uncovered(memory, IMAGE, (uintptr_t)owner->manager,
                                        (uintptr_t)owner->root, &owned));
            }
            model_pause(side, 2);
            if (test == 0)
                put64(other->root, 0x68, 0);
            if (test == 1)
                accepted_exit(!side, 2);
            if (test == 2)
                cycle(side ? CAMPAIGN_RETURN : 0, side ? 0 : CAMPAIGN_RETURN);
            for (unsigned i = 0; i < 30; i++) {
                model_pause(side, i < 15 ? 2 : 1);
                cycle(0, 0);
                assert(!owner->retirements && !owner->resumes);
            }
            for (unsigned i = 0; i < 6 && !owner->resumes && !owner->retirements; i++) {
                model_pause(side, 0);
                cycle(0, 0);
            }
            assert(owner->resumes == !test && owner->retirements == !!test);
            assert(other->retirements == (test == 2) && !owner->retries);
        }
    puts("Pause owner: physical Esc in either role; 114 vetoes, peer resume, native quit and CO-OP "
         "return without closing a child.");
}
