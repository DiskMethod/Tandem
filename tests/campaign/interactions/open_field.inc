/* One flight over the wall starts the shared fight. Only the wall
   marker requires the other living AC; a 21 s separation is deliberate.
   Preserve the two original native phases without a hold banner. */
static void open_field_test(void) {
    unsigned schedules = 0;
    for (unsigned first = 0; first < 2; first++)
        for (unsigned loss = 0; loss < 3; loss++)
            for (unsigned finish = 0; finish < 4; finish++) {
                flight(3011);
                const Area *a = story_map(3011);
                unsigned sensor[3] = {3, 66, 4}, seen[2] = {0};
                for (unsigned k = 0; k < 3; k++) {
                    const InputRule *r = story_rule(a, sensor[k]);
                    assert(r && r->object == 2801
                           && field_crossing(a, r) == (k < 2 ? FIRST_CROSSING : LAST_CROSSING));
                }
                rigs[first].drops = loss;
                unsigned gap = finish == 0 ? 1250 : 105;
                for (unsigned n = 0; n < gap + 80; n++) {
                    if (n == gap) {
                        rigs[!first].drops = loss;
                        if (finish == 1)
                            rigs[!first].c.down = true;
                    }
                    bool retreat = finish == 2;
                    for (unsigned side = 0; side < 2; side++) {
                        int elapsed = (int)n - (side == first ? 8 : (int)gap);
                        double ratio = fmax(-1., fmin(2., elapsed / 16.));
                        if (retreat && side == first && n >= 45)
                            ratio = fmax(-1., 2. - (n - 45) / 16.);
                        if (finish == 3 && side != first)
                            ratio = -1.;
                        rigs[side].state.xyz1000[2] = (int32_t)lround(19550. * ratio);
                        bool inside = ratio >= 0 && ratio < 1;
                        for (unsigned j = 0; j < 3; j++) {
                            if (seen[side] & (1u << j))
                                continue;
                            if (!enter_volume(side, sensor[j], inside))
                                continue;
                            assert(n >= 8);
                            if (j == 2)
                                assert(n >= gap && finish <= 1);
                            seen[side] |= 1u << j;
                        }
                    }
                    clock_ms += 17;
                    step(0, 0);
                    step(1, 0);
                    for (unsigned k = 0; k < 2; k++) {
                        assert(!strstr(rigs[k].cache.status, "entrance"));
                        if (n == 85)
                            assert(seen[k] == 3); /* combat on, barrier still open */
                    }
                }
                for (unsigned k = 0; k < 2; k++)
                    assert(seen[k] == (finish < 2 ? 7u : 3u));
                schedules++;
            }
    printf("Open field: %u schedules, first crossing starts both encounters, no early wall, "
           "return, KO and no entrance banner.\n",
           schedules);
}
