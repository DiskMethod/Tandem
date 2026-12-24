/* Separate arrival windows for two pilots crossing the same entrance.
   Positions are synthetic, local only, in independently rebased cells.
   The moving pilots clear the entrance in ~267 and ~584 ms, 2.36 s
   apart. A short retreat and re-entry are separate approaches. */
static void strip_test(void) {
    unsigned cases = 0;
    for (unsigned n = 0; n < N_PASSAGES; n++) {
        const GateStrip *p = &gate_strips[n];
        unsigned k = 0;
        while (k < CONTRACTS && areas[contracts[k].area].mst != p->mst)
            k++;
        assert(k < CONTRACTS);
        const Area *a = areas + contracts[k].area;
        if (field_crossing(a, story_rule(a, p->slot)) == FIRST_CROSSING)
            continue;
        for (unsigned leader = 0; leader < 2; leader++)
            for (unsigned route = 0; route < 6; route++) {
                flight(contracts[k].id);
                if (contracts[k].group) {
                    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                    spin(6);
                }
                assert(admitted(0) && admitted(1));
                unsigned done[2] = {0};
                for (int t = 0; t < 248; t++) {
                    if (t == 148)
                        rigs[!leader].drops = 3;
                    for (unsigned side = 0; side < 2; side++) {
                        Fixture *f = &rigs[side];
                        int duration = side == leader ? 16 : 35;
                        int start = side == leader ? 9 : 148;
                        double q = (double)(t - start) / duration;
                        if (side == leader) {
                            if (route == 1 && q >= .375)
                                q = .75 - q; /* back out */
                            if (route == 2 && q >= 2)
                                q = 4 - q; /* return */
                            if (route == 3 && q > 1.7)
                                q = -4; /* discontinue */
                            if (route == 4 && q > 2 && q < 4)
                                continue; /* stopped polling */
                            if (route == 5)
                                q = -q; /* opposite normal */
                        } else if (route == 5)
                            q = -q;
                        double meters = (q > 2.5 ? 2.5 : q < -2.5 ? -2.5 : q) * p->depth;
                        f->c.center[0] = side ? 870.f : -1300.f;
                        f->state.xyz1000[0] =
                            (int32_t)lround(1000. * f->c.center[0] + meters * p->nx);
                        f->state.xyz1000[2] = (int32_t)lround(meters * p->nz);
                        bool hit = route == 5 ? q <= 0 && q > -1 : q >= 0 && q < 1;
                        if (!done[side] && enter_volume(side, p->slot, hit)) {
                            assert(t >= 148 && (route == 0 || route == 5));
                            done[side]++;
                        }
                    }
                    clock_ms += 17;
                    step(0, 0);
                    step(1, 0);
                }
                unsigned want = route == 0 || route == 5;
                assert(done[0] == want && done[1] == want);
                cases++;
            }
    }
    printf("Narrow crossings: %u traces, both orders, separated visits, reverse normal, retreats, "
           "discontinuity and lost polls.\n",
           cases);
}
