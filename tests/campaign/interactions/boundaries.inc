static void boundary_test(void) {
    unsigned groups = 0;
    for (unsigned n = 0; n < AREAS; n++) {
        const Area *a = &areas[n];
        for (unsigned i = 0; i < a->n_input; i++) {
            const InputRule *r = &sensors[a->input + i];
            if (!story_boundary(r) || boundary_key(a, i) != i
                || field_crossing(a, r) == FIRST_CROSSING)
                continue;
            unsigned last = i;
            while (last + 1 < a->n_input && story_boundary(&sensors[a->input + last + 1])
                   && boundary_key(a, last + 1) == i)
                last++;
            unsigned k = 0;
            while (k < CONTRACTS && contracts[k].area != n)
                k++;
            assert(k < CONTRACTS);
            for (unsigned lead = 0; lead < 2; lead++) {
                flight(contracts[k].id);
                if (contracts[k].group) {
                    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                    spin(6);
                }
                assert(admitted(0) && admitted(1));
                for (unsigned j = 0; j < 21; j++) {
                    assert(!enter_volume(lead, i, true));
                    assert(!enter_volume(!lead, last, false));
                    spin(1);
                }
                assert(rigs[lead].out.hit[i] == 1 && !rigs[!lead].out.hit[i]);
                if (story_occupancy(r)) {
                    /* Unlike the solid closures this is a non-solid,
                       nonrepeating visit. Each pilot actually crossed. */
                    assert(a->mst == 850 && r->event == 3003 && last == i);
                    unsigned visited[2] = {0};
                    rigs[lead].drops = 3;
                    for (unsigned j = 0; j < 16; j++) {
                        visited[lead] += enter_volume(lead, i, false);
                        visited[!lead] += enter_volume(!lead, last, j == 0);
                        spin(1);
                    }
                    for (unsigned j = 0; j < 2; j++)
                        assert(visited[j] == 1 && rigs[j].out.hit[i] == 3);
                    continue;
                }
                /* Don't count a pilot who crossed a solid threshold and then left. */
                for (unsigned j = 0; j < 7; j++) {
                    assert(!enter_volume(lead, i, false));
                    assert(!enter_volume(!lead, last, true));
                    spin(1);
                }
                assert(!rigs[lead].out.hit[i] && rigs[!lead].out.hit[i] == 1);
                rigs[lead].drops = 3;
                unsigned crossed[2] = {0, 0};
                for (unsigned j = 0; j < 16; j++) {
                    crossed[lead] += enter_volume(lead, i, true);
                    crossed[!lead] += enter_volume(!lead, last, true);
                    spin(1);
                }
                for (unsigned j = 0; j < 2; j++)
                    assert(crossed[j] == 1 && rigs[j].out.hit[i] == 3);
            }
            groups++;
        }
    }
    assert(groups == 33);
    for (unsigned lead = 0; lead < 2; lead++) {
        flight(7980); /* actual Tester arena failure, native callback 0 */
        assert(sensors[story_map(7980)->input].event == 2000);
        rigs[0].c.linked = rigs[1].c.linked = false;
        spin(5);
        for (unsigned j = 0; j < 9; j++) {
            assert(!enter_volume(lead, 0, true) && !enter_volume(!lead, 0, false));
            spin(1);
        }
        rigs[0].c.linked = rigs[1].c.linked = true;
        spin(4);
        rigs[!lead].c.down = true;
        spin(3);
        int live = 0, passenger = 0;
        for (unsigned j = 0; j < 14; j++) {
            live += enter_volume(lead, 0, true);
            passenger += enter_volume(!lead, 0, false);
            spin(1);
        }
        assert(live == 1 && passenger == 1 && rigs[!lead].c.down);
        StoryFrame forge = rigs[!lead].out;
        forge.hit[0] = 4;
        assert(!frame_valid(&forge));
        forge.hit[0] = 1;
        forge.level[0] |= 1;
        assert(!frame_valid(&forge));
    }
    puts("boundary: 32 solid entry rules / 36 volume checks, both orders, alternate routes, exit, "
         "loss, KO and no remote closing");
}
