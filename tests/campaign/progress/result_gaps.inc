/* Paired production coordinators; the only "journal" is Fixture.entries.
   Positive and negative cases cover either pilot being faster. */
static bool protectable(unsigned side) {
    PointBook book;
    select_rig(side);
    return !!(story_point_facts(&active->c, &book) & PR_BOOKS);
}

static void result_clear(unsigned side) {
    result_command(side, (StoryTalkCall){.code = 221, .argc = 3, .known = 7, .arg = {-1, 1, 1}},
                   ESD_CLEAR);
}

static void result_cycle(unsigned side) {
    result_command(side, (StoryTalkCall){.code = 254}, ESD_CYCLE);
}

static void result_follow(unsigned side) {
    result_command(side, (StoryTalkCall){.code = 253, .argc = 1, .known = 1, .arg = {4200}},
                   ESD_FOLLOW);
}

static void unmap_sortie(Fixture *f) {
    f->c.world = false;
    f->c.mission = f->state.mission = UNKNOWN;
    f->state.replay = UNKNOWN;
}

static void result_chain_test(void) {
    unsigned pairs = 0;
    for (unsigned lead = 0; lead < 2; lead++)
        for (unsigned gap = 0; gap < 6; gap++) {
            flight(4030);
            Fixture *a = &rigs[lead], *b = &rigs[!lead];
            for (unsigned side = 0; side < 2; side++) {
                put32(rigs[side].entries[0], 4, 4030);
                result_clear(side);
                if (gap != 5 || side == lead)
                    result_follow(side);
            }
            spin(2);
            if (gap == 0)
                unmap_sortie(b);
            if (gap == 1)
                a->drops = 3; /* transport generation arrives before story */
            if (gap == 2) {
                unmap_sortie(a);
                a->c.epoch += 100;
                spin(5);
            }
            if (gap == 3) {
                enter(a, 4200, 9);
                a->state.replay = UNKNOWN;
                spin(4);
            }
            if (gap == 4) {
                enter(a, 4200, lead);
                spin(6);
            } /* same generation not accepted */
            if (gap == 5) {
                b->state.selection = 4200;
                b->c.world = false;
                spin(5);
            }
            assert(!a->launches && !b->launches);
            enter(a, 4200, 9);
            spin(gap == 1 ? 260 : 8);
            assert(!admitted(0) && !admitted(1) && a->cache.me.duo.state == DUO_LOADING);
            if (gap == 1)
                assert(a->cache.outcome.chain_warned && b->cache.outcome.chain_warned);
            b->state.selection = UNKNOWN;
            enter(b, 4200, 18);
            spin(11);
            for (unsigned side = 0; side < 2; side++) {
                assert(admitted(side) && (story.me.duo.ticket & 255) == DUO_CHAIN);
                assert(!story.me.handoff && story.me.due == 4030 && !active->launches);
                put32(active->entries[0], 0, 3);
            }
            spin(7);
            assert(!a->out.due && !b->out.due);
            result_garage();
            assert(protectable(0) && protectable(1));
            pairs++;
        }
    for (unsigned wrong = 0; wrong < 6; wrong++) {
        reset();
        spin(6);
        for (unsigned i = 0; i < 2; i++) {
            enter(&rigs[i], wrong == 0 ? 4035 : 4030, i);
            if (wrong == 1)
                rigs[i].state.replay = 1;
        }
        spin(7);
        if (wrong == 2)
            result_garage();
        if (wrong == 3) {
            clock_ms += DUO_GRACE + 1;
            spin(5);
        }
        for (unsigned i = 0; i < 2; i++) {
            enter(&rigs[i], wrong == 4 ? 4100 : 4200, 8 + i);
            if (wrong == 5)
                rigs[i].state.replay = 1;
        }
        spin(11);
        assert(!admitted(0) && !admitted(1));
        assert(!rigs[0].launches && !rigs[1].launches);
    }
    for (unsigned lead = 0; lead < 2; lead++) {
        flight(4030);
        result_follow(0);
        result_follow(1);
        spin(4);
        Fixture *late = &rigs[!lead];
        enter(&rigs[lead], 4200, 8);
        late->c.mission_view = (uintptr_t)late->view;
        late->c.world = false;
        late->c.mission = late->state.mission = 9001;
        spin(263);
        assert(!admitted(0) && !admitted(1));
        assert(rigs[0].cache.outcome.chain_warned && rigs[1].cache.outcome.chain_warned);
        assert(late->cache.issue == ISSUE_CHAIN_GAP && rigs[lead].cache.issue == ISSUE_CHAIN_GAP);
        assert(strstr(late->cache.status, "title") && strstr(rigs[lead].cache.status, "title"));
    }
    printf("Direct continuation: %u skewed handoffs, delayed credit and 6 wrong-source/target "
           "controls\n",
           pairs);
}

static void cycle_gap_test(void) {
    for (unsigned lead = 0; lead < 2; lead++) {
        /* Receipt and old book agree. The callback on just one side
           cannot stand in for either of the two real local counters. */
        flight(6010);
        cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
        spin(5);
        result_clear(0);
        result_clear(1);
        result_cycle(lead);
        spin(3);
        result_garage();
        spin(55);
        assert(!protectable(0) && !protectable(1));
        assert(rigs[lead].cache.outcome.last == BOOK_CYCLE
               && rigs[!lead].cache.outcome.last == BOOK_CYCLE);
        assert(rigs[lead].cache.issue == ISSUE_CYCLE && rigs[!lead].cache.issue == ISSUE_CYCLE);
        put32(rigs[lead].profiles, 0x170, 2);
        put32(rigs[!lead].profiles, 0x170, 2);
        spin(7);
        assert(!protectable(0) && !protectable(1)); /* +2 is not a new game */
        put32(rigs[lead].profiles, 0x170, 1);
        spin(7);
        assert(!protectable(0) && !protectable(1));
        put32(rigs[!lead].profiles, 0x170, 1);
        spin(7);
        assert(protectable(0) && protectable(1));
        for (unsigned i = 0; i < 2; i++)
            put32(rigs[i].profiles, 0x170, 0);
        spin(7);
        assert(!protectable(0) && !protectable(1)); /* stale readback */
    }
    reset();
    for (unsigned i = 0; i < 2; i++) {
        put32(rigs[i].profiles, 0x170, 9999);
        put32(rigs[i].journal, 12, 5);
    }
    spin(6);
    for (unsigned i = 0; i < 2; i++)
        enter(&rigs[i], 6020, i);
    spin(7);
    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
    spin(5);
    for (unsigned i = 0; i < 2; i++) {
        result_clear(i);
        result_cycle(i);
    }
    spin(4);
    result_garage();
    spin(63);
    assert(!protectable(0) && !protectable(1));
    for (unsigned i = 0; i < 2; i++)
        put32(rigs[i].journal, 12, 1);
    spin(8);
    assert(protectable(0) && protectable(1));
    for (unsigned i = 0; i < 2; i++)
        put32(rigs[i].journal, 12, 5);
    spin(8);
    assert(!protectable(0) && !protectable(1));
    /* The local, independently advanced counters remain real evidence
       if neither endpoint saw 254 and the new book omits this ending. */
    flight(6000);
    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
    spin(5);
    for (unsigned i = 0; i < 2; i++) {
        result_command(i, (StoryTalkCall){.code = 225, .argc = 3, .known = 7, .arg = {0, 1, 1}},
                       ESD_RESULTS);
        put32(rigs[i].profiles, 0x170, 1);
    }
    spin(5);
    result_garage();
    assert(protectable(0) && protectable(1));
    puts("Endings: one-sided requests, skipped and reverted counters, capped cycle requires local "
         "rollover");
}

static void ledger_gap_test(void) {
    flight(2010);
    result_clear(0);
    spin(3);
    for (unsigned i = 0; i < 2; i++)
        unmap_sortie(&rigs[i]);
    rigs[0].c.mission_view = (uintptr_t)rigs[0].view;
    spin(120); /* uneventful loading on the other machine is NOT a failure */
    assert(!rigs[0].cache.outcome.warned && !rigs[1].cache.outcome.warned);
    assert(!protectable(0));
    rigs[1].c.mission_view = (uintptr_t)rigs[1].view;
    spin(32);
    assert(!rigs[0].cache.outcome.warned && !rigs[1].cache.outcome.warned);
    spin(29);
    assert(rigs[0].cache.outcome.warned && rigs[1].cache.outcome.warned);
    for (unsigned lead = 0; lead < 2; lead++) {
        Fixture *a = &rigs[lead], *b = &rigs[!lead];
        flight(2010);
        result_clear(lead);
        spin(2);
        result_garage();
        spin(22);
        assert(!protectable(0) && !protectable(1));
        assert(!a->cache.outcome.warned && !b->cache.outcome.warned);
        spin(38);
        assert(a->cache.outcome.warned && b->cache.outcome.warned);
        assert(a->out.due == 2010 && !b->out.due);
        for (unsigned side = 0; side < 2; side++) {
            select_rig(side);
            assert(pending_other(&(Ballot){.id = 2020, .mode = MODE_STORY}));
            assert(!pending_other(&(Ballot){.id = 2010, .mode = MODE_STORY}));
        }
        put32(a->entries[0], 0, 3);
        put32(b->entries[0], 0, 3);
        spin(8);
        assert(protectable(0) && protectable(1));
        select_rig(lead);
        assert(story_point_awards() == bit_for(2010));
        select_rig(!lead);
        assert(!story_point_awards()); /* peer clear isn't a local claim */
        put32(a->entries[0], 0, 1);
        put32(b->entries[0], 0, 1);
        spin(8);
        assert(!protectable(0) && !protectable(1));
        select_rig(lead);
        assert(!story_point_awards()); /* journal retracted */
        flight(2010);
        result_command(lead, (StoryTalkCall){.code = 225, .argc = 3, .known = 7, .arg = {0, 1, 1}},
                       ESD_RESULTS);
        spin(2);
        result_garage();
        spin(55);
        assert(a->cache.outcome.last == BOOK_UNPROVEN && b->cache.outcome.last == BOOK_UNPROVEN);
        assert(!protectable(0) && !protectable(1));
        put32(a->entries[0], 0, 3);
        put32(b->entries[0], 0, 3);
        spin(8);
        assert(protectable(0) && protectable(1));
        /* Both can see the requested row, but another unlock differs. */
        menus(1, 1);
        put32(a->entries[0], 0, 0);
        spin(62);
        assert(a->cache.outcome.last == BOOK_AVAILABLE && b->cache.outcome.last == BOOK_AVAILABLE);
        assert(!protectable(0) && !protectable(1));
        cycle(CAMPAIGN_CONFIRM, 0);
        spin(6);
        cycle(0, CAMPAIGN_CONFIRM);
        spin(8);
        assert(!a->launches && !b->launches);
        /* A natural row click cannot bypass the same check. */
        menus(1, 1);
        put32(a->entries[0], 0, 0);
        spin(6);
        select_rig(0);
        observe_row_action((uintptr_t)active->lambda[1], (uintptr_t)active->view);
        save_rig();
        rigs[0].c.mission_view = 0;
        spin(6);
        cycle(0, CAMPAIGN_CONFIRM);
        spin(8);
        assert(!a->launches && !b->launches && !a->cache.post && !b->cache.post);
    }
    reset();
    for (unsigned i = 0; i < 2; i++)
        put32(rigs[i].journal, 8, 0);
    spin(5);
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    spin(6);
    result_clear(0);
    result_clear(1);
    spin(3);
    result_garage();
    assert(!protectable(0) && !protectable(1));
    for (unsigned i = 0; i < 2; i++) {
        put32(rigs[i].journal, 8, 5);
        put32(rigs[i].entries[0], 0, 3);
    }
    spin(6);
    assert(protectable(0) && protectable(1));
    puts("Ledger: one-sided events, delayed/lost awards, different unlocks, normal and direct row, "
         "first book");
}

static void sortie_gap_test(void) {
    for (unsigned voted = 0; voted < 2; voted++) {
        menus(2, 2);
        select_rig(0);
        story_menu_press(active->c.mission_view);
        save_rig();
        spin(5);
        cycle(voted ? 0 : CAMPAIGN_CONFIRM, voted ? CAMPAIGN_CONFIRM : 0);
        spin(4);
        assert(rigs[voted].cache.me.plan.stage == PLAN_READY);
        for (unsigned i = 0; i < 2; i++)
            put32(rigs[i].entries[0], 0, 3);
        spin(8);
        cycle(voted ? CAMPAIGN_CONFIRM : 0, voted ? 0 : CAMPAIGN_CONFIRM);
        spin(10);
        assert(!rigs[0].launches && !rigs[1].launches);
        spin(33);
        cycle(CAMPAIGN_CONFIRM, 0);
        spin(5);
        cycle(0, CAMPAIGN_CONFIRM);
        spin(7);
        assert(rigs[0].launches == 1
               && rigs[1].launches == 1); /* fresh ballot on changed records */
    }
    menus(2, 2);
    for (unsigned i = 0; i < 2; i++)
        put64(rigs[i].lambda[3], 0, 0); /* second route still unlocked */
    spin(6);
    select_rig(0);
    story_menu_press(active->c.mission_view);
    save_rig();
    spin(6);
    assert(rigs[0].cache.me.plan.vote != VOTE_YES);
    for (unsigned i = 0; i < 2; i++)
        put64(rigs[i].lambda[3], 0, IMAGE + STORY_ROW_CLICK);
    spin(5);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(7);
    assert(!rigs[0].launches && !rigs[1].launches);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(8);
    assert(rigs[0].launches == 1 && rigs[1].launches == 1);
    menus(1, 1);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(4);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(1);
    /* The wing can have accepted its local briefing while the host is
       waiting for that receipt. The row alone is not a launch permit. */
    assert(rigs[0].cache.me.plan.stage == PLAN_RELEASED
           && rigs[1].cache.me.plan.stage == PLAN_APPLIED);
    put32(rigs[0].entries[0], 0, 3);
    rigs[0].cache.book_at = clock_ms;
    spin(9);
    assert(!rigs[0].launches && rigs[1].launches == 1);
    assert(!rigs[0].cache.post && !rigs[1].cache.post);
    for (unsigned side = 0; side < 2; side++) {
        for (unsigned issue = 0; issue < 4; issue++) {
            order_setup();
            Fixture *a = &rigs[side], *b = &rigs[!side];
            if (issue < 2)
                put32(a->entries[0], 0, 0);
            if (issue == 1)
                put32(b->entries[0], 0, 0); /* both changed out from under a vote */
            if (issue >= 2)
                put32(a->journal, 8, 0);
            for (unsigned j = 0; j < 45; j++) {
                if (issue == 3 && j == 7)
                    put32(a->journal, 8, 5);
                for (unsigned i = 0; i < 2; i++)
                    if (rigs[i].cache.post && !rigs[i].mail.issued)
                        dispatch_order(i);
                spin(1);
            }
            if (issue == 3) {
                assert(a->mail.issued && b->mail.issued);
            } else {
                assert(!a->mail.issued && !b->mail.issued);
                assert(!a->cache.post && !b->cache.post);
                assert(!a->mail.permit_order && !b->mail.permit_order);
            }
        }
    }
    puts("Sortie: one or both books change during briefing; transient unreadable data resumes, "
         "sustained withdrawal");
}

#include "tests/campaign/presentation/dialogue_gaps.inc"

static void result_reel_test(void) {
    menus(1, 1);
    for (unsigned side = 0; side < 2; side++)
        for (unsigned remote = 0; remote < 2; remote++) {
            for (unsigned phase = REEL_READY; phase <= REEL_PASS; phase++) {
                select_rig(side);
                StoryFrame *f = remote ? &story.peer : &story.me;
                f->reel = (ReelWire){.stamp = 12,
                                     .code = reel_number(2010, true),
                                     .seq = 5,
                                     .echo = 6,
                                     .phase = phase};
                assert(frame_valid(f));
                bool blocked = phase <= REEL_OUT;
                PointBook book;
                unsigned facts = story_point_facts(&active->c, &book);
                assert(blocked ? facts == 0 : !!(facts & PR_LIST));
                /* The lobby and both rows can already be visible to the
                   reader underneath a results movie. Reset the warm-up. */
                story.peer.chapter++;
                story.outcome.when = active->c.now - 9000;
                story.outcome.last = BOOK_SPLIT;
                outcome_tick(&active->c, true);
                assert(story.outcome.warned == !blocked);
                if (blocked)
                    assert(!story.outcome.when);
            }
        }
    puts("Results movies: either role, both local/peer guards, four active phases, completion and "
         "opt-out");
}

static void unbroken_claims_test(void) {
    for (unsigned lead = 0; lead < 2; lead++) {
        flight(4030);
        rigs[lead].c.down = true;
        spin(4);
        for (unsigned i = 0; i < 2; i++) {
            put32(rigs[i].entries[0], 4, 4030);
            put32(rigs[i].entries[1], 4, 4200);
            result_clear(i);
            result_follow(i);
            put32(rigs[i].entries[0], 0, 3);
        }
        spin(7);
        rigs[lead].c.down = false;
        enter(&rigs[lead], 4200, 19);
        spin(5);
        enter(&rigs[!lead], 4200, 20);
        spin(10);
        for (unsigned i = 0; i < 2; i++) {
            assert(admitted(i) && !story.me.due);
            result_clear(i);
            put32(rigs[i].entries[1], 0, 3);
            put32(rigs[i].entries[0], 0, 1);
        }
        spin(6);
        result_garage();
        for (unsigned i = 0; i < 2; i++) {
            assert(!protectable(i) && story.me.due == 4030);
            assert(story_point_awards() == bit_for(4200));
            put32(rigs[i].entries[0], 0, 3);
        }
        spin(7);
        assert(protectable(0) && protectable(1));
        for (unsigned i = 0; i < 2; i++)
            put32(rigs[i].profiles, 0x170, 2);
        spin(7);
        assert(!protectable(0) && !protectable(1)); /* wrong cycle, same masks */
        for (unsigned i = 0; i < 2; i++)
            put32(rigs[i].profiles, 0x170, 0);
        spin(7);
        assert(protectable(0) && protectable(1));
    }
}

static void result_gap_test(void) {
    unbroken_claims_test();
    result_chain_test();
    cycle_gap_test();
    ledger_gap_test();
    sortie_gap_test();
    result_reel_test();
    choice_gap_test();
    result_radio_test(24);
}
