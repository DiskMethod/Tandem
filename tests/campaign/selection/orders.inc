/* AC6 mission list and preparation are two different views. */
static void order_setup(void) {
    menus(1, 0);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(4);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(5);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        assert(f->cache.post && f->cache.me.order.stage == ORDER_REVIEW);
        f->c.mission_view = 0;
        put64(f->query, 0, IMAGE + 0x3871aa8);
        ptr(f->query, 0x40, f->command);
        put64(f->query, 0x48, 2);
        put64(f->command, 0, IMAGE + 0x390c0d0);
        put32(f->command, 8, 2020);
    }
    spin(15);
}

static unsigned dispatch_order(unsigned i) {
    select_rig(i);
    unsigned r = order_status((uintptr_t)active->query, clock_ms);
    save_rig();
    return r;
}

static void late_selection(void) {
    /* Deliberately keep bidirectional heartbeats alive while one pilot
       waits several minutes before agreeing. Do not simulate a clock
       jump or carry old approval over a changed journal. */
    for (unsigned mode = 0; mode < 6; mode++) {
        menus(1, 0);
        if (mode == 1) {
            put8(rigs[0].ctx, 0x48, 1);
            put8(rigs[1].ctx, 0x48, 1);
            spin(5);
        }
        cycle(CAMPAIGN_CONFIRM, 0);
        spin(mode == 0 ? 2183 : 1010);
        assert(!rigs[0].launches && !rigs[1].launches);
        assert(rigs[0].cache.me.plan.stage == PLAN_READY
               && rigs[1].cache.me.plan.stage == PLAN_PROPOSED);
        if (mode == 2)
            rigs[0].drops = 1;
        if (mode == 3)
            rigs[1].drops = 2;
        if (mode == 5) {
            put32(rigs[0].entries[3], 0, 4);
            put32(rigs[1].entries[3], 0, 4);
            spin(5);
        }
        cycle(0, mode == 4 ? CAMPAIGN_DECLINE : CAMPAIGN_CONFIRM);
        spin(12);
        if (mode >= 4) {
            assert(!rigs[0].launches && !rigs[1].launches);
            continue;
        }
        assert(rigs[0].launches == 1 && rigs[1].launches == 1);
        assert(rigs[0].cache.post && rigs[0].cache.post == rigs[1].cache.post);
    }
    /* A real delivery outage still expires. */
    menus(1, 1);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(6);
    cycle(0, CAMPAIGN_CONFIRM);
    rigs[0].drops = 1;
    cycle(0, 0);
    assert(rigs[0].cache.me.plan.stage == PLAN_RELEASED);
    rigs[0].cache.go_at = clock_ms - 9020;
    cycle(0, 0);
    assert(rigs[0].cache.me.plan.stage == PLAN_CANCELED);
    assert(!rigs[0].launches && !rigs[1].launches);
    puts("Delayed choice: 2-4 minute votes, story, replay, loss, declines, changed journal and "
         "true delivery expiry.");
}

static void order_test(void) {
    late_selection();
    for (unsigned lead = 0; lead < 2; lead++) {
        unsigned slow = !lead;
        order_setup();
        assert(rigs[lead].cache.post == rigs[slow].cache.post);
        Fixture *a = &rigs[lead], *b = &rigs[slow];
        for (unsigned j = 0; j < 8; j++) {
            uint8_t *block = j < 3 ? a->query : j < 7 ? a->command : a->session;
            unsigned bytes[] = {0, 0x40, 0x48, 0, 8, 12, 13, 8};
            block[bytes[j]] ^= 2;
            assert(dispatch_order(lead) == 0 && !a->mail.queued);
            block[bytes[j]] ^= 2;
        }
        put8(a->command, 13, 1);
        assert(dispatch_order(lead) == 0);
        put8(a->command, 13, 0);
        for (unsigned j = 0; j < 21; j++) {
            assert(dispatch_order(lead) == 1);
            spin(1);
            assert(!a->mail.issued && !b->mail.issued && !b->mail.queued);
        }
        assert(a->cache.offer.ready && !a->cache.offer.partner_ready
               && b->cache.offer.partner_ready);
        b->drops = 4;
        for (unsigned j = 0; j < 35; j++) {
            for (unsigned i = 0; i < 2; i++) {
                if (rigs[i].mail.issued)
                    continue;
                unsigned status = dispatch_order(i);
                assert(status <= 1);
                if (!status)
                    assert(rigs[!i].cache.me.order.stage >= ORDER_COMMIT);
            }
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            assert(f->cache.me.order.stage == ORDER_ISSUED);
            assert(f->mail.issued == f->cache.post && dispatch_order(i) == 3);
            f->mail.confirmed = f->cache.post;
        }
        spin(2);
        enter(a, 2020, 7);
        spin(17);
        enter(b, 2020, 11);
        spin(9);
        assert(admitted(0) && admitted(1));
        for (unsigned i = 0; i < 2; i++)
            assert(!rigs[i].mail.order && !rigs[i].cache.me.launch && !rigs[i].cache.post);
        /* About a minute after the list vote, AC6 returns the other
           pilot to the list. No command already waiting may escape. */
        for (unsigned late = 0; late < 2; late++) {
            order_setup();
            spin(496);
            uint64_t prior = a->cache.post;
            if (late) {
                assert(dispatch_order(lead) == 1);
                spin(3);
            }
            b->c.mission_view = (uintptr_t)b->view;
            b->state.selection = 2020; /* stale native selection must not mask Back */
            spin(9);
            assert(a->cache.me.order.stage == ORDER_WITHDRAW
                   && b->cache.me.order.stage == ORDER_WITHDRAW);
            assert(!a->cache.post && !b->cache.post && !a->cache.departure.pending
                   && !b->cache.departure.pending && dispatch_order(lead) == 3);
            b->state.selection = UNKNOWN;
            a->c.mission_view = (uintptr_t)a->view;
            spin(6);
            cycle(CAMPAIGN_CONFIRM, 0);
            spin(5);
            cycle(0, CAMPAIGN_CONFIRM);
            spin(7);
            assert(a->cache.post && a->cache.post != prior && b->cache.post == a->cache.post);
            assert(dispatch_order(lead) == 1 && !a->mail.issued && !b->mail.issued);
        }
        order_setup();
        assert(dispatch_order(lead) == 1);
        spin(2);
        cycle(lead ? 0 : CAMPAIGN_DECLINE, lead ? CAMPAIGN_DECLINE : 0);
        spin(5);
        assert(dispatch_order(lead) == 3 && dispatch_order(slow) == 3);
        order_setup();
        assert(dispatch_order(lead) == 1);
        spin(2);
        a->c.linked = false;
        spin(22);
        assert(dispatch_order(lead) == 3 && dispatch_order(slow) == 3);
        order_setup();
        assert(dispatch_order(lead) == 1);
        clock_ms += 2400;
        assert(dispatch_order(lead) == 3);
        spin(8);
        assert(!a->cache.post && !b->cache.post);
        order_setup();
        for (unsigned j = 0; j < 1001; j++) {
            assert(dispatch_order(lead) == 1);
            spin(1);
        }
        spin(2);
        assert(dispatch_order(lead) == 3);
    }
    puts("sortie: native action, either order, loss, same-row reselection, canceled briefings, F2, "
         "timeout and lease expiry");
}

static void hall_test(void) {
    for (unsigned early = 0; early < 2; early++) {
        unsigned slow = !early;
        flight(2010);
        spin(6);
        assert(rigs[early].cache.result.source == HALL_AFTER);
        Fixture *a = &rigs[early], *b = &rigs[slow];
        enter(a, 9001, 5);
        spin(4);
        assert(a->out.hall.source == HALL_AFTER && a->out.hall.id == 2010);
        for (unsigned k = 0; k < 54; k++) {
            assert(preplay(early, 300001));
            spin(1);
            assert(!a->controls.cue_release && !b->controls.waiting);
        }
        enter(b, 9001, 9);
        spin(2);
        assert(hall_equal(&a->out.hall, &b->out.hall));
        for (unsigned k = 0; k < 9; k++) {
            preplay(early, 300001);
            preplay(slow, 300001);
            spin(1);
        }
        assert(a->controls.cue_passed && b->controls.cue_passed && a->out.film && b->out.film);
        assert(!a->out.live && !b->out.live);
        put32(a->movie_data, 0x150, 0);
        put32(b->movie_data, 0x150, 0);
        spin(6);
        a->c.mission_view = (uintptr_t)a->view;
        spin(6);
        assert(!a->out.hall.source && !a->controls.cue_scope);

        flight(2010);
        spin(6);
        enter(a, 9001, 5);
        enter(b, 9001, 9);
        b->cache.result.wing++;
        spin(3);
        for (unsigned k = 0; k < 15; k++) {
            assert(preplay(early, 300001) && preplay(slow, 300001));
            spin(1);
        }
        assert(!a->controls.cue_release && !b->controls.cue_release);
        order_setup();
        assert(a->out.hall.source == HALL_BRIEF);
        a->mail.prepare_view = a->cache.post;
        b->mail.prepare_view = b->cache.post;
        spin(3);
        assert(!a->out.hall.source && !a->controls.cue_scope); /* personal briefing */
        for (unsigned k = 0; k < 12; k++) {
            if (!a->mail.issued)
                dispatch_order(early);
            if (!b->mail.issued)
                dispatch_order(slow);
            spin(1);
        }
        a->state.selection = 2020;
        spin(1);
        assert(a->out.hall.source == HALL_LAUNCH && b->out.hall.source == HALL_LAUNCH);
        for (unsigned k = 0; k < 31; k++) {
            assert(preplay(early, 100000));
            spin(1);
        }
        for (unsigned k = 0; k < 8; k++) {
            preplay(early, 100000);
            preplay(slow, 100000);
            spin(1);
        }
        assert(a->controls.cue_passed && b->controls.cue_passed);
        assert(a->out.cue.phase == CINE_PLAY && b->out.cue.phase == CINE_PLAY);
        StoryFrame f = a->out;
        f.hall.ticket = 0;
        assert(!frame_valid(&f));
        f = a->out;
        f.hall.host = 75;
        assert(!frame_valid(&f));
        f = a->out;
        f.order.stage = 0;
        assert(!frame_valid(&f));
    }
    puts("presentation: joint results to garage, different attempts veto, personal replay free, "
         "matched takeoff via native queue");
}
