/* Use the real bilateral story sender/receiver and the CP reader, including
   the case where a spectator never gets a native checkpoint of its own. */
static void crossings_test(void) {
    unsigned runs = 0;
    for (unsigned row = 0; row < CONTRACTS; row++) {
        const Contract *x = &contracts[row];
        const Area *a = &areas[x->area];
        for (unsigned n = 0; n < a->n_marker; n++)
            for (unsigned k = 0; k < 2; k++) {
                flight(x->id);
                if (!admitted(0) || !admitted(1)) {
                    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                    spin(6);
                }
                assert(admitted(0) && admitted(1));
                uint16_t marker = markers[a->marker + n].id;
                Fixture *survivor = &rigs[!k], *spectator = &rigs[k];
                spectator->c.down = true;
                spin(8);
                select_rig(k);
                assert(story.me.cp == CP_EMPTY && story.peer.witness
                       && !story_recovery(&active->c));
                set_checkpoint(survivor, marker);
                spin(3);
                select_rig(k);
                assert(!story_recovery(&active->c));
                spin(8);
                select_rig(k);
                assert(story_recovery(&active->c) == marker && !common_checkpoint());
                assert(story.me.cp == CP_EMPTY && !story.me.marker);
                StoryFrame m = story.me, p = story.peer;
                Campaign valid = active->c;
#define REJECT_CROSS(expr)                   \
    do {                                     \
        (expr);                              \
        assert(!story_recovery(&active->c)); \
        active->c = valid;                   \
        story.me = m;                        \
        story.peer = p;                      \
    } while (0)
                REJECT_CROSS(story.peer.witness++);
                REJECT_CROSS(story.peer.cp_history |= checkpoint_bit(m.live, marker));
                REJECT_CROSS(story.peer.down = 1);
                REJECT_CROSS(story.peer.cp_cell = 0);
                REJECT_CROSS(active->c.peer_scene++);
                REJECT_CROSS(active->c.peer_epoch++);
                REJECT_CROSS(active->c.epoch++);
                REJECT_CROSS(active->c.engine = false);
                REJECT_CROSS(active->c.peer_down = true);
                REJECT_CROSS(active->c.now += 500);
                REJECT_CROSS(story.me.pause = 1);
                REJECT_CROSS(story.peer.film = 1);
                REJECT_CROSS(story.peer.outcome.edges |= ESD_RESULTS);
                REJECT_CROSS(story.me.handoff = 1);
                REJECT_CROSS(story.me.cp = 0);
#undef REJECT_CROSS
                if (a->n_marker > 1) {
                    set_checkpoint(spectator, markers[a->marker + (n + 1) % a->n_marker].id);
                    spin(6);
                    select_rig(k);
                    assert(!story_recovery(&active->c) && !common_checkpoint());
                }
                set_checkpoint(spectator, marker);
                spin(5);
                select_rig(k);
                assert(story_recovery(&active->c) == marker && common_checkpoint());
                /* The native result may arrive between the health tick
                   and the story tick. A shared marker cannot overrule it. */
                uint64_t raw = atomic_load(&bridge.outcome);
                outcome_record(story.outcome.token, ESD_OTHER);
                assert(!story_recovery(&active->c));
                atomic_store(&bridge.outcome, raw);
                story.peer.outcome.edges |= ESD_CLEAR;
                assert(!story_recovery(&active->c));
                select_rig(k);
                story.me.handoff = NEXT_CYCLE;
                assert(!story_recovery(&active->c));
                select_rig(k);
                story.split_stamp = story.me.outcome.stamp;
                assert(!story_recovery(&active->c));
                select_rig(k);
                ++story.peer.outcome.stamp;
                assert(!story_recovery(&active->c));
                select_rig(k);
                assert(story_recovery(&active->c) == marker);
                assert(!survivor->retries && !spectator->retries);
                runs++;
            }
    }
    /* One retained receipt + repeated polls, then an outage and a new
       observation. Polling an old heartbeat cannot start a recovery. */
    for (unsigned k = 0; k < 2; k++) {
        reset();
        spin(5);
        for (unsigned j = 0; j < 2; j++) {
            enter(&rigs[j], 2080, j);
            rigs[j].c.scene = rigs[j].c.peer_scene = 0x323c0000;
        }
        spin(6);
        if (!admitted(0) || !admitted(1)) {
            cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
            spin(6);
        }
        assert(admitted(0) && admitted(1));
        rigs[k].c.down = true;
        spin(7);
        set_checkpoint(&rigs[!k], 520);
        put32(rigs[!k].flow, 0xeb0, 0x323c0000);
        spin(2);
        select_rig(k);
        assert(story.rescue.marker == 520 && !story.rescue.ready);
        rigs[!k].drops = 7;
        rigs[!k].fresh = false;
        spin(5);
        select_rig(k);
        assert(!story_recovery(&active->c));
        rigs[!k].drops = 0;
        spin(2);
        select_rig(k);
        assert(!story_recovery(&active->c));
        spin(9);
        select_rig(k);
        assert(story_recovery(&active->c) == 520 && !common_checkpoint());
        rigs[k].c.down = false;
        spin(5);
        rigs[k].c.down = true;
        spin(8);
        select_rig(k);
        assert(!story_recovery(&active->c));
    }
    printf("Survivor CP: %u authentic marker/role pairs, no copied retry, outage, retained frame, "
           "KO and outcome controls\n",
           runs);
    assert(runs == 130);
}
