/* Real input can precede the first list update; observers run between
   menu ticks. These use the named-campaign gates and actual dispatch
   callbacks with an independent in-memory garage on each machine. */
static StoryDecision current_choice(unsigned);
static void vote_as_seen(unsigned, StoryDecision, unsigned);

static void fresh_context(Fixture *f) {
    memcpy(f->wave_event, f->ctx, sizeof f->ctx);
    ptr(f->view, 0x1da0, f->wave_event);
    for (unsigned j = 0; j < 5; j++)
        ptr(f->lambda[j], 16, f->wave_event);
}

static void test_choosing_before_partner_opens_list(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned mode = 0; mode < 2; mode++)
        for (unsigned first_pilot = 0; first_pilot < 2; first_pilot++)
            for (unsigned use_mouse = 0; use_mouse < 2; use_mouse++) {
                pair_lists(2, 2, mode);
                Fixture *later = rigs + !first_pilot;
                uint8_t saved[sizeof later->view];
                memcpy(saved, later->view, sizeof saved);
                hangar_fixture(later, use_mouse);
                for (unsigned k = 0; k < 14; k++) {
                    surface_frame(!first_pilot);
                    cycle(0, 0);
                }
                list_confirm(first_pilot, 0);
                for (unsigned k = 0; k < 12; k++) {
                    surface_frame(!first_pilot);
                    cycle(0, 0);
                }
                assert(!host->launches && !guest->launches && !later->cache.menu_arm);
                if (first_pilot) {
                    select_rig(0);
                    StoryOffer o;
                    assert(story_can_recap(&active->c) && story_offer(&o) && !o.stage
                           && strstr(o.suggestion, mode ? "Replay Mission" : "Missions"));
                }
                memcpy(later->view, saved, sizeof saved);
                later->c.mission_view = (uintptr_t)later->view;
                select_rig(!first_pilot);
                assert(!crew_required());
                if (use_mouse)
                    assert(native_row_action((uintptr_t)later->lambda[2], 17, later->c.mission_view)
                           == 17);
                else
                    story_menu_press(later->c.mission_view);
                assert(atomic_load(&bridge.opening) && !later->launches);
                save_rig();
                spin(11);
                expect_launch(2080);
            }
}

static void test_replaced_or_expired_view_cannot_inherit_consent(void) {
    Fixture *guest = &rigs[1];
    /* The same screen with a replaced list, book, map or expired
       first-frame contact cannot inherit consent. */
    for (unsigned fault = 0; fault < 6; fault++) {
        pair_lists(2, 2, 0);
        guest->c.mission_view = 0;
        spin(12);
        guest->c.mission_view = (uintptr_t)guest->view;
        list_confirm(1, 0);
        assert(atomic_load(&guest->mail.opening));
        if (fault == 0)
            fresh_context(guest);
        if (fault == 1)
            put32(guest->entries[4], 0, 3);
        if (fault == 2)
            guest->c.epoch++;
        if (fault == 3)
            clock_ms += 360;
        if (fault == 4)
            put8(guest->ctx, 0x48, 1);
        if (fault == 5)
            guest->c.crew_present = false;
        spin(3);
        assert(!guest->cache.choice.id && !guest->launches && !atomic_load(&guest->mail.opening));
    }
}

static void test_choice_cannot_cross_into_a_new_list_instance(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned side = 0; side < 2; side++)
        for (unsigned after = 0; after < 2; after++) {
            pair_lists(2, 2, 0);
            list_confirm(side, 0);
            if (after)
                spin(4);
            fresh_context(rigs + side);
            spin(4);
            list_confirm(!side, 0);
            spin(8);
            assert(!rigs[side].cache.choice.id && !guest->launches && !host->launches);
        }
}

static void test_decline_only_answers_the_question_that_was_shown(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    pair_lists(0, 0, 0);
    list_confirm(1, 0);
    spin(4);
    StoryDecision original = current_choice(1);
    assert(original.kind == ASK_LIST && original.actions == (ASK_SELECTED | ASK_NO));
    click_row(1, 1);
    spin(6);
    vote_as_seen(1, original, CAMPAIGN_DECLINE);
    assert(guest->cache.choice.id == 2020 && host->cache.suggestion.message.id == 2020);
    vote_as_seen(1, current_choice(1), CAMPAIGN_DECLINE);
    spin(8);
    assert(!guest->cache.choice.id && !host->cache.suggestion.message.id);
    click_row(0, 1);
    spin(6);
    assert(!host->launches && !guest->launches);
}

static void test_lost_or_duplicated_suggestions_cannot_vote(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    /* An advisory is not consent. Loss and duplicate delivery cannot
       force a second click or substitute for the host's activation. */
    pair_lists(2, 2, 0);
    list_confirm(1, 0);
    spin(1);
    NominationWire first = guest->advice;
    assert(guest->advice_pending);
    guest->advice_pending = false;
    spin(10);
    assert(guest->cache.suggestion.ack && host->cache.offer.suggestion[0]);
    click_row(1, 1);
    spin(6);
    guest->advice = first;
    guest->advice_pending = true;
    spin(3);
    assert(host->cache.suggestion.message.id == 2020 && !host->cache.me.plan.kind);
    click_row(0, 1);
    spin(10);
    expect_launch(2020);
    pair_lists(2, 2, 0);
    click_row(1, 2);
    spin(1);
    guest->advice_pending = false;
    click_row(0, 2);
    spin(10);
    expect_launch(2080);
}

static void test_choice_waits_for_the_other_journal(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    /* A local activation may precede the other journal's settlement.
       It is not authority to advance while records still differ. */
    pair_lists(2, 2, 0);
    put32(guest->entries[0], 0, 3);
    guest->cache.book_at = 0;
    spin(4);
    guest->cache.me.credit = 2010;
    select_rig(1);
    assert(waiting_result());
    list_confirm(1, 0);
    spin(4);
    assert(guest->cache.choice.id == 2080 && !host->cache.offer.suggestion[0]);
    put32(host->entries[0], 0, 3);
    host->cache.book_at = 0;
    spin(7);
    assert(host->cache.offer.suggestion[0] && !host->launches && !guest->launches);
    list_confirm(0, 0);
    spin(10);
    expect_launch(2080);
}

static void test_missing_campaign_member_invalidates_consent(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned side = 0; side < 2; side++) {
        pair_lists(2, 2, 0);
        click_row(side, 2);
        spin(3);
        rigs[side].c.crew_present = false;
        spin(5);
        assert(!rigs[side].cache.choice.id);
        rigs[side].c.crew_present = true;
        spin(6);
        click_row(!side, 2);
        spin(8);
        assert(!host->launches && !guest->launches);
    }
}

static void test_choice_lifetime(void) {
    test_choosing_before_partner_opens_list();
    test_replaced_or_expired_view_cannot_inherit_consent();
    test_choice_cannot_cross_into_a_new_list_instance();
    test_decline_only_answers_the_question_that_was_shown();
    test_lost_or_duplicated_suggestions_cannot_vote();
    test_choice_waits_for_the_other_journal();
    test_missing_campaign_member_invalidates_consent();
    puts("List visits: both lead orders from the garage, story + replay, early activations, stale "
         "owner, changed books, withdrawal and lost advice.");
}
