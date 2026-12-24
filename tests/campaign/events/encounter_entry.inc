#include "tests/campaign/events/entry_probes.inc"

static void read_visit(unsigned side) {
    select_rig(side);
    const Area *a = story_map(2180);
    const VisitRule *v = visit_for(a);
    assert(v && v->signal == 3503 && sensors[a->input + v->input].event == 3003);
    uint64_t token = story.input.token;
    TalkResult result = {.type = 2};
    visit_sample(a, token, v->signal, &result);
    result.value = 1;
    visit_sample(a, token, v->signal + 1, &result);
    visit_sample(a, token + 256, v->signal, &result);
    visit_sample(story_map(2010), token, v->signal, &result);
    assert(bridge.visit.read != token);
    visit_sample(a, token, v->signal, &result);
    assert(bridge.visit.read == token && result.value == 1);
    save_rig();
}

static void opening_queue_test(void) {
    const Area *a = story_map(2180);
    const OpeningRule *o = opening_for(a);
    ocean_pair();
    select_rig(1);
    uint64_t t = story.input.token;
    uint8_t *mgr = active->talks, *cmd = active->command, *row = active->geom_cell;
    uintptr_t owner = (uintptr_t)cmd;
    ptr(cmd, 8, mgr);
    ptr(mgr, 0x48, cmd);
    ptr(mgr, 0x90, row);
    ptr(mgr, 0x98, row);
    ptr(mgr, 0xa0, row + 96);
    StoryTalkCall call = {.code = 214, .known = 3, .argc = 2, .arg = {0, o->event}};
    OpeningIntent exact = opening_intent(memory, a, t, owner, &call);
    assert(exact.token == t && !exact.count);
    call.arg[0]++;
    assert(!opening_intent(memory, a, t, owner, &call).token);
    call.arg[0]--;
    call.arg[1]++;
    assert(!opening_intent(memory, a, t, owner, &call).token);
    call.arg[1]--;
    call.code++;
    assert(!opening_intent(memory, a, t, owner, &call).token);
    opening_appended(memory, a, owner, exact);
    assert(!bridge.visit.enqueued);
    put32(row, 0, 0);
    put32(row, 4, story_map_base(a) + o->event);
    ptr(mgr, 0x98, row + 64);
    opening_appended(memory, a, owner, exact);
    assert(!bridge.visit.enqueued);
    ptr(mgr, 0x98, row + 32);
    bridge.active = t + 256;
    opening_appended(memory, a, owner, exact);
    assert(!bridge.visit.enqueued);
    bridge.active = t;
    opening_appended(memory, a, owner, exact);
    assert(bridge.visit.enqueued == t);
    visit_tick(&active->c, a);
    assert(story.input.enqueued);
    assert(story_staged(&active->c) == &o->actors); /* not a combat permit */
}

static void test_encounter_waits_for_shared_interaction(void) {
    for (unsigned lead = 0; lead < 2; lead++) {
        unsigned second = !lead;
        ocean_pair();
        for (unsigned k = 1; k <= 9; k++) {
            assert(map_button(lead, true, k));
            assert(!map_button(second, false, k));
        }
        spin(3);
        for (unsigned j = 0; j < 8; j++) {
            assert(!map_button(lead, false, 0) && !map_button(second, false, 0));
            spin(1);
        }
        /* Either side can press once, not just the host. A visible
           actor is not proof the player occupies its button shape. */
        assert(!map_button(lead, true, 0));
        rigs[second].forbidden = true;
        for (unsigned j = 0; j < 32; j++) {
            for (unsigned i = 0; i < 2; i++)
                assert(!map_button(i, false, 0));
            spin(1);
        }
        assert(rigs[lead].out.boarding_stage == BOARDING_PRESENT
               && !rigs[second].out.boarding_stage);
        rigs[second].forbidden = false;
        put32(rigs[second].target, 0x380, 10100292);
        for (unsigned j = 0; j < 8; j++) {
            for (unsigned i = 0; i < 2; i++)
                assert(!map_button(i, false, 0));
            spin(1);
        }
        assert(!rigs[second].out.boarding_stage);
        put32(rigs[second].target, 0x380, 10100291);
        unsigned released[2] = {0};
        for (unsigned j = 0; j < 22; j++) {
            for (unsigned i = 0; i < 2; i++)
                released[i] += map_button(i, false, 0);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++)
            assert(released[i] == 1 && rigs[i].out.boarding_stage == BOARDING_DEPARTED
                   && !rigs[i].pulses);
        /* One watcher and one live pilot. The former need not reach
           the cabin; both still have to reach the real script node. */
        ocean_pair();
        rigs[second].c.down = true;
        rigs[second].forbidden = true;
        rigs[lead].c.guest = NULL;
        rigs[lead].c.synced = false;
        spin(3);
        assert(!map_button(lead, true, 0));
        for (unsigned j = 0; j < 15; j++) {
            assert(!map_button(lead, false, 0));
            spin(1);
        }
        for (unsigned j = 0; j < 18; j++) {
            for (unsigned i = 0; i < 2; i++)
                released[i] += map_button(i, false, 0);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++)
            assert(released[i] == 2);
        ocean_pair();
        for (unsigned j = 0; j < 12; j++) {
            assert(!landing_gate(lead, true, false, 0));
            assert(!landing_gate(second, false, false, 0));
            spin(1);
        }
        rigs[second].c.down = true;
        for (unsigned j = 0; j < 16; j++) {
            bool a = landing_gate(lead, true, false, 0), b = landing_gate(second, false, false, 0);
            if (b) {
                assert(!landing_gate(second, false, true, 0));
                for (unsigned k = 1; k <= 3; k++)
                    assert(landing_gate(second, false, true, k));
            }
            released[lead] += a;
            released[second] += b;
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(released[i] == 3);
            read_visit(i);
            for (unsigned j = 0; j < (i == second ? 2 : 3); j++)
                assert(!landing_gate(i, false, true, 0));
            assert(landing_gate(i, false, true, 0));
            assert(!landing_gate(i, true, true, 0));
        }
        /* The zone isn't a solid boundary. Do not require the first
           pilot to turn back and redo a non-repeating crossing. */
        ocean_pair();
        for (unsigned j = 0; j < 104; j++) {
            assert(!landing_gate(lead, j == 1, false, 0));
            assert(!landing_gate(second, false, false, 0));
            spin(1);
        }
        for (unsigned j = 0; j < 20; j++) {
            released[lead] += landing_gate(lead, false, false, 0);
            released[second] += landing_gate(second, j == 0, false, 0);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(released[i] == 4 && rigs[i].cache.input.visit_bits == 3);
            /* A pause is not evidence that the controller observed
               this one-shot flag. Even a missing reader has a bound. */
            for (unsigned j = 0; j < 12; j++)
                assert(!landing_gate(i, false, true, 0));
            if (i == lead)
                read_visit(i);
            else
                for (unsigned j = 12; j < 90; j++)
                    assert(!landing_gate(i, false, true, 0));
            assert(landing_gate(i, false, true, 0));
        }
        spin(2);
        assert(rigs[lead].cache.input.visit_bits == 15
               && rigs[second].cache.input.visit_bits == 27);
        /* An ended room is not a permanent lock on a native control. */
        reset();
        select_rig(lead);
        assert(map_button(lead, true, 0));
    }
    opening_queue_test();
    puts("Environmental lift: one press, both roles, 9 foreign controls, absent/changed/missing "
         "station, passenger, separate visits, ESD read and append.");
}

static void query_pair(unsigned row, unsigned cycles, unsigned first, unsigned *returns) {
    for (unsigned j = 0; j < cycles; j++) {
        returns[first] += threshold(first, row, false);
        returns[!first] += threshold(!first, row, false);
        spin(1);
    }
}

static void unlock_test(void) {
    const OpeningRule *o = opening_for(story_map(2180));
    assert(o && o->event == 2050 && o->actors.count == 7 && o->finish != o->lead);
    for (unsigned i = 0; i < 7; i++)
        assert(o->actors.slot[i] == 2436 + i);
    for (unsigned lead = 0; lead < 2; lead++) {
        unsigned other = !lead, got[2] = {0};
        ocean_pair();
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(story_staged(&active->c) == &o->actors);
            Campaign changed = active->c;
            changed.epoch++;
            assert(!story_staged(&changed));
            changed = active->c;
            changed.peer_epoch++;
            assert(!story_staged(&changed));
            changed = active->c;
            changed.engine = false;
            assert(!story_staged(&changed));
            changed = active->c;
            changed.world = false;
            assert(!story_staged(&changed));
            changed = active->c;
            changed.mission = 2010;
            assert(!story_staged(&changed));
            set_checkpoint(&rigs[i], 791);
        }
        spin(5);
        /* False on both sides is not an action. A fresh request and a
           previously polled but now absent terminal must also wait. */
        query_pair(o->lead, 8, lead, got);
        for (unsigned j = 0; j < 8; j++) {
            assert(!threshold(lead, o->lead, false));
            spin(1);
        }
        assert(!threshold(lead, o->lead, true));
        for (unsigned j = 0; j < 60; j++) {
            assert(!threshold(lead, o->lead, false));
            spin(1);
        }
        assert(!got[0] && !got[1]);
        assert(rigs[lead].out.hit[o->lead] == (SG_SOURCE | SG_POLL));
        assert(!rigs[other].out.hit[o->lead]);
        StoryFrame bad = rigs[lead].out;
        bad.hit[o->finish] = SG_POLL;
        assert(!frame_valid(&bad));
        bad = rigs[lead].out;
        for (unsigned x = 0; x < 256; x++) {
            bad.hit[o->lead] = (uint8_t)x;
            assert(frame_valid(&bad)
                   == (x == 0 || x == 1 || x == 3 || x == 5 || x == 7 || x == 13 || x == 15));
        }
        /* Having two live expressions is still not sufficient with
           evidence of different local checkpoints. */
        set_checkpoint(&rigs[lead], 790);
        spin(5);
        query_pair(o->lead, 30, lead, got);
        unsigned notes[2] = {rigs[0].notes, rigs[1].notes};
        query_pair(o->lead, 10, lead, got);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(story_checkpoint_split(&active->c) && story.input.split.told);
            assert(notes[i] && notes[i] == active->notes && !got[i]);
        }
        set_checkpoint(&rigs[other], 790);
        spin(6);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(!story_checkpoint_split(&active->c) && story.input.agreed_cp == 790);
        }
        cycle(CAMPAIGN_PAUSE, 0);
        spin(5);
        assert(story_paused());
        query_pair(o->lead, 20, lead, got);
        assert(!got[0] && !got[1]);
        cycle(0, CAMPAIGN_PAUSE);
        spin(6);
        assert(!story_paused());
        rigs[lead].drops = 3;
        rigs[other].drops = 2;
        query_pair(o->lead, 25, lead, got);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(got[i] == 1 && story_staged(&active->c) == &o->actors);
            assert(active->out.hit[o->lead] == (i == lead ? 15 : 13));
            assert(!threshold(i, o->lead, true));
        }
        /* Seeing the first predicate must not cause the second. */
        query_pair(o->finish, 9, lead, got);
        assert(got[0] == 1 && got[1] == 1);
        assert(!threshold(other, o->finish, true));
        rigs[other].drops = 2;
        query_pair(o->finish, 25, lead, got);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(got[i] == 2 && !story_staged(&active->c));
            assert(active->out.hit[o->finish] == (i == other ? 15 : 13));
            assert(!threshold(i, o->finish, true));
        }
        /* An observing pilot without a pose can consume the same
           registration. No remote-only progress if it is missing. */
        ocean_pair();
        rigs[other].c.down = true;
        rigs[lead].c.synced = false;
        rigs[lead].c.guest = NULL;
        spin(4);
        for (unsigned j = 0; j < 2; j++) {
            unsigned i = j ? o->finish : o->lead;
            assert(!threshold(lead, i, true));
            for (unsigned k = 0; k < 6; k++) {
                assert(!threshold(lead, i, false));
                spin(1);
            }
            query_pair(i, 18, lead, got);
            assert(got[0] == 3 + j && got[1] == 3 + j);
        }
        flight(2010);
        select_rig(lead);
        assert(!story_staged(&active->c));
    }
    puts("Encounter: ordered scan, independent local queries, one genuine source per comparison, "
         "pause, loss, different checkpoints, KO and scope.");
}
