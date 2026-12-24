/* Full story polling before the launcher sees a single recovery fact. */
static void points_story_test(void) {
    PointBook book = {0};
    reset();
    spin(8);
    select_rig(0);
    unsigned flag = story_point_facts(&active->c, &book);
    assert(flag == PR_REST && !(book.cleared | book.available));
    for (unsigned i = 0; i < CONTRACTS; i++) {
        menus(0, 0);
        for (unsigned j = 0; j < 2; j++) {
            Fixture *f = &rigs[j];
            uint16_t id = contracts[i].id;
            /* Full journal order differs from menu order. */
            put32(f->journal, 8, 1);
            put32(f->entries[0], 0, 2);
            put32(f->entries[0], 4, id);
            f->c.mission_view = 0;
            f->c.mission = f->state.mission = 9001;
        }
        spin(7);
        for (unsigned j = 0; j < 2; j++) {
            select_rig(j);
            assert(story_point_facts(&active->c, &book) == PR_REST); /* a map isn't a menu */
            atomic_store(&bridge.lobby, (callback_clock << 8) | LOBBY_GARAGE);
            flag = story_point_facts(&active->c, &book);
            assert(flag == (PR_REST | PR_GARAGE | PR_BOOKS)
                   && book.cleared == bit_for(contracts[i].id));
            story.peer.locked ^= 1;
            assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
            story.peer.locked ^= 1;
            story.peer.available ^= 1;
            assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
            story.peer.available ^= 1;
            story.me.film = 1;
            assert(!story_point_facts(&active->c, &book));
            story.me.film = 0;
            story.post = 438;
            assert(story_point_facts(&active->c, &book) == PR_AWAY);
            story.post = 0;
            story.rx = active->c.now - 900;
            assert(!story_point_facts(&active->c, &book));
        }
    }
    menus(0, 0);
    for (unsigned k = 0; k < 13; k++) {
        put32(rigs[0].flow, 0xcb4, 1u << k);
        spin(4);
        select_rig(0);
        assert(story.writer == WRITER_PENDING);
        assert(story_point_facts(&active->c, &book) == (PR_REST | PR_GARAGE | PR_WRITING));
    }
    put32(rigs[0].flow, 0xcb4, 0);
    for (unsigned profile = 0; profile <= 1; profile++) {
        put32(rigs[0].flow, 0xcbc, profile);
        spin(4);
        select_rig(0);
        assert(story.writer == WRITER_PENDING);
        assert(story_point_facts(&active->c, &book) == (PR_REST | PR_GARAGE | PR_WRITING));
    }
    put32(rigs[0].flow, 0xcbc, UINT32_MAX);
    for (unsigned k = 1; k <= 6; k++) {
        put32(rigs[0].flow, 0xcc4, k);
        spin(4);
        select_rig(0);
        assert(story.writer == WRITER_BUSY);
        assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
    }
    put32(rigs[0].flow, 0xcc4, 0);
    spin(4);
    select_rig(0);
    assert(story_point_facts(&active->c, &book) & PR_LIST);
    active->c.mission_view = 0; /* runtime drops the temporary view BEFORE points_sample */
    assert(story_point_facts(&active->c, &book) & PR_LIST);
    uint64_t menu = story.menu_at;
    story.menu_at = active->c.now - MENU_MS;
    assert(!(story_point_facts(&active->c, &book) & PR_LIST));
    story.menu_at = menu;
    uint64_t mask = story.menu.mask;
    story.menu.mask = 0;
    assert(!(story_point_facts(&active->c, &book) & PR_LIST));
    story.menu.mask = mask;
    story.peer.menu_mode = MODE_REPLAY;
    assert(!(story_point_facts(&active->c, &book) & PR_LIST));
    story.peer.menu_mode = MODE_STORY;
    story.peer.menu_mask = bit_for(6000);
    assert(!(story_point_facts(&active->c, &book) & PR_LIST));
    flight(2010);
    select_rig(0);
    assert(story_point_facts(&active->c, &book) == PR_AWAY);
    puts("Recovery: 59 matching journals x both roles, title/garage/flight, 13 queued and 6 active "
         "writer states, menu and movie boundaries");
}
