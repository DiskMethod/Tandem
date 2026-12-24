static void duo_test(void) {
    /* The faster game starts before the other player has finished the
       introduction. Only our pause is closed after both copies agree. */
    reset();
    spin(6);
    assert(rigs[0].cache.me.duo.armed && rigs[1].cache.me.duo.armed
           && strstr(story_status(), "Paired."));
    assert(rigs[0].cache.cue == CUE_PAIRED && rigs[1].cache.cue == CUE_PAIRED);
    enter(&rigs[0], 2010, 0);
    spin(118);
    assert(!admitted(0) && !admitted(1));
    assert(rigs[0].cache.me.duo.state == DUO_LOADING && rigs[0].pauses == 1 && !rigs[0].resumes);
    assert(!rigs[1].pauses);
    rigs[0].c.engine = false;
    enter(&rigs[1], 2010, 1);
    spin(6);
    assert(admitted(0) && admitted(1) && rigs[0].resumes == 1);
    assert(!rigs[0].cache.departure.hold && !rigs[0].controls.waiting);
    rigs[0].c.engine = true;
    /* Brief two-way gap: retain this attempt, never call Retry. */
    rigs[0].c.linked = rigs[1].c.linked = false;
    spin(24);
    assert(!admitted(0) && !admitted(1) && rigs[0].controls.waiting && rigs[1].controls.waiting);
    rigs[0].c.linked = rigs[1].c.linked = true;
    spin(8);
    assert(admitted(0) && admitted(1) && !rigs[0].retries && !rigs[1].retries);
    /* A stream of packets without advancing echoes is not a live pair. */
    for (unsigned i = 0; i < 2; i++)
        set_checkpoint(&rigs[i], 911);
    spin(4);
    rigs[0].drops = 100;
    spin(95);
    assert(!admitted(0) && !admitted(1));
    for (unsigned i = 0; i < 2; i++) {
        assert(rigs[i].cache.me.duo.state == DUO_RECOVER && rigs[i].controls.waiting);
        rigs[i].c.engine = false;
    }
    rigs[0].drops = 0;
    spin(10);
    assert(!admitted(0) && !admitted(1));
    cycle(CAMPAIGN_RETRY, 0);
    spin(5);
    assert(rigs[0].controls.waiting && rigs[1].controls.waiting);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(4);
    for (unsigned i = 0; i < 2; i++) {
        assert(!rigs[i].controls.waiting && !rigs[i].retries);
        rigs[i].c.engine = true;
    }
    spin(8);
    assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
    assert(!admitted(0) && !admitted(1));
    enter(&rigs[0], 2010, 8);
    spin(18);
    assert(!admitted(0) && !admitted(1));
    enter(&rigs[1], 2010, 9);
    spin(6);
    assert(admitted(0) && admitted(1));
    assert((rigs[0].cache.me.duo.ticket & 255) == DUO_CHECKPOINT);
    /* A late pairing on exactly the same mission can't start by accident. */
    reset();
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    set_checkpoint(&rigs[0], 910);
    set_checkpoint(&rigs[1], 911);
    spin(15);
    assert(!admitted(0) && !admitted(1));
    cycle(CAMPAIGN_RETRY, 0);
    spin(7);
    assert(rigs[0].cache.me.plan.kind == PLAN_RESTART && !rigs[0].retries && !rigs[1].retries);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(6);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(8);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1 && !rigs[0].cp_retries
           && !rigs[1].cp_retries);
    enter(&rigs[0], 2010, 40);
    enter(&rigs[1], 2010, 41);
    spin(9);
    assert(admitted(0) && admitted(1) && (rigs[0].cache.me.duo.ticket & 255) == DUO_RESTART);
    /* A long desktop stall must be seen even with queued peer frames. */
    clock_ms += DUO_GRACE + 1;
    spin(8);
    assert(!admitted(0) && !admitted(1));
    assert(rigs[0].cache.me.duo.state == DUO_RECOVER && rigs[1].cache.me.duo.state == DUO_RECOVER);
    /* An unpair alone is NOT proof of a return to garage. Retain
       the local barrier, and never dismiss an active child prompt. */
    assert(rigs[0].controls.waiting && rigs[1].controls.waiting);
    ptr(rigs[0].root, 0x78, rigs[0].misc);
    cycle(CAMPAIGN_LEAVE, CAMPAIGN_LEAVE);
    assert(rigs[0].controls.waiting);
    put64(rigs[0].root, 0x78, 0);
    rigs[0].c.room = rigs[1].c.room = 0;
    rigs[0].c.linked = rigs[1].c.linked = false;
    spin(3);
    assert(rigs[0].controls.wait && rigs[1].controls.wait);
    ++rigs[0].c.epoch;
    ++rigs[1].c.epoch;
    spin(3);
    assert(rigs[0].controls.wait && rigs[1].controls.wait);
    rigs[0].c.world = rigs[1].c.world = false;
    spin(2);
    assert(!rigs[0].controls.waiting && !rigs[1].controls.waiting);
    /* Conflicting clear records cannot authorize a title load. */
    reset();
    put32(rigs[0].entries[1], 0, 3);
    spin(5);
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    spin(20);
    assert(!admitted(0) && !admitted(1));
    assert(!rigs[0].mail.active && !rigs[1].mail.active);
    puts("duo: staggered intro, transient gap, one-way loss, checkpoint regroup, late pair, "
         "restart, stalls, menu ownership, progress mismatch");
}
