static void catalog_test(void) {
    reset();
    select_rig(0);
    unsigned total = 0, cp = 0, cuts = 0, gates = 0, personal = 0;
    for (unsigned i = 0; i < CONTRACTS; i++) {
        const Contract *x = &contracts[i];
        assert(contract(x->id) == x && bit_for(x->id) == (UINT64_C(1) << i));
        assert(x->area < AREAS && x->chapter >= 1 && x->chapter <= 5 && x->alt <= 1);
        if (x->group)
            assert(group_mask(x) & bit_for(x->id));
    }
    for (unsigned n = 0; n < AREAS; n++) {
        const Area *a = &areas[n];
        assert(a->n_input <= MAX_INPUTS && a->n_flag <= 128 && map_key(a, key(a)));
        for (unsigned i = 0; i < a->n_marker; i++) {
            uint16_t id = markers[a->marker + i].id;
            assert(story_marker(a, id));
            cp++;
        }
        bridge.active = 0x100 + n + 1;
        bridge.expires = clock_ms + 1000;
        uint16_t mission = 0;
        for (unsigned j = 0; j < CONTRACTS; j++)
            if (contracts[j].area == n) {
                mission = contracts[j].id;
                break;
            }
        bridge.mechanic = (bridge.active << 16) | mission;
        for (unsigned i = 0; i < a->n_input; i++) {
            const InputRule *r = &sensors[a->input + i];
            assert(rule_index(a, r) == (int)i);
            bool film = r->kind == FILM_END;
            bridge.raised[i] = bridge.permit[i] = bridge.used[i] = 0;
            if (story_encounter(r->kind)) {
                assert(run_probe(a, i, true));
                if (phase_member(r) || !td_permits(td_encounter(mission), a->mst, i))
                    assert((bridge.positive[i] >> 8) != bridge.active);
                else
                    assert((bridge.positive[i] >> 8) == bridge.active);
                total++;
                continue;
            }
            assert(!run_probe(a, i, false));
            if (story_phrase(r)) {
                assert(phrase_rule(a, r->event));
                bridge.permit[i] = bridge.active;
                assert(run_probe(a, i, true) && !run_probe(a, i, false) && !bridge.raised[i]);
                bridge.permit[i] = 0;
                total++;
                continue;
            }
            if (story_boundary(r)) {
                unsigned k = boundary_key(a, i);
                assert(!run_probe(a, i, true) && bridge.raised[i] == bridge.active);
                bridge.permit[k] = bridge.active;
                bridge.used[k] = 0;
                bridge.cross_before[k] = clock_ms + 220;
                bool joint = !story_occupancy(r) && field_crossing(a, r) != FIRST_CROSSING;
                if (joint)
                    assert(!run_probe(a, i, false)); /* physical wall stays joint */
                assert(run_probe(a, i, joint) && bridge.used[k] == bridge.active);
                assert(!run_probe(a, i, true));
                gates++;
                total++;
                continue;
            }
            if (film) {
                assert(!run_probe(a, i, true));
                uint64_t shown = bridge.cycle[i];
                assert((shown >> 8) == bridge.active && bridge.positive[i] == shown);
                bridge.passed[i] = shown;
                assert(!run_probe(a, i, false));
                assert(run_probe(a, i, true) && bridge.used[i] == shown);
                cuts++;
                total++;
                continue;
            }
            assert(run_probe(a, i, true) == !(story_travel(r) || story_unlock(r)));
            assert(bridge.raised[i] == bridge.active);
            if (personal_exposure(a, i)) {
                assert(r->kind == REGION && !r->witness);
                bridge.permit[i] = bridge.level[i] = bridge.active;
                assert(!run_probe(a, i, false) && run_probe(a, i, true) && !bridge.used[i]);
                bridge.permit[i] = bridge.level[i] = 0;
                personal++;
                total++;
                continue;
            }
            if (story_travel(r) || story_unlock(r))
                bridge.cross_before[i] = clock_ms + 175;
            bridge.permit[i] = bridge.active;
            assert(run_probe(a, i, false));
            assert(bridge.used[i] == bridge.active);
            assert(!run_probe(a, i, false));
            total++;
        }
    }
    assert(total == 1958 && cuts == 21 && cp == 54 && gates == 39 && personal == 106);
    printf("catalog: %u probes incl %u cutscene gates, %u markers\n", total, cuts, cp);
}
