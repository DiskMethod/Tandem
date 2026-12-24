/* Model independent menu, campaign and storage clocks. Each simulated
   pilot has its own list, worker state and receipt of the partner's choice.
   In this fixture, AC6 stores 0 for Missions and 1 for Replay Mission. */
static void surface_frame(unsigned k) {
    select_rig(k);
    hangar_render(active);
    hangar_sample(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root, clock_ms);
    save_rig();
}

static void garage_choice(unsigned mode, unsigned row) {
    menus(row, row);
    for (unsigned k = 0; k < 2; k++) {
        rigs[k].c.mission = rigs[k].state.mission = AC6_GARAGE_MISSION;
        put8(rigs[k].ctx, 0x48, mode);
    }
    spin(6);
    select_rig(0);
    story_menu_press((uintptr_t)active->view);
    save_rig();
    spin(5);
    assert(!rigs[0].launches && !rigs[1].launches);
}

static void list_confirm(unsigned pilot, uint64_t seen) {
    select_rig(pilot);
    atomic_store(&bridge.review_screen, seen);
    story_menu_press(active->c.mission_view);
    save_rig();
}

static void pair_lists(unsigned host_row, unsigned guest_row, unsigned mode) {
    menus(host_row, guest_row);
    for (unsigned k = 0; k < 2; k++) {
        Fixture *f = &rigs[k];
        f->c.mission = f->state.mission = f->pilot.mission = AC6_GARAGE_MISSION;
        f->c.epoch = k + 10;
        f->c.library = f->c.crew_present = f->c.world = true;
        f->c.campaign_id = (PointID){{1, 2, 3, 4}};
        put8(f->ctx, 0x48, mode);
        if (mode)
            for (unsigned j = 0; j < 5; j++)
                put32(f->entries[j], 0, 3);
        f->cache.book_at = 0;
    }
    spin(6);
}

static void click_row(unsigned side, unsigned row) {
    select_rig(side);
    uintptr_t action = (uintptr_t)active->lambda[row], view = (uintptr_t)active->view;
    assert(!capture_list_action((uintptr_t)rigs[!side].lambda[row], view));
    atomic_store(&bridge.prepared, 1);
    assert(!capture_list_action(action, view));
    atomic_store(&bridge.prepared, 0);
    assert(!crew_required() && !unsupported_sortie(memory, IMAGE, view, action));
    assert(native_row_action(action, 17, view) == 17);
    assert((uint16_t)atomic_load(&bridge.pressed) == active->ids[row]);
    save_rig();
}

static void expect_launch(unsigned id) {
    for (unsigned i = 0; i < 2; i++) {
        assert(rigs[i].launches == 1 && rigs[i].cache.post && (uint16_t)rigs[i].cache.post == id);
    }
}

static void test_browsing_does_not_change_either_pilots_choice(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned first_pilot = 0; first_pilot < 2; first_pilot++)
        for (unsigned row = 0; row < 4; row++)
            for (unsigned use_mouse = 0; use_mouse < 2; use_mouse++) {
                pair_lists(row, row, 0);
                if (use_mouse)
                    click_row(first_pilot, row);
                else
                    list_confirm(first_pilot, 0);
                /* A new highlight before the next poll must not change the
                   chosen contract. Keep browsing for longer than the old toast. */
                put32(rigs[first_pilot].view, 0x5c4, (row + 1) % 4);
                spin(7);
                assert(rigs[first_pilot].cache.choice.id == host->ids[row]);
                assert(!host->launches && !guest->launches && !host->cache.offer.prompt
                       && !guest->cache.offer.prompt);
                if (first_pilot) {
                    assert(guest->cache.suggestion.ack && host->cache.offer.suggestion[0]);
                    assert(!host->cache.me.plan.kind && !guest->cache.me.plan.kind);
                } else
                    assert(host->cache.me.plan.vote == VOTE_YES
                           && guest->cache.me.plan.vote != VOTE_YES);
                if (row == 2 && use_mouse)
                    spin(268);
                if (use_mouse)
                    click_row(!first_pilot, row);
                else
                    list_confirm(!first_pilot, 0);
                put32(rigs[!first_pilot].view, 0x5c4, (row + 2) % 4);
                spin(11);
                expect_launch(host->ids[row]);
                if (row == 2) {
                    assert(host->cache.me.consent == 2080 && guest->cache.me.consent == 2080);
                    for (unsigned i = 0; i < 2; i++)
                        enter(&rigs[i], 2080, i);
                    spin(6);
                    assert(admitted(0) && admitted(1));
                }
            }
    pair_lists(2, 2, 0);
    list_confirm(1, 0);
    list_confirm(0, 0);
    spin(10);
    expect_launch(2080);
}

static void test_branch_counterproposal_requires_a_new_click(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    /* The host may accept a counterproposal, or the guest can accept
       the original. Merely pointing back to it is never consent. */
    for (unsigned accepting_pilot = 0; accepting_pilot < 2; accepting_pilot++)
        for (unsigned first_pilot = 0; first_pilot < 2; first_pilot++) {
            pair_lists(2, 3, 0);
            click_row(first_pilot, first_pilot ? 3 : 2);
            spin(5);
            click_row(!first_pilot, first_pilot ? 2 : 3);
            spin(7);
            assert(!host->launches && !guest->launches && guest->cache.me.plan.vote != VOTE_YES);
            assert(host->cache.suggestion.message.id == 2250 && host->cache.offer.suggestion[0]);
            put32(guest->view, 0x5c4, 2);
            put32(host->view, 0x5c4, 3);
            spin(6);
            assert(!host->launches && !guest->launches && guest->cache.me.plan.vote != VOTE_YES);
            list_confirm(accepting_pilot, 0);
            spin(11);
            expect_launch(accepting_pilot ? 2080 : 2250);
        }
}

static void test_changed_list_or_attempt_withdraws_a_vote(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned denied = 0; denied < 7; denied++) {
        pair_lists(2, 2, 0);
        list_confirm(1, 0);
        spin(5);
        if (denied == 0)
            guest->c.mission_view = 0;
        if (denied == 1)
            put8(guest->ctx, 0x48, 1);
        if (denied == 2)
            guest->c.epoch++;
        if (denied == 3)
            put64(guest->lambda[3], 0, 0);
        if (denied == 4) {
            put32(guest->entries[0], 0, 3);
            guest->cache.book_at = 0;
        }
        if (denied == 5)
            guest->c.linked = false;
        if (denied == 6)
            host->c.epoch++;
        spin(12);
        guest->c.mission_view = (uintptr_t)guest->view;
        guest->c.linked = true;
        put8(guest->ctx, 0x48, 0);
        put64(guest->lambda[3], 0, IMAGE + STORY_ROW_CLICK);
        put32(guest->entries[0], 0, 1);
        guest->cache.book_at = 0;
        spin(6);
        list_confirm(0, 0);
        spin(9);
        assert(!host->launches && !guest->launches && guest->cache.me.plan.vote != VOTE_YES);
    }
}

static void test_back_withdraws_the_pending_choice(void) {
    Fixture *host = &rigs[0];
    Fixture *guest = &rigs[1];
    for (unsigned side = 0; side < 2; side++) {
        pair_lists(2, 2, 0);
        list_confirm(side, 0);
        spin(6);
        hangar_fixture(rigs + side, 1);
        for (unsigned i = 0; i < 15; i++) {
            surface_frame(side);
            cycle(0, 0);
        }
        assert(!rigs[side].cache.choice.id && !host->launches && !guest->launches);
        assert(!guest->cache.me.plan.kind || guest->cache.me.plan.stage == PLAN_CANCELED);
        assert(!host->cache.suggestion.message.id);
    }
}

static void test_one_selection_per_pilot(void) {
    test_browsing_does_not_change_either_pilots_choice();
    test_branch_counterproposal_requires_a_new_click();
    test_changed_list_or_attempt_withdraws_a_vote();
    test_back_withdraws_the_pending_choice();
    puts("Missions: one real click each, either order, branches, browsing, mouse, counteroffers "
         "and Back.");
}

#include "tests/campaign/selection/selection_lifetime.inc"

static void test_garage_selection_input(void) {
    test_one_selection_per_pilot();
    test_choice_lifetime();
    Fixture *host = rigs, *guest = rigs + 1;
    /* The wing can receive an actual key or AC6's already-executing
       action after a stalled render. Neither path gets to consume a
       cursor change. Direct action => zero additional local launches. */
    for (unsigned mode = 0; mode < 2; mode++)
        for (unsigned lag = 0; lag < 3; lag++)
            for (unsigned direct = 0; direct < 2; direct++) {
                garage_choice(mode, 1);
                guest->c.mission_view = 0;
                spin(lag == 0 ? 1 : lag == 1 ? 5 : 7);
                assert(guest->cache.offer.in_list && !guest->cache.offer.ready
                       && !guest->cache.post);
                if (lag)
                    assert(!guest->cache.me.menu_mode && !guest->cache.me.menu_mask);
                select_rig(1);
                uint64_t key = atomic_load(&bridge.invitation);
                assert(key && key >> 24 == host->cache.me.plan.ticket);
                if (direct) {
                    observe_row_action((uintptr_t)guest->lambda[1], (uintptr_t)guest->view);
                    assert(atomic_load(&bridge.natural) == key);
                } else {
                    guest->c.mission_view = (uintptr_t)guest->view;
                    story_menu_press(guest->c.mission_view);
                }
                save_rig();
                spin(10);
                assert(host->cache.post == key && guest->cache.post == key);
                assert(!atomic_load(&guest->mail.invitation) && !atomic_load(&guest->mail.natural));
                assert(host->launches == 1 && guest->launches == !direct);
            }
    for (unsigned fail = 0; fail < 10; fail++) {
        garage_choice(0, 1);
        guest->c.mission_view = 0;
        if (fail == 1)
            atomic_fetch_add(&guest->controls.menu_turn, 2);
        if (fail == 2)
            guest->c.epoch++;
        spin(fail == 0 ? 11 : 5);
        select_rig(1);
        if (fail < 3)
            assert(!atomic_load(&bridge.invitation) && !atomic_load(&bridge.armed));
        if (fail == 3)
            atomic_fetch_add(&bridge.invitation, UINT64_C(1) << 24);
        if (fail == 4)
            put32(guest->entries[0], 0, 3);
        if (fail == 5)
            ptr(guest->rows[1], 0x130, guest->lambda[0]);
        if (fail == 6)
            put8(guest->ctx, 0x48, 1);
        if (fail < 7)
            observe_row_action((uintptr_t)guest->lambda[1], (uintptr_t)guest->view);
        else {
            guest->c.mission_view = (uintptr_t)guest->view;
            story_menu_press(guest->c.mission_view);
            assert(atomic_load(&bridge.pressed));
            if (fail == 7)
                atomic_fetch_add(&bridge.pressed, UINT64_C(1) << 24);
            if (fail == 8)
                put8(guest->ctx, 0x48, 1);
            if (fail == 9)
                put64(guest->view, 0, 0);
        }
        save_rig();
        spin(16);
        assert(!guest->cache.post && !host->cache.post && !host->launches && !guest->launches);
        assert(guest->cache.me.plan.vote != VOTE_YES);
    }
    garage_choice(0, 2);
    select_rig(1);
    assert(!atomic_load(&bridge.invitation));
    observe_row_action((uintptr_t)guest->lambda[2], (uintptr_t)guest->view);
    save_rig();
    spin(16);
    assert(!host->cache.post && !guest->cache.post && !guest->launches && !host->launches);
    /* A wing in the parent has not canceled a host proposal. A real
       return by the pilot who voted is different. */
    garage_choice(1, 1);
    hangar_fixture(guest, 0);
    for (unsigned frame = 0; frame < 20; frame++) {
        surface_frame(1);
        cycle(0, 0);
    }
    assert(host->cache.me.plan.vote == VOTE_YES && host->cache.me.plan.stage != PLAN_CANCELED);
    hangar_fixture(host, 1);
    for (unsigned frame = 0; frame < 20; frame++) {
        surface_frame(0);
        surface_frame(1);
        cycle(0, 0);
    }
    assert(!host->launches && !guest->launches && !host->cache.post && !guest->cache.post);
    assert(!host->cache.me.plan.kind || host->cache.me.plan.stage == PLAN_CANCELED);
    assert(!guest->cache.me.plan.kind || guest->cache.me.plan.stage == PLAN_CANCELED);
    puts("Garage press: 12 native votes across 120/600/840 ms; 10 invalid receipts, branch and "
         "Back controls.");
}

static void test_garage_outcomes(void) {
    test_garage_selection_input();
    for (unsigned lag = 0; lag < 3; lag++)
        for (unsigned first_pilot = 0; first_pilot < 2; first_pilot++) {
            flight(2010);
            result_clear(0);
            result_clear(1);
            put32(rigs[first_pilot].entries[0], 0, 3);
            for (unsigned k = 0; k < 2; k++) {
                Fixture *f = rigs + k;
                hangar_fixture(f, k);
                f->c.world = true;
                f->c.epoch++;
            }
            unsigned both = 0;
            for (unsigned frame = 0; frame < 120; frame++) {
                for (unsigned k = 0; k < 2; k++)
                    if (k >= lag || frame % 6 == k * 3)
                        surface_frame(k);
                cycle(0, 0);
                unsigned warnings = 0;
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    assert(!story.me.menu_mode && !story.outcome.settled && !story.me.focus);
                    assert(!protectable(k) && !active->launches && !active->moves);
                    warnings += story_issue() == ISSUE_RECORDS;
                    if (story.me.duo.activity == DUO_GARAGE_GAP) {
                        assert(!interactive_garage(&story.me) && diagnostic_garage(&story.me));
                        StoryFrame f = story.me;
                        assert(frame_valid(&f));
                        f.film = 1;
                        assert(!frame_valid(&f));
                    }
                }
                assert(frame >= 50 || !warnings);
                both += warnings == 2;
            }
            assert(both >= 48);
            /* Still a real mismatch during a covered view. The message and
               permission must now disappear, not wait for another frame. */
            put64(rigs[first_pilot].view, 0x60, 2);
            surface_frame(first_pilot);
            cycle(0, 0);
            cycle(0, 0);
            assert(!rigs[first_pilot].cache.issue && !protectable(first_pilot));
            put64(rigs[first_pilot].view, 0x60, 1);
            put32(rigs[!first_pilot].entries[0], 0, 3);
            for (unsigned j = 0; j < 15; j++) {
                surface_frame(0);
                surface_frame(1);
                cycle(0, 0);
            }
            for (unsigned k = 0; k < 2; k++) {
                assert(protectable(k) && !story_issue() && story.outcome.settled);
                PointBook book;
                assert(!(story_point_facts(&active->c, &book) & PR_LIST));
                assert(!story.result.id);
            }
        }
    for (unsigned side = 0; side < 2; side++)
        for (unsigned child = 0; child < 2; child++) {
            order_setup();
            Fixture *a = &rigs[side], *b = &rigs[!side];
            hangar_fixture(a, child);
            put64(a->view, 0x60, 2); /* Assembly/AC Data covers the parent */
            for (unsigned frame = 0; frame < 22; frame++) {
                surface_frame(side);
                cycle(0, 0);
                assert(a->cache.post && b->cache.post && !protectable(side));
            }
            put64(a->view, 0x60, 1);
            for (unsigned frame = 0; frame < 15; frame++) {
                surface_frame(side);
                cycle(0, 0);
            }
            assert(!a->cache.post && !b->cache.post && a->cache.returned);
            assert(a->cache.me.order.stage == ORDER_WITHDRAW
                   && b->cache.me.order.stage == ORDER_WITHDRAW);
        }
    puts("Garage return: six split awards including alternating 720 ms frames; four direct parent "
         "withdrawals, covered-view controls.");
}
