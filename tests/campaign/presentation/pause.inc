static void native_pause_test(void) {
    for (unsigned local = 0; local < 2; local++) {
        Fixture *a = &rigs[local], *b = &rigs[!local];
        for (unsigned closer = 0; closer < 2; closer++) {
            flight(2010);
            a->drops = 3;
            assert(!a->controls.screen && !b->controls.screen);
            native_start_button(local, 7, 1);
            a->c.engine = false;
            spin(10);
            assert(a->cache.me.pause && b->cache.me.opened && a->cache.me.opened
                   && b->cache.me.pause);
            assert(!a->pauses && b->pauses == 1);
            put64(rigs[closer].root, 0x68, 0);
            spin(8);
            assert(!a->cache.me.pause && !b->cache.me.pause);
            assert(!rigs[closer].resumes && rigs[!closer].resumes == 1);
        }
        flight(2010);
        native_start_button(local, 6, 1);
        spin(8);
        assert(!a->cache.me.pause && !b->pauses);
        flight(2010);
        native_start_button(local, 7, 2);
        spin(8);
        assert(!a->cache.me.pause && !b->pauses);
        flight(2010);
        put32(a->session, 8, 1);
        native_start_button(local, 7, 1);
        spin(8);
        assert(!a->cache.me.pause && !b->pauses);
        flight(2010);
        native_start_button(local, 7, 1);
        spin(5);
        put64(a->root, 0x78, 128000);
        put64(b->root, 0x68, 0);
        spin(4);
        assert(!a->resumes); /* never dismiss a new prompt */
        put64(a->root, 0x78, 0);
        spin(3);
        assert(a->resumes == 1);
    }
    puts("Esc/Start: real request lifecycle, either pilot, halted engine, skew, packet loss, "
         "prompt and unrelated generation");
}

static void pause_test(void) {
    flight(2010);
    rigs[1].drops = 3;
    cycle(0, CAMPAIGN_PAUSE);
    spin(8);
    assert(rigs[0].pauses == 1 && rigs[1].pauses == 1 && story_paused() && story.me.opened);
    cycle(CAMPAIGN_PAUSE, 0);
    spin(5);
    assert(!story_paused() && rigs[0].resumes == 1 && rigs[1].resumes == 1);
    cycle(CAMPAIGN_PAUSE, CAMPAIGN_PAUSE);
    spin(4);
    assert(story_paused() && rigs[0].pauses == 2 && rigs[1].pauses == 2);
    /* Same action address but different generation: this is not ours. */
    put64(rigs[1].root, 0x70, 99);
    spin(7);
    assert(!story_paused() && rigs[1].resumes == 1 && rigs[0].resumes == 2);
    flight(2010);
    cycle(CAMPAIGN_PAUSE, 0);
    spin(4);
    rigs[0].c.linked = rigs[1].c.linked = false;
    spin(2);
    /* The existing pause becomes the disconnect hold. No live frame
       between the two leases, and no second menu pushed on the stack. */
    for (unsigned i = 0; i < 2; i++)
        assert(rigs[i].pauses == 1 && !rigs[i].resumes && rigs[i].controls.waiting
               && !rigs[i].controls.opened);
    flight(2010);
    /* User Esc manually opened the validated pause while linked. */
    rigs[0].controls.screen = clock_ms + 120;
    ptr(rigs[0].root, 0x68, rigs[0].misc);
    put64(rigs[0].root, 0x70, 72);
    spin(6);
    assert(rigs[1].pauses == 1 && rigs[0].pauses == 0 && story_paused());
    put64(rigs[0].root, 0x68, 0);
    spin(6);
    assert(!story_paused() && rigs[1].resumes == 1);
    flight(2010);
    rigs[1].forbidden = true;
    cycle(CAMPAIGN_PAUSE, 0);
    spin(6);
    assert(!story_paused() && !rigs[1].pauses && rigs[0].resumes == 1);
    puts("pause: either pilot, concurrent press, stale ticket, link loss, native Esc, failure "
         "release");
}

static void skip_test(void) {
    flight(2010);
    for (unsigned j = 0; j < 2; j++) {
        put32(rigs[j].movie_data, 0x150, 3);
        put32(rigs[j].item, 0xb8, 1000 + j);
        rigs[j].c.world = rigs[j].c.engine = false;
    }
    spin(6);
    cycle(CAMPAIGN_SKIP, CAMPAIGN_SKIP);
    spin(2);
    assert(!story_skippable() && !rigs[0].skips && !rigs[1].skips);
    put32(rigs[1].item, 0xb8, 1000);
    put8(rigs[1].item, 0x130, 1);
    spin(4);
    assert(!story_skippable());
    put8(rigs[1].item, 0x130, 0);
    spin(5);
    assert(story_skippable());
    select_rig(0);
    uint64_t first = story_skip_ticket();
    assert(first);
    rigs[0].c.action_clip = first;
    rigs[0].bind_press = true;
    cycle(CAMPAIGN_SKIP, 0);
    spin(6);
    assert(!rigs[0].skips && !rigs[1].skips);
    select_rig(0);
    assert(story_decision(&active->c).kind == ASK_SKIP);
    rigs[1].drops = 3;
    cycle(0, CAMPAIGN_SKIP);
    spin(8);
    assert(rigs[0].skips == 1 && rigs[1].skips == 1);
    for (unsigned j = 0; j < 2; j++)
        put32(rigs[j].movie_data, 0x150, 0);
    spin(22);
    for (unsigned j = 0; j < 2; j++)
        put32(rigs[j].movie_data, 0x150, 3);
    spin(7);
    assert(story_skippable() && rigs[0].skips == 1 && rigs[1].skips == 1);
    select_rig(0);
    assert(story_skip_ticket() && story_skip_ticket() != first);
    rigs[0].bind_press = true;
    cycle(CAMPAIGN_SKIP, 0);
    assert(!rigs[0].cache.me.skip);
    puts("skip: two votes, different clips, inhibited scene, lost receipts, no repeated skip");
}
