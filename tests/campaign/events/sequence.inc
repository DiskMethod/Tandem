static unsigned film_observation(unsigned side, unsigned index, bool first, bool positive) {
    select_rig(side);
    callback_clock = active->c.now;
    const Area *a = story_map(active->c.mission);
    assert(story_rule(a, index)->kind == FILM_END && bridge.active);
    registering = first;
    unsigned result = run_probe(a, index, positive);
    registering = false;
    save_rig();
    return result;
}

static void sequence_test(void) {
    unsigned ends = 0, openings = 0, results = 0;
    for (unsigned area = 0; area < AREAS; area++) {
        const Area *a = &areas[area];
        const SequenceArea *seq = sequence_area(a);
        assert(seq && seq->script == 10000000u + a->mst * 1000u && seq->count <= 4);
        const Contract *x = NULL;
        for (unsigned k = 0; k < CONTRACTS; k++)
            if (contracts[k].area == area) {
                x = &contracts[k];
                break;
            }
        assert(x);
        flight(x->id);
        cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
        spin(4);
        assert(admitted(0) && admitted(1));
        for (unsigned i = 0; i < a->n_input + seq->count; i++) {
            const InputRule *r = story_rule(a, i);
            if (r->kind != FILM_END)
                continue;
            assert(rule_index(a, r) == (int)i);
            if (r->witness == 8)
                openings++;
            if (r->witness == 13)
                results++;
            InputRule wrong = *r;
            wrong.slot = 255;
            assert(rule_index(a, &wrong) == -1);
            unsigned first = ends++ & 1, second = first ^ 1;
            assert(!film_observation(first, i, true, true));
            assert(!film_observation(second, i, true, false));
            spin(4);
            assert(!film_observation(first, i, false, true));
            assert(!film_observation(second, i, false, false));
            rigs[second].drops = 2;
            assert(!film_observation(second, i, false, true));
            spin(5);
            assert(film_observation(first, i, false, true));
            assert(film_observation(second, i, false, true));
            assert(!film_observation(second, i, false, false));
            /* A later performance can't spend the first one's receipt. */
            assert(!film_observation(second, i, true, true));
            spin(3);
            assert(!film_observation(second, i, false, true));
            assert(!film_observation(first, i, true, false));
            spin(2);
            assert(!film_observation(second, i, false, true));
            assert(!film_observation(first, i, false, true));
            spin(4);
            assert(film_observation(second, i, false, true));
            assert(film_observation(first, i, false, true));
            StoryFrame f = rigs[second].out;
            assert(film_ended(&f, i, 2) && film_ended(&f, i, 1) && !film_ended(&f, i, 3));
            f.cycles[i] = 4;
            assert(!frame_valid(&f));
            f.cycles[i] = 3;
            f.level[i / 64] |= UINT64_C(1) << (i % 64);
            assert(!frame_valid(&f));
        }
        assert(!story_rule(a, a->n_input + seq->count));
    }
    assert(ends == 90 && openings == 43 && results == 26);
    flight(2010);
    assert(!input(0, FILM_END, true));
    spin(4);
    cycle(CAMPAIGN_DECLINE, 0);
    assert(!input(0, FILM_END, false) && input(0, FILM_END, true));
    flight(2010);
    assert(!input(0, FILM_END, true));
    spin(1);
    select_rig(0);
    uint64_t exact = story_wait_ticket();
    assert(exact);
    save_rig();
    rigs[0].c.wait_ticket = exact ^ 1;
    cycle(CAMPAIGN_END_WAIT, 0);
    assert(!input(0, FILM_END, true));
    rigs[0].c.wait_ticket = exact;
    cycle(CAMPAIGN_END_WAIT, 0);
    assert(input(0, FILM_END, true));
    flight(2010);
    assert(!input(0, FILM_END, true));
    spin(55);
    assert(input(0, FILM_END, true));
    puts("Sequence: 21 local waits + 43 common openings + 26 results; repeats, lost packets, wrong "
         "slot, decline, timeout");
}
