/* The only substituted boundaries are AC6's action and pause services.
   No packets, progression values, or confirmations are auto-generated. */
static void accepted_exit(unsigned who, uint64_t result) {
    select_rig(who);
    assert(atomic_load(&control.retire));
    retire_result(atomic_load(&control.retire), result);
    save_rig();
}

static void retire_pair(void) {
    for (unsigned who = 0; who < 2; who++)
        for (unsigned leave = 0; leave < 2; leave++) {
            flight(2020);
            spin(6);
            Fixture *a = &rigs[who], *b = &rigs[!who];
            native_start_button(who, 7, 1);
            spin(6);
            a->c.engine = b->c.engine = false; /* mission update frozen */
            a->drops = 4;
            b->drops = 3;
            assert(a->controls.opened && b->controls.opened);
            unsigned action = leave ? CAMPAIGN_DISBAND : CAMPAIGN_RETURN;
            cycle(who ? 0 : action, who ? action : 0);
            spin(18);
            for (unsigned i = 0; i < 2; i++) {
                Fixture *f = &rigs[i];
                assert(f->retirements == 1 && !f->retries && !f->launches);
                assert(!f->resumes && !f->cache.exit.unpair && !admitted(i));
                assert(f->out.hall.source == (leave ? HALL_UNPAIR : HALL_RETIRE));
                assert(!f->controls.reel.active && !f->controls.cue_scope);
            }
            enter(a, 9001, 35);
            spin(35);
            assert(!a->cache.exit.unpair && !b->cache.exit.unpair);
            assert(!a->controls.waiting && !a->out.plan.kind);
            enter(b, 9001, 50);
            spin(31);
            for (unsigned i = 0; i < 2; i++) {
                Fixture *f = &rigs[i];
                assert(f->retirements == 1 && !f->cache.exit.active && !f->controls.request);
                assert(f->cache.exit.unpair == !!leave);
                assert(!f->out.hall.source && !f->controls.waiting);
            }
        }
    /* No partner needed to click yes. Two original confirmations do
       not cause an additional local submission on either machine. */
    flight(2020);
    accepted_exit(0, 2);
    accepted_exit(1, 2);
    spin(16);
    assert(!rigs[0].retirements && !rigs[1].retirements);
}

static void retire_vetoes(void) {
    for (unsigned bad = 0; bad < 20; bad++) {
        flight(2020);
        spin(4);
        Fixture *b = &rigs[1];
        uint8_t *data = b->backend.param + 16;
        switch (bad) {
            case 0:
                put32(b->flow, 0x24, 2020);
                break;
            case 1:
                put32(b->profiles, 0x88, 2025);
                break;
            case 2:
                put16(data, route_at(CONTRACTS) + 4, 601);
                break;
            case 3:
                put32(data, route_at(CONTRACTS) + 8, 100100);
                break;
            case 4:
                put8(data, route_at(CONTRACTS) + 20, 1);
                break;
            case 5:
                put8(data, route_at(CONTRACTS) + 21, 1);
                break;
            case 6:
                put32(data, 41924 + 8 * CONTRACTS, 111);
                break;
            case 7:
                put32(b->flow, 0xcc4, 9);
                break;
            case 8:
                put32(b->flow, 0xcbc, 0);
                break;
            case 9:
                put32(b->flow, 0xcb4, 2);
                break;
            case 10:
                put32(b->session, 8, 1);
                break;
            case 11:
                put32(b->session, 0x10, 4);
                break;
            case 12:
                put8(b->flow, 0x10, 1);
                break;
            case 13:
                put64(b->chars, 0xa5a0, 0);
                break;
            case 14:
                put32(b->backend.record, 0x48, 2025);
                break;
            case 15:
                ptr(b->root, 0x78, b->misc);
                break;
            case 16:
                put32(b->backend.pilot_data, 0x278, 0);
                break;
            case 17:
                put32(b->movie_data, 0x150, 3);
                break;
            case 18:
                put32(b->flow, 0x24, 2030);
                break;
            case 19:
                ptr(b->root, 0x68, b->misc);
                put64(b->root, 0x70, 47);
                break;
        }
        accepted_exit(0, 2);
        spin(52);
        assert(!b->retirements && !b->retries && !b->launches && !b->resumes);
        assert(!b->out.hall.source && !b->cache.exit.accepted);
        if (bad == 15 || bad == 7) {
            put32(b->flow, 0xcc4, 0);
            put64(b->root, 0x78, 0);
            spin(8);
            assert(b->retirements == 1 && b->cache.exit.accepted);
        }
    }
    for (unsigned bad = 0; bad < 2; bad++) {
        flight(2020);
        Fixture *b = &rigs[1];
        b->refuse_exit = !bad;
        b->corrupt_exit = !!bad;
        accepted_exit(0, 2);
        spin(105);
        assert(b->retirements == 1 && !b->out.hall.source && !b->cache.exit.accepted);
        assert(story_exit_state(&b->c) == EXIT_STALLED);
    }
    /* A valid result must beat a request still waiting for the menu.
       Do not lose a checkpoint attempting to leave a completed mission. */
    flight(2020);
    rigs[1].skip_exit = true;
    accepted_exit(0, 2);
    spin(4);
    assert(rigs[1].controls.request);
    select_rig(1);
    outcome_record(story.outcome.token, ESD_CLEAR);
    save_rig();
    rigs[1].skip_exit = false;
    spin(6);
    assert(!rigs[1].retirements && !rigs[1].controls.request && !rigs[1].out.hall.source);
}

static void retire_gap(void) {
    /* No timeout forces an AC6 operation, even with one-way loss.
       An Escape on the local waiting menu cannot resume the sortie. */
    for (unsigned who = 0; who < 2; who++) {
        flight(2020);
        spin(6);
        Fixture *a = &rigs[who], *b = &rigs[!who];
        a->drops = 3000;
        spin(4);
        assert(!a->controls.waiting && !b->controls.waiting);
        spin(7);
        assert(a->controls.waiting && b->controls.waiting);
        a->drops = 0;
        spin(9);
        assert(admitted(0) && admitted(1));
        a->drops = 3000;
        spin(1600);
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            assert(!admitted(i) && f->controls.waiting && story_exit_state(&f->c) == EXIT_GAP
                   && !f->retirements && !f->retries && !f->cache.exit.unpair);
        }
        unsigned opened = b->pauses;
        put64(b->root, 0x68, 0);
        spin(4);
        assert(b->controls.waiting && b->pauses == opened + 1);
        a->c.linked = b->c.linked = false;
        a->c.engine = b->c.engine = false;
        spin(4);
        cycle(who ? CAMPAIGN_RETURN : 0, who ? 0 : CAMPAIGN_RETURN);
        spin(12);
        assert(b->retirements == 1 && !a->retirements && a->controls.waiting);
        enter(b, 9001, 23);
        spin(9);
        assert(!b->controls.waiting);
    }
    /* Even after the carrier is gone, Return remains a *local*
       operation. A completed garage load releases its waiting lease. */
    flight(2020);
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.linked = false;
        rigs[i].c.room = 0;
    }
    spin(10);
    cycle(CAMPAIGN_RETURN, 0);
    spin(7);
    assert(rigs[0].retirements == 1 && !rigs[1].retirements && rigs[1].controls.waiting);
    enter(&rigs[0], 9001, 5);
    spin(5);
    assert(!rigs[0].controls.waiting);
    /* One sudden garage event without a positive acceptance could be
       anything. No return request, and no twelve-second solo window. */
    flight(2020);
    enter(&rigs[0], 9001, 6);
    spin(12);
    assert(rigs[1].controls.waiting && !rigs[1].retirements);
    /* The replacement process has no matching anchor, even if the
       mission and position happen to match. */
    flight(2020);
    rigs[0].c.room = rigs[1].c.room = 721;
    spin(15);
    assert(!admitted(0) && !admitted(1) && !rigs[0].cache.exit.token && rigs[0].controls.waiting
           && rigs[1].controls.waiting);
}

static void retire_stale(void) {
    flight(2020);
    accepted_exit(0, 2);
    spin(2);
    StoryFrame old = rigs[0].out;
    assert(frame_valid(&old) && old.hall.source == HALL_RETIRE);
    for (unsigned i = 0; i < 9; i++) {
        StoryFrame b = old;
        switch (i) {
            case 0:
                b.hall.host++;
                break;
            case 1:
                b.hall.id = 2025;
                break;
            case 2:
                b.hall.mode = MODE_REPLAY;
                break;
            case 3:
                b.hall.ticket = duo_vote_ticket(1, false);
                break;
            case 4:
                b.hall.reserved = 1;
                break;
            case 5:
                b.cue = (CineWire){300001, 2, 0, CINE_WAIT};
                break;
            case 6:
                b.pause = 1;
                b.revision = 1;
                break;
            case 7:
                b.hall.wing = 0;
                break;
            case 8:
                b.version--;
                break;
        }
        assert(!frame_valid(&b));
    }
    flight(2020);
    spin(4);
    select_rig(1);
    uint64_t prior = atomic_load(&control.retire);
    old.seq = story.peer.seq + 1;
    old.hall.wing++;
    assert(frame_valid(&old) && story_receive(&active->c, STORY_PACKET, &old, sizeof old));
    story_tick(&active->c);
    assert(!story.exit.active && !story_retire_pending());
    enter(active, 2020, 28);
    story_tick(&active->c);
    retire_result(prior, 2);
    assert(!story.exit.active && !story_retire_pending() && atomic_load(&control.retired) != prior);
}

/* The first complete exit receipt can surface only *after* a garage
   epoch is on the wire. A menu action by that pilot must not drop it.
   The other game has a valid, active ticket but no new local input. */
static void unseat(unsigned side);

static void retire_transition(void) {
    for (unsigned first = 0; first < 2; first++)
        for (unsigned loaded = 0; loaded < 3; loaded++) {
            flight(7980);
            spin(6);
            Fixture *a = rigs + first, *b = rigs + !first;
            assert(admitted(first) && admitted(!first));
            a->drops = 15;
            accepted_exit(first, 2);
            unseat(first);
            a->state.gate = GATE_UNKNOWN;
            spin(7);
            assert(!a->retirements && !b->retirements);
            enter(a, 9001, 7);
            a->state.gate = loaded == 0 ? GATE_INACTIVE : loaded == 1 ? GATE_IDLE : GATE_UNKNOWN;
            spin(30);
            if (!b->cache.exit.accepted)
                fprintf(stderr,
                        "late %u/%u: dropped %u hall %u exit tokens %llu/%llu request %llu "
                        "retirement %u expected %u peer %u %d\n",
                        first, loaded, a->drops, a->out.hall.source,
                        (unsigned long long)a->cache.exit.token,
                        (unsigned long long)b->cache.exit.token,
                        (unsigned long long)b->controls.request, b->retirements,
                        b->cache.exit.pair.id, b->cache.peer.hall.source, b->cache.peer.live);
            assert(b->retirements == 1 && b->cache.exit.accepted && !b->retries);
            enter(b, 9001, 8);
            spin(24);
            assert(!a->cache.exit.active && !b->cache.exit.active && !a->retirements
                   && b->retirements == 1);
        }
}

#include "tests/campaign/presentation/pause_surface.inc"

static void return_test(void) {
    pause_surface_test();
    retire_transition();
    retire_pair();
    retire_vetoes();
    retire_gap();
    retire_stale();
    flight(2010);
    put32(rigs[0].profiles, 0x88, 2010);
    cycle(CAMPAIGN_RETURN, 0);
    spin(5);
    assert(!rigs[0].retirements && !rigs[1].retirements);
    for (unsigned first = 0; first < 2; first++) {
        flight(2020);
        spin(5);
        accepted_exit(first, 4);
        spin(5);
        assert(admitted(0) && admitted(1));
        accepted_exit(first, 2);
        enter(&rigs[first], 9001, 12);
        spin(6);
        assert(!rigs[first].retirements && rigs[!first].retirements == 1);
        assert(!admitted(0) && !admitted(1));
        enter(&rigs[!first], 9001, 15);
        spin(22);
        for (unsigned i = 0; i < 2; i++) {
            assert(!rigs[i].cache.exit.active && !rigs[i].cache.exit.unpair);
            assert(!rigs[i].controls.waiting && !rigs[i].out.hall.source);
        }
    }
    puts("return: accepted native quit from either pilot, garage echo and refusal");
}
