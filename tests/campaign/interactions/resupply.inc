/* Full f56 to command receipts on local AC6-shaped geometry. No station
   is represented by a peer pointer, a stock count or a synthetic key. */
static void stations_ready(unsigned script) {
    flight(script == 564 ? 3011 : 4010);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.synced = true;
        f->c.guest = &f->guest;
        talk_owner(f, script, false);
        put8(f->button_row, 0x30, 6);
    }
    spin(4);
}

static bool station_call(unsigned side, bool press) {
    select_rig(side);
    bool result = talk_query(56, press);
    save_rig();
    return result;
}

static void station_tick(void) {
    clock_ms += 17;
    step(0, 0);
    step(1, 0);
}

static void station_idle(unsigned n) {
    for (unsigned i = 0; i < n; i++) {
        for (unsigned k = 0; k < 2; k++) {
            bool ok = station_call(k, false);
            if (ok)
                fprintf(stderr, "Unprompted station activation: side=%u step=%u/%u words=%u:%u\n",
                        k, i, n, rigs[0].out.supply, rigs[1].out.supply);
            assert(!ok);
        }
        station_tick();
    }
}

static void test_resupply_needs_one_use_per_living_pilot(void) {
    assert(supply_mask(story_map(4010)) == 7 && supply_mask(story_map(3043)) == 3);
    unsigned cases = 0, max_gap = 0;
    const unsigned scripts[] = {560, 561, 562, 564};
    const unsigned pauses[] = {0, 1, 160, 1400};
    for (unsigned n = 0; n < 4; n++)
        for (unsigned first = 0; first < 2; first++)
            for (unsigned loss = 0; loss < 3; loss++)
                for (unsigned wait = 0; wait < 4; wait++) {
                    unsigned index = n == 3 ? 0 : n, shift = 2 * index;
                    stations_ready(scripts[n]);
                    select_rig(first);
                    StoryFrame wrong = story.me;
                    wrong.supply = 64;
                    assert(!frame_valid(&wrong));
                    if (n == 3) {
                        wrong.supply = 4;
                        assert(!frame_valid(&wrong));
                    }
                    assert(!story_supply_present(&active->c, index + 1));
                    save_rig();
                    /* There is never a selected row on either side. AC6's original,
                       scoped f56 answer is the only source of an interaction. */
                    for (unsigned k = 0; k < 2; k++)
                        put8(rigs[k].button_row, 0x30, 0);
                    station_idle(5);
                    assert(!rigs[first].out.supply && !rigs[!first].out.supply);
                    assert(!station_call(first, true));
                    if (pauses[wait]) {
                        station_tick();
                        for (unsigned i = 0; i < pauses[wait]; i++) {
                            /* Repeated clicks and a stopped native poll while
                               waiting do not mint a partner's vote or erase ours. */
                            if (i < 50 || i + 4 >= pauses[wait])
                                assert(!station_call(first, i % 4 == 0));
                            assert(!station_call(!first, false));
                            station_tick();
                        }
                        assert(rigs[first].out.supply == (1u << shift) && !rigs[!first].out.supply);
                    }
                    rigs[first].drops = loss;
                    rigs[!first].drops = loss;
                    assert(!station_call(!first, true));
                    station_tick();
                    unsigned accepted[2] = {0}, at[2] = {0};
                    for (unsigned j = 1; j <= 80; j++) {
                        for (unsigned k = 0; k < 2; k++)
                            if (station_call(k, false)) {
                                at[k] = j;
                                accepted[k]++;
                            }
                        station_tick();
                    }
                    assert(accepted[0] == 1 && accepted[1] == 1);
                    unsigned gap = (unsigned)abs((int)at[0] - (int)at[1]);
                    if (gap > max_gap)
                        max_gap = gap;
                    for (unsigned k = 0; k < 2; k++) {
                        assert(rigs[k].out.supply == (3u << shift));
                        select_rig(k);
                        assert(story_supply_present(&active->c, index + 1));
                        talk_step(239, 0);
                        talk_step(215, (index + 1) % 3);
                        talk_step(239, 0);
                        assert(station[index].finished != story.input.token);
                        talk_step(215, index);
                        talk_step(239, 0);
                        save_rig();
                    }
                    spin(3);
                    for (unsigned k = 0; k < 2; k++) {
                        select_rig(k);
                        assert(story_supply_used(&active->c) == index + 1
                               && !story_supply_used(&active->c));
                        assert(!talk_query(56, true) && !talk_query(56, false));
                        save_rig();
                    }
                    cases++;
                }
    stations_ready(562);
    put32(rigs[1].device, 0x20, 840910);
    station_idle(8);
    assert(!station_call(1, true) && !station_call(0, true));
    station_idle(8);
    assert(!rigs[1].out.supply && rigs[0].out.supply == 16);
    put32(rigs[1].device, 0x20, 840900);
    talk_owner(&rigs[1], 561, false);
    assert(!station_call(1, true));
    station_idle(12);
    assert(rigs[0].out.supply == 16 && rigs[1].out.supply == 4);
    put64(rigs[0].objects, 8, 0);
    select_rig(0);
    assert(!story_supply_present(&active->c, 3));
    save_rig();
    ++rigs[0].c.epoch;
    spin(4);
    select_rig(1);
    assert(!story_supply_used(&active->c));
    for (unsigned down = 0; down < 2; down++) {
        stations_ready(564);
        rigs[down].c.down = true;
        station_idle(16);
        assert(station_call(!down, true) && !station_call(down, true));
        station_tick();
        assert(!station_call(!down, true));
        stations_ready(564);
        assert(!station_call(down, true));
        station_idle(10);
        rigs[down].c.down = true;
        station_idle(10);
        assert(!rigs[down].out.supply && station_call(!down, true));
    }
    printf("Resupply: %u paired openings; max skew %u ms, separate taps, lost selection, late and "
           "duplicate presses, different stations, solo survivor, epoch and 215->239 receipts.\n",
           cases, max_gap * 17);
}
