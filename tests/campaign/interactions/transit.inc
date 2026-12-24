/* Local passage claims from both sides. No action, death bit, or
   checkpoint store is synthesized. A third unobserved wait is not inferred. */
static void approach(unsigned k, const Area *a, unsigned region) {
    select_rig(k);
    assert(run_probe(a, region, true));
    save_rig();
    spin(4);
}

static void ascent_receipt_tests(void) {
    for (unsigned side = 0; side < 2; side++) {
        moment_live(2080);
        const Area *a = story_map(2080);
        const Passage *r = passage_for(a);
        assert(r);
        Fixture *above = rigs + side, *below = rigs + (!side);
        set_checkpoint(above, r->opened);
        approach(side, a, r->left);
        approach(side, a, r->right);
        select_rig(!side);
        assert(!story_ascent(&active->c)); /* geometry mismatch */
        set_checkpoint(below, r->opened);
        spin(5);
        select_rig(!side);
        assert(story_ascent(&active->c) == r->opened);
        select_rig(side);
        assert(!story_ascent(&active->c)); /* never pull the leader */
        spin(154);
        select_rig(!side);
        assert(!story_ascent(&active->c));
        set_checkpoint(above, r->passed);
        set_checkpoint(below, r->passed);
        spin(4);
        select_rig(!side);
        assert(!story_ascent(&active->c)); /* marker alone not enough */
        approach(side, a, r->sensor);
        select_rig(!side);
        assert(story_ascent(&active->c) == r->passed);
        (void)run_probe(a, r->sensor, false);
        save_rig();
        spin(2);
        select_rig(!side);
        assert(story_ascent(&active->c) == r->passed);
        approach(!side, a, r->sensor);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!story_ascent(&active->c));
        }
    }
    puts("Ascent receipts: personal region vs mirror, both floors and roles; split, stale, shared, "
         "and CP-only denied");
}

static void passage_tests(void) {
    ascent_receipt_tests();
    unsigned yes = 0, no = 0;
    for (unsigned h = 0; h < CONTRACTS; h++) {
        unsigned mission = contracts[h].id;
        const Area *a = story_map(mission);
        const Passage *r = passage_for(a);
        if (!r)
            continue;
        unsigned slots[] = {r->gate, r->echo, r->aux};
        MomentWire wire = {0};
        moment_offer(&wire, r->arm, 1, true);
        wire.ending[PASSAGE_CHANNEL] = 13;
        assert(!moment_valid(a, &wire, true));
        for (unsigned i = 0; i < 3; i++) {
            moment_offer(&wire, slots[i], 1, false);
            moment_publish(&wire, slots[i], true);
            assert(moment_valid(a, &wire, false) == (i > 0));
        }
        moment_offer(&wire, r->arm, 1, false);
        assert(!moment_valid(a, &wire, true));
        moment_offer(&wire, r->arm, 1, true);
        moment_offer(&wire, r->echo, 2, false);
        moment_publish(&wire, r->echo, true);
        assert(!moment_valid(a, &wire, true));
        for (unsigned source = 0; source < 2; source++)
            for (unsigned f = 0; f < 15; f++) {
                test_controller[0] = test_controller[1] = 33;
                if (f == 1)
                    test_controller[source] = 0;
                if (f == 2)
                    test_controller[!source] = 0;
                if (f == 3)
                    test_controller[source] = 34;
                if (f == 4)
                    test_controller[0] = test_controller[1] = 65569;
                moment_live(mission);
                if (f != 5) {
                    for (unsigned k = 0; k < 2; k++)
                        assert(!check_moment(k, r->arm, true, true));
                    spin(2);
                    for (unsigned k = 0; k < 2; k++)
                        assert(check_moment(k, r->arm, false, true));
                    spin(2);
                }
                if (f == 6)
                    rigs[!source].mail.moments.sites[r->arm].consumed |= MOMENT_LOCAL;
                if (f == 7)
                    rigs[source].mail.moments.sites[r->arm].consumed |= MOMENT_LOCAL;
                if (f == 8)
                    test_controller[0] = test_controller[1] = 37;
                if (f == 9)
                    assert(!check_moment(source, r->gate, true, false));
                if (f == 10)
                    assert(!check_moment(!source, r->gate, true, false));
                if (f == 11)
                    rigs[!source].c.peer_scene++;
                if (f == 12)
                    rigs[source].drops = 1;
                uint8_t native = f == 13 ? 3 : f == 14 ? 5 : 7, received[2] = {0};
                for (unsigned j = 0; j < 3; j++) {
                    assert(!check_moment(source, slots[j], true, (native >> j) & 1));
                    assert(!check_moment(!source, slots[j], true, false));
                }
                for (unsigned tick = 0; tick < 12; tick++) {
                    spin(1);
                    for (unsigned j = 0; j < 3; j++)
                        for (unsigned k = 0; k < 2; k++) {
                            if (check_moment(k, slots[j], false, false)) {
                                assert(!(received[k] & (1u << j)));
                                received[k] |= (uint8_t)(1u << j);
                            }
                        }
                }
                assert(received[source] == native);
                if (!f || f == 12 || f == 13) {
                    assert(received[!source] == native);
                    yes++;
                } else {
                    /* f10 re-registered one of three independent polls.
                       It may not reuse the older occurrence. */
                    if (f == 10)
                        assert(!(received[!source] & 1));
                    else
                        assert(!received[!source]);
                    no++;
                }
                for (unsigned k = 0; k < 2; k++)
                    assert(!rigs[k].cache.me.marker && !rigs[k].retries);
            }
    }
    assert(yes == 6 && no == 24);
    test_controller[0] = test_controller[1] = 0;
    printf("Terrain: %u dual-witness handoffs, %u invalid/repeated/lifetime controls; never infer "
           "a missing third edge\n",
           yes, no);
}
