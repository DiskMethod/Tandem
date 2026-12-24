/* Real occurrence: both title leases are armed, garage map 9001 loads,
   no menu sample is available, and only one pilot enters Training. */
static void personal_test(void) {
    unsigned visits = 0;

    enum { MATCHES = sizeof arena_matches / sizeof *arena_matches };

    uint32_t arena_ids = 0;
    for (unsigned side = 0; side < 2; side++)
        for (unsigned k = 0; k < 8 + MATCHES; k++)
            for (unsigned path = 0; path < 4; path++) {
                reset();
                spin(7);
                for (unsigned i = 0; i < 2; i++) {
                    assert(rigs[i].cache.me.duo.armed);
                    enter(&rigs[i], 9001, i);
                }
                spin(7);
                for (unsigned i = 0; i < 2; i++)
                    assert(!rigs[i].controls.cue_scope && !rigs[i].out.duo.armed);
                uint16_t id = k < 7 ? 9200 + k : k == 7 ? 9100 : arena_matches[k - 8].mission;
                assert(story_personal(id) && story_activity(id) == STORY_NONE);
                if (k >= 8) {
                    assert(arena_opponent(id, arena_matches[k - 8].opponent)
                           && !strcmp(story_personal_name(id), "Arena"));
                    arena_ids |= 1u << (id - 9400);
                }
                Fixture *a = &rigs[side], *b = &rigs[!side];
                enter(a, id, 10);
                if (path == 1 || path == 2)
                    enter(b,
                          path == 1 ? id
                          : k >= 8  ? arena_matches[(k - 7) % MATCHES].mission
                                    : 9206,
                          11);
                else if (path == 3)
                    b->c.mission_view = (uintptr_t)b->view;
                spin(5);
                assert(!preplay(side, 200010 + k));
                if (path == 1 || path == 2)
                    assert(!preplay(!side, 200010 + (path == 1 ? k : 6)));
                cycle(CAMPAIGN_PAUSE, CAMPAIGN_SKIP);
                spin(5);
                for (unsigned i = 0; i < 2; i++) {
                    Fixture *f = &rigs[i];
                    PointBook book;
                    assert(!admitted(i) && !f->controls.wait && !f->controls.cue_scope
                           && !f->out.duo.armed);
                    assert(!f->pauses && !f->out.pause && !f->out.live && !f->out.cue.phase);
                    assert(!f->controls.skip && !f->controls.activity && !f->controls.reel.active);
                    assert(!story_point_facts(&f->c, &book) && !story_decision(&f->c).kind);
                    assert(!f->launches && !f->retirements && !f->out.plan.kind);
                }
                assert(a->cache.quiet);
                ++visits;
            }
    assert(visits == 392 && arena_ids == (0x1ffffu ^ (1u << 7)));
    assert(strcmp(story_personal_name(9407), "Arena"));
    /* A lost connection during personal play does not arm a campaign
       barrier. Reopen both lists, accept a real mission, and fly. */
    for (unsigned i = 0; i < 2; i++)
        rigs[i].c.linked = false;
    spin(25);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        assert(!f->controls.wait && !f->controls.waiting);
        f->c.linked = true;
        put32(f->movie_data, 0x150, 0);
        enter(f, 9001, 15 + i);
        f->c.mission_view = (uintptr_t)f->view;
        put32(f->view, 0x5c4, 1);
    }
    spin(9);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(4);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(6);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        assert(f->launches == 1 && f->cache.post);
        enter(f, 2020, 21 + i);
    }
    spin(9);
    assert(admitted(0) && admitted(1));
    assert(preplay(0, 200010)); /* the real shared movie is still gated */
    /* Entering training between the list vote and the launch drops
       only the uncommitted request. Never carry it into the next menu. */
    for (unsigned i = 0; i < 2; i++) {
        order_setup();
        enter(&rigs[i], 9200, 39);
        spin(8);
        for (unsigned j = 0; j < 2; j++) {
            assert(!rigs[j].cache.post && !rigs[j].cache.departure.pending);
            assert(!rigs[j].mail.issued && !rigs[j].controls.wait && !rigs[j].controls.cue_scope);
        }
    }
    printf("Personal: %u solo or concurrent visits, no movie, pause, deployment or recovery "
           "crossover; campaign reentry\n",
           visits);
}
