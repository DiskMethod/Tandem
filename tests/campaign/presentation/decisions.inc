/* F2 and game updates occur on different schedules. A stale panel
   cannot grant a vote after the native task or its partner changes. */
static StoryDecision current_choice(unsigned side) {
    select_rig(side);
    return story_decision(&active->c);
}

static void vote_as_seen(unsigned side, StoryDecision q, unsigned action) {
    Fixture *f = &rigs[side];
    f->bind_press = true;
    f->bound = q;
    cycle(side ? 0 : action, side ? action : 0);
    assert(!f->bind_press);
}

static void bind_checkpoint_test(void) {
    for (unsigned side = 0; side < 2; side++) {
        flight(2010);
        select_rig(side);
        assert(!story_retry_request(&active->c).kind);
        vote_as_seen(side, (StoryDecision){0}, CAMPAIGN_RETRY);
        assert(!rigs[side].cache.me.retry && !rigs[side].cache.me.plan.kind);
        set_checkpoint(&rigs[side], 911);
        spin(6);
        select_rig(side);
        assert(!story_retry_request(&active->c).kind);
        set_checkpoint(&rigs[!side], 911);
        spin(6);
        select_rig(side);
        StoryDecision d = story_retry_request(&active->c);
        assert(d.kind == ASK_RETRY && d.marker == 911 && d.cell && d.local && d.peer);
        for (unsigned i = 0; i < 7; i++) {
            StoryDecision bad = d;
            if (!i)
                bad.cell++;
            if (i == 1)
                bad.marker++;
            if (i == 2)
                bad.ticket++;
            if (i == 3)
                bad.local++;
            if (i == 4)
                bad.peer++;
            if (i == 5)
                bad.room++;
            if (i == 6)
                bad.mode++;
            vote_as_seen(side, bad, CAMPAIGN_RETRY);
            assert(!rigs[side].cache.me.retry && !rigs[side].cache.me.plan.kind);
        }
        vote_as_seen(side, d, CAMPAIGN_RETRY);
        spin(4);
        StoryDecision answer = current_choice(!side);
        assert(answer.kind == ASK_RETRY && answer.cell == d.cell && answer.marker == 911);
        vote_as_seen(!side, answer, CAMPAIGN_CONFIRM);
        spin(12);
        assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
    }
    puts("Checkpoint request: no empty or unilateral target, 14 stale commands refused, both roles "
         "retried.");
}

static void decision_tests(void) {
    bind_checkpoint_test();
    menus(1, 0);
    StoryDecision host = current_choice(0), guest = current_choice(1);
    assert(host.kind == ASK_LIST && host.mission == 2020 && !guest.kind);
    /* Same menu object but a different highlight before AC6's next step. */
    put32(rigs[0].view, 0x5c4, 0);
    vote_as_seen(0, host, CAMPAIGN_CONFIRM);
    assert(!rigs[0].cache.me.plan.ticket);
    put32(rigs[0].view, 0x5c4, 1);
    spin(2);
    host = current_choice(0);
    vote_as_seen(0, host, CAMPAIGN_CONFIRM);
    spin(4);
    guest = current_choice(1);
    assert(guest.kind == ASK_SORTIE && guest.mission == 2020
           && story_accepts(&guest, CAMPAIGN_CONFIRM));
    for (unsigned j = 0; j < 6; j++) {
        StoryDecision wrong = guest;
        if (j == 0)
            wrong.ticket++;
        if (j == 1)
            wrong.mode++;
        if (j == 2)
            wrong.mission++;
        if (j == 3)
            wrong.peer++;
        if (j == 4)
            wrong.kind = ASK_RESTART;
        if (j == 5)
            wrong.room++;
        vote_as_seen(1, wrong, j % 2 ? CAMPAIGN_DECLINE : CAMPAIGN_CONFIRM);
        assert(rigs[1].cache.me.plan.stage == PLAN_PROPOSED
               && rigs[1].cache.me.plan.vote != VOTE_YES);
    }
    vote_as_seen(1, guest, CAMPAIGN_CONFIRM);
    spin(6);
    assert(rigs[0].launches == 1 && rigs[1].launches == 1);
    order_setup();
    guest = current_choice(1);
    assert(guest.kind == ASK_PREP && story_accepts(&guest, CAMPAIGN_DECLINE)
           && !story_accepts(&guest, CAMPAIGN_CONFIRM));
    vote_as_seen(1, guest, CAMPAIGN_DECLINE);
    spin(5);
    assert(!rigs[0].cache.post && !rigs[1].cache.post);
    flight(2080);
    host = current_choice(0);
    guest = current_choice(1);
    assert(host.kind == ASK_ROUTE && guest.kind == ASK_ROUTE);
    vote_as_seen(0, host, CAMPAIGN_CONFIRM);
    vote_as_seen(1, guest, CAMPAIGN_CONFIRM);
    spin(4);
    assert(admitted(0) && admitted(1));
    flight(2025);
    assert(!current_choice(0).kind && !current_choice(1).kind);
    choose(0, 58, 1, 0);
    spin(4);
    guest = current_choice(1);
    assert(guest.kind == ASK_MISSING && guest.actions == ASK_NO);
    choose(1, 58, 1, 0);
    choose(0, 58, 0, 1);
    choose(1, 58, 0, 2);
    spin(5);
    guest = current_choice(1);
    host = current_choice(0);
    assert(guest.kind == ASK_CHOICE && guest.option == 1 && host.actions == ASK_NO);
    StoryDecision old = guest;
    old.option = 2;
    vote_as_seen(1, old, CAMPAIGN_CONFIRM);
    assert(rigs[1].cache.me.answer == 2);
    vote_as_seen(1, guest, CAMPAIGN_CONFIRM);
    spin(6);
    assert(rigs[1].cache.me.answer == 1 && rigs[0].cache.me.released == 1);
    for (unsigned side = 0; side < 2; side++) {
        flight(2010);
        for (unsigned i = 0; i < 2; i++)
            set_checkpoint(&rigs[i], 911);
        spin(4);
        cycle(side ? CAMPAIGN_RETRY : 0, side ? 0 : CAMPAIGN_RETRY);
        spin(4);
        StoryDecision q = current_choice(side), stale = q;
        assert(q.kind == ASK_RETRY && q.marker == 911 && q.actions == (ASK_YES | ASK_NO));
        stale.marker--;
        vote_as_seen(side, stale, CAMPAIGN_CONFIRM);
        spin(3);
        assert(!rigs[0].retries && !rigs[1].retries);
        vote_as_seen(side, q, CAMPAIGN_CONFIRM);
        spin(12);
        assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
        flight(2010);
        cycle(side ? CAMPAIGN_RESTART : 0, side ? 0 : CAMPAIGN_RESTART);
        spin(5);
        assert(current_choice(side).kind == ASK_RESTART);
        vote_as_seen(side, q, CAMPAIGN_CONFIRM);
        spin(3);
        assert(!rigs[0].retries && !rigs[1].retries);
        vote_as_seen(side, current_choice(side), CAMPAIGN_CONFIRM);
        spin(12);
        assert(rigs[0].retries == 1 && rigs[1].retries == 1 && !rigs[0].cp_retries);
        flight(2010);
        rigs[0].c.down = rigs[1].c.down = true;
        spin(5);
        q = current_choice(side);
        assert(!q.kind);
        vote_as_seen(side, stale, CAMPAIGN_DECLINE);
        spin(70);
        assert(rigs[0].defeats == 1 && rigs[1].defeats == 1);
        assert(!rigs[0].retries && !rigs[1].retries);
        /* A stale panel during a wipe must not answer, veto or release a
           simultaneous AC6 story question. */
        flight(2025);
        for (unsigned i = 0; i < 2; i++) {
            choose(i, 58, 1, 0);
            choose(i, 58, 0, i + 1);
        }
        spin(5);
        assert(current_choice(1).kind == ASK_CHOICE);
        rigs[0].c.down = rigs[1].c.down = true;
        spin(4);
        q = current_choice(side);
        assert(q.kind == ASK_CHOICE);
        vote_as_seen(side, stale, CAMPAIGN_DECLINE);
        spin(6);
        assert(rigs[side].defeats == 1);
        for (unsigned i = 0; i < 2; i++) {
            const StoryFrame *m = &rigs[i].cache.me;
            assert(!m->veto && m->answer == i + 1 && !m->agreed && !m->released);
        }
    }
    puts("F2 identity: real list, changed target, cancel preparation, route, absent prompt, "
         "explicit option, both lead orders and no artificial wipe question.");
}
