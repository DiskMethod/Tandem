/* Being paired does not imply compatible journals, even if both lists offer the same mission. */
static void progress_test(void) {
    unsigned cases = 0;
    for (unsigned replay = 0; replay < 2; replay++)
        for (unsigned advanced = 0; advanced < 2; advanced++) {
            for (unsigned mismatch = 0; mismatch < 7; mismatch++) {
                menus(1, 1);
                Fixture *f = &rigs[advanced];
                if (replay)
                    for (unsigned side = 0; side < 2; side++) {
                        put8(rigs[side].ctx, 0x48, 1);
                        put8(rigs[side].entries[1], 0, 3);
                    }
                if (mismatch == 0)
                    put32(f->journal, 12, 3); /* chapter */
                if (mismatch == 1)
                    put8(f->entries[0], 0, 3); /* additional clear */
                if (mismatch == 2)
                    put8(f->entries[2], 0, 4); /* locked decision */
                if (mismatch == 3)
                    put32(f->journal, 8, 0); /* unreadable */
                if (mismatch == 4)
                    put8(f->ctx, 0x48, !replay); /* mode */
                if (mismatch == 5)
                    put32(f->profiles, 0x170, 1); /* same book, different cycle */
                if (mismatch == 6)
                    put32(f->profiles, 0x170, 10000); /* unreliable cycle */
                spin(5);
                cycle(CAMPAIGN_CONFIRM, 0);
                spin(9);
                cycle(0, CAMPAIGN_CONFIRM);
                spin(28);
                for (unsigned side = 0; side < 2; side++) {
                    Fixture *p = &rigs[side];
                    assert(p->cache.me.menu_mask & bit_for(2020));
                    assert(!p->launches && !p->mail.order && !p->cache.post && !p->mail.active);
                }
                cases++;
            }
            /* Control: both journals expose campaign progress and agree. */
            menus(1, 1);
            for (unsigned side = 0; side < 2; side++) {
                put32(rigs[side].journal, 12, 3);
                put32(rigs[side].profiles, 0x170, 9999);
                put8(rigs[side].entries[0], 0, 3);
                put8(rigs[side].entries[2], 0, 4);
                put8(rigs[side].ctx, 0x48, replay);
                if (replay)
                    put8(rigs[side].entries[1], 0, 3);
            }
            spin(5);
            cycle(CAMPAIGN_CONFIRM, 0);
            spin(6);
            cycle(0, CAMPAIGN_CONFIRM);
            spin(7);
            assert(rigs[0].launches == 1 && rigs[1].launches == 1
                   && rigs[0].cache.post == rigs[1].cache.post);
        }
    printf("progress: %u incompatible pairs refused before briefing, both roles plus matching "
           "controls\n",
           cases);
}

/* Run the actual typed story protocol over the jittered transport, not
   just back-to-back endpoint calls. Select in the garage, confirm at
   different times and walk into the Tester arena in both orders. */
static unsigned queue_visit(unsigned i) {
    select_rig(i);
    callback_clock = active->c.now;
    unsigned state = order_status((uintptr_t)active->query, callback_clock);
    save_rig();
    return state;
}

static unsigned cross_visit(unsigned i, bool in) {
    select_rig(i);
    callback_clock = active->c.now;
    const Area *a = story_map(active->c.mission);
    assert(a && a->mst == 1170 && story_boundary(&sensors[a->input]));
    unsigned state = run_probe(a, 0, in);
    save_rig();
    return state;
}

static void journey_test(unsigned runs) {
    unsigned flights = 0, withdrawals = 0, drops = 0, dupes = 0, peak = 0;
    for (unsigned n = 0; n < runs; n++) {
        unsigned first = n & 1, other = !first;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 71009 + 89321 * n;
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            f->c.send = radio_send;
            assert(tc_open(&line.flow[i], 51721 + n * 19 + i, !i, clock_ms));
            enter(f, 9001, 2 + i);
            f->ids[1] = 7980;
            put32(f->entries[1], 4, 7980);
            put32(f->rows[1], 0x98, 7980);
            put32(f->lambda[1], 8, 7980);
            put32(f->view, 0x5c4, i ? 0 : 1);
        }
        travel(4100, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            rigs[i].c.mission_view = (uintptr_t)rigs[i].view;
        travel(1220, 0, 0);
        travel(2000, CAMPAIGN_CONFIRM, 0);
        travel(20, 0, CAMPAIGN_CONFIRM);
        for (unsigned j = 0; j < 120; j++) {
            travel(20, 0, 0);
            for (unsigned i = 0; i < 2; i++)
                if (rigs[i].launches)
                    rigs[i].c.mission_view = 0;
        }
        assert(rigs[0].cache.post && rigs[0].cache.post == rigs[1].cache.post);
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            assert(f->launches == 1 && f->cache.me.order.stage == ORDER_REVIEW);
            f->mail.prepare_view = f->cache.post;
            put64(f->query, 0, IMAGE + 0x3871aa8);
            ptr(f->query, 0x40, f->command);
            put64(f->query, 0x48, 2);
            put64(f->command, 0, IMAGE + 0x390c0d0);
            put32(f->command, 8, 7980);
        }
        for (unsigned j = 0; j < 75; j++) {
            assert(queue_visit(first) == 1);
            travel(20, 0, 0);
        }
        if (n % 4 < 2) {
            /* A positive return to the list while a confirmed native
               launch is waiting must revoke both copies, even with
               duplicated traffic or an old pending selection. */
            Fixture *f = &rigs[other];
            f->c.mission_view = (uintptr_t)f->view;
            f->state.selection = 7980;
            for (unsigned j = 0; j < 85; j++) {
                assert(queue_visit(first) != 0);
                travel(20, 0, 0);
            }
            assert(queue_visit(first) == 3 && !rigs[0].cache.post && !rigs[1].cache.post);
            assert(!rigs[0].mail.issued && !rigs[1].mail.issued);
            withdrawals++;
        } else {
            unsigned issued[2] = {0};
            for (unsigned j = 0; j < 195; j++) {
                for (unsigned i = 0; i < 2; i++)
                    if (!issued[i]) {
                        unsigned status = queue_visit(i);
                        assert(status <= 1);
                        if (!status)
                            issued[i] = (unsigned)clock_ms;
                    }
                travel(20, 0, 0);
                if (issued[0] && issued[1])
                    break;
            }
            assert(issued[0] && issued[1]);
            unsigned spread = issued[0] < issued[1] ? issued[1] - issued[0] : issued[0] - issued[1];
            if (spread > peak)
                peak = spread;
            assert(spread < 850);
            for (unsigned j = 0; j < 135; j++) {
                preplay_at(first, 100000, rigs[first].c.now);
                if (j > 30)
                    preplay_at(other, 100000, rigs[other].c.now);
                if (j < 30)
                    assert(!rigs[first].controls.cue_passed);
                travel(20, 0, 0);
            }
            for (unsigned i = 0; i < 2; i++) {
                assert(rigs[i].controls.cue_passed && rigs[i].cache.me.cue.phase == CINE_PLAY);
                put32(rigs[i].movie_data, 0x150, 0);
                rigs[i].mail.confirmed = rigs[i].cache.post;
            }
            travel(840, 0, 0);
            enter(&rigs[first], 7980, 11);
            travel(1180, 0, 0);
            enter(&rigs[other], 7980, 16);
            travel(2120, 0, 0);
            assert(admitted(0) && admitted(1));
            unsigned early = (n >> 2) & 1;
            for (unsigned j = 0; j < 160; j++) {
                if (j == 25)
                    line.blocked = 1u << early;
                if (j == 48)
                    line.blocked = 0;
                assert(!cross_visit(early, true) && !cross_visit(!early, false));
                travel(20, 0, 0);
            }
            /* Withdraw for almost a second, then enter again. */
            for (unsigned j = 0; j < 40; j++) {
                assert(!cross_visit(early, false) && !cross_visit(!early, false));
                travel(20, 0, 0);
            }
            unsigned crossed[2] = {0};
            for (unsigned j = 0; j < 180; j++) {
                crossed[0] += cross_visit(0, true);
                crossed[1] += cross_visit(1, true);
                travel(20, 0, 0);
            }
            for (unsigned i = 0; i < 2; i++) {
                assert(crossed[i] == 1 && rigs[i].cache.me.hit[0] == 3 && !rigs[i].cache.me.credit);
            }
            flights++;
        }
        drops += line.drop;
        dupes += line.duplicate;
    }
    printf("Team travel: %u shared crossings and %u withdrawals; %u dropped, %u duplicated, worst "
           "command separation %u ms\n",
           flights, withdrawals, drops, dupes, peak);
}
