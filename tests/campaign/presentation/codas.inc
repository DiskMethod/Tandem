/* Defeats and their later scripted markers are distinct. Both actors
   must have reached and consumed the *same* real zero-AP gate first. */
static void coda_tests(void) {
    unsigned trials = 0, expected = 0, refused = 0;
    for (unsigned h = 0; h < CONTRACTS; h++) {
        const Area *a = areas + contracts[h].area;
        const MomentSpan *span = moment_span(a);
        for (unsigned i = 1; i < span->count; i++) {
            const MomentRule *r = moments + span->first + i;
            if (r->lead != MOMENT_CODA)
                continue;
            assert(r->kind == MOMENT_EFFECT && r->slot < CODA_TRACKS);
            MomentWire example = {0};
            unsigned track = r->slot;
            example.ending[track] = 97;
            assert(!moment_valid(a, &example, true)); /* no dangling label */
            moment_offer(&example, i, 1, false);
            moment_publish(&example, i, true);
            assert(!moment_valid(a, &example, true)); /* no zero AP witness */
            moment_offer(&example, i - 1, 1, true);
            assert(moment_valid(a, &example, true) && !moment_valid(a, &example, false));
            moment_offer(&example, i, 2, false);
            moment_publish(&example, i, true);
            assert(!moment_valid(a, &example, true)); /* no ordinal reuse */
            unsigned id = contracts[h].id;
            for (unsigned fault = 0; fault < 13; fault++) {
                test_ending[0] = test_ending[1] = 97;
                if (fault == 1)
                    test_ending[1] = 0;
                if (fault == 2)
                    test_ending[0] = 0;
                if (fault == 3)
                    test_ending[1] = 98;
                if (fault == 4)
                    test_ending[0] = test_ending[1] = 65536 + 97;
                moment_live(id);
                if (fault != 5) {
                    assert(!check_moment(0, i - 1, true, true));
                    assert(!check_moment(1, i - 1, true, true));
                    spin(2);
                    assert(check_moment(0, i - 1, false, true));
                    assert(check_moment(1, i - 1, false, true));
                }
                if (fault == 6)
                    rigs[1].mail.moments.sites[i - 1].event++;
                if (fault == 7)
                    rigs[0].mail.moments.sites[i - 1].consumed |= MOMENT_LOCAL;
                if (fault == 8)
                    test_ending[0] = test_ending[1] = 98; /* same new pair, wrong original */
                if (fault == 9)
                    spin(38);
                if (fault == 10)
                    assert(!check_moment(1, i, true, false));
                unsigned source = fault == 11;
                if (fault == 12)
                    rigs[1].drops = 1;
                assert(!check_moment(source, i, true, true));
                assert(!check_moment(!source, i, true, false));
                bool delivered[2] = {0};
                for (unsigned t = 0; t < 9; t++) {
                    cycle(0, 0);
                    for (unsigned side = 0; side < 2; side++) {
                        if (check_moment(side, i, false, false)) {
                            assert(!delivered[side]);
                            delivered[side] = true;
                        }
                    }
                }
                assert(delivered[source]); /* never swallow the native local signal */
                if (!fault || fault == 12) {
                    assert(delivered[1]
                           && (rigs[1].mail.moments.sites[i].consumed & 255)
                                  == (1 | MOMENT_REPAIR));
                    ++expected;
                } else {
                    assert(!delivered[!source]);
                    ++refused;
                }
                ++trials;
            }
        }
    }
    test_ending[0] = test_ending[1] = 0;
    assert(trials == 247 && expected == 38 && refused == 209);
    puts("D6 post-AP: 19 two-stage script tails, 38 one-frame recoveries, 209 invalid or unmatched "
         "controls.");
}

/* A positive AP wait can be paired several seconds BEFORE terminal
   readback. Pinning a drain must never promote it to a terminal. */
static void coda_interval_tests(void) {
    unsigned releases = 0, refusals = 0;
    for (unsigned h = 0; h < CONTRACTS; h++) {
        const MomentSpan *s = moment_spans + contracts[h].area;
        for (unsigned i = 1; i < s->count; i++) {
            const MomentRule *r = moments + s->first + i;
            if (r->lead != MOMENT_CODA)
                continue;
            for (unsigned fault = 0; fault < 11; fault++) {
                test_dry[0] = test_dry[1] = 123;
                test_ending[0] = test_ending[1] = 0;
                if (fault == 1)
                    test_dry[0] = 0;
                if (fault == 2)
                    test_dry[1] = 0;
                moment_live(contracts[h].id);
                for (unsigned k = 0; k < 2; k++)
                    assert(!check_moment(k, i - 1, true, true));
                spin(2);
                for (unsigned k = 0; k < 2; k++) {
                    assert(check_moment(k, i - 1, false, true));
                    assert(!check_moment(k, i, true, false));
                }
                if (fault == 3)
                    test_dry[0] = 124;
                if (fault == 4)
                    test_dry[1] = 0;
                if (fault == 5)
                    rigs[1].c.synced = false;
                spin(1);
                test_dry[0] = test_dry[1] = 123;
                rigs[1].c.synced = true;
                for (unsigned t = 0; t < (fault == 6 ? 161u : 101u); t++) {
                    cycle(0, 0);
                    for (unsigned k = 0; k < 2; k++)
                        assert(!check_moment(k, i, false, false));
                }
                test_ending[0] = fault == 7 ? 0 : 123;
                test_ending[1] = fault == 8 ? 0 : 123;
                if (fault == 9)
                    test_ending[1] = 124;
                if (fault == 10)
                    rigs[1].mail.moments.sites[i].event++;
                assert(!check_moment(0, i, false, true));
                bool sent = false, seen = false;
                for (unsigned j = 0; j < 9; j++) {
                    cycle(0, 0);
                    if (check_moment(0, i, false, false)) {
                        assert(!sent);
                        sent = true;
                    }
                    if (check_moment(1, i, false, false)) {
                        assert(!seen);
                        seen = true;
                    }
                }
                assert(sent && seen == !fault);
                if (seen)
                    ++releases;
                else
                    ++refusals;
            }
        }
    }
    test_dry[0] = test_dry[1] = test_ending[0] = test_ending[1] = 0;
    assert(releases == 19 && refusals == 190);
    puts("Delayed boss handoff: 19 late receipts, 190 invalidated, missing or mismatched "
         "conditions rejected.");
}
