/* Drive the complete two-peer story coordinator and its real callback
   predicate with artificial scene steps. FINISH clears active
   before FINISH_WAIT drains. */
static bool local_end(unsigned i, bool skip) {
    select_rig(i);
    callback_clock = active->c.now;
    put32(active->item, 0x40, 4);
    put32(active->item, 0x44, 4);
    put32(active->item, 0x120, 1);
    put32(active->item, 0xbc, skip ? 2 : 0);
    put32(active->movie_data, 0x150, skip ? 0x1003 : 1);
    bool held =
        cine_defer_finish(memory, IMAGE, &projector, (uintptr_t)active->item, callback_clock);
    if (!held) {
        put32(active->item, 0x120, 0);
        put32(active->movie_data, 0x150, 0);
    }
    save_rig();
    return held;
}

static void scene_radio_test(unsigned n) {
    unsigned miss = 0, duplicate = 0, released = 0, peak[2] = {0}, wakes = 0, pauses = 0, loose = 0;
    unsigned slips = 0, under40 = 0, drift = 0;
    for (unsigned j = 0; j < n; j++) {
        unsigned early = j & 1;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 780009 * (j + 13);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 55993 + 2 * j + i, !i, clock_ms));
        }
        travel(4300, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2010, i);
        travel(2400, 0, 0);
        assert(admitted(0) && admitted(1));
        unsigned pre_pause[2] = {rigs[0].pauses, rigs[1].pauses};
        unsigned begin[2] = {0}, exit[2] = {0}, requested[2] = {0};
        bool sync = (j % 5) != 0;
        unsigned delay = 50 + (j * 71 % 144);
        if (sync)
            show_clock(j);
        for (unsigned k = 1; k < 530; k++) {
            if (sync && k % 55 == 0)
                show_clock(j);
            for (unsigned i = 0; i < 2; i++) {
                if (!begin[i]) {
                    if (!preplay_at(i, 10000020, rigs[i].c.now))
                        begin[i] = k;
                } else if (!exit[i] && k >= begin[i] + (i == early ? 1 + j % 6 : delay)) {
                    if (!requested[i])
                        requested[i] = k;
                    if (!local_end(i, i == early))
                        exit[i] = k;
                }
            }
            if (exit[early] && !requested[!early] && !rigs[early].controls.waiting)
                loose++;
            if (exit[0] && exit[1])
                break;
            travel(20, 0, 0);
        }
        if (!exit[0] || !exit[1]) {
            fprintf(stderr, "scene %u: begin=%u,%u asked=%u,%u out=%u,%u phases=%u,%u\n", j,
                    begin[0], begin[1], requested[0], requested[1], exit[0], exit[1],
                    rigs[0].cache.me.cue.phase, rigs[1].cache.me.cue.phase);
            assert(0);
        }
        travel(1200, 0, 0);
        if (exit[early] < requested[!early])
            released++;
        unsigned gap = 20u * (unsigned)abs((int)exit[0] - (int)exit[1]);
        if (gap > peak[sync])
            peak[sync] = gap;
        if (sync) {
            slips++;
            under40 += gap <= 40;
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(!rigs[i].launches && !rigs[i].retries && !rigs[i].skips);
            pauses += rigs[i].pauses - pre_pause[i];
            if (!rigs[i].controls.tail.passed || rigs[i].controls.tail.abandon
                || rigs[i].cache.me.cue.phase != CINE_DONE || rigs[i].pauses > pre_pause[i]) {
                if (drift++ < 16)
                    fprintf(stderr,
                            "scene mismatch j%u i%u start%u,%u requested%u,%u release%u,%u "
                            "states%u/%u arm%llu reach%llu veto%llu pass%llu pauses%u\n",
                            j, i, begin[0], begin[1], requested[0], requested[1], exit[0], exit[1],
                            rigs[0].cache.me.cue.phase, rigs[1].cache.me.cue.phase,
                            (unsigned long long)rigs[i].controls.tail.armed,
                            (unsigned long long)rigs[i].controls.tail.reached,
                            (unsigned long long)rigs[i].controls.tail.abandon,
                            (unsigned long long)rigs[i].controls.tail.passed,
                            rigs[i].pauses - pre_pause[i]);
            }
            if (!rigs[i].controls.waiting && admitted(i))
                wakes++;
        }
        miss += line.drop;
        duplicate += line.duplicate;
    }
    printf("Scene handoff: tests=%u early=%u free_ticks=%u pause_calls=%u readmitted=%u timed=%u "
           "within40=%u max_ms=%u plain_max_ms=%u losses=%u duplicates=%u\n",
           n, released, loose, pauses, wakes, slips, under40, peak[1], peak[0], miss, duplicate);
    printf("Mismatches in recorded receipts: %u\n", drift);
    fflush(stdout);
    assert(wakes == 2 * n);
    assert(!released && !loose && !pauses && !drift);
}

static void scene_guard_test(void) {
    for (unsigned i = 0; i < 2; i++)
        for (unsigned fault = 0; fault < 6; fault++) {
            flight(2010);
            bool begin[2] = {0};
            for (unsigned j = 0; j < 12; j++) {
                for (unsigned who = 0; who < 2; who++)
                    if (!begin[who])
                        begin[who] = !preplay(who, 10000020);
                spin(1);
            }
            assert(begin[0] && begin[1] && local_end(i, true));
            spin(2);
            select_rig(i);
            uint64_t ticket = story_wait_ticket();
            assert(ticket && ticket == handoff_wait() && !story.cinema.held && !control.waiting);
            save_rig();
            rigs[i].c.wait_ticket = ticket ^ 1;
            cycle(i ? 0 : CAMPAIGN_END_WAIT, i ? CAMPAIGN_END_WAIT : 0);
            assert(local_end(i, true));
            switch (fault) {
                case 0:
                    rigs[i].c.wait_ticket = ticket;
                    cycle(i ? 0 : CAMPAIGN_END_WAIT, i ? CAMPAIGN_END_WAIT : 0);
                    break;
                case 1:
                    rigs[i].c.linked = false;
                    step(i, 0);
                    break;
                case 2:
                    put32(rigs[i].item, 0xb8, 10000021);
                    break;
                case 3:
                    rigs[i].c.now += 1200;
                    break;
                case 4:
                    put32(rigs[i].session, 8, 1);
                    break;
                case 5:
                    put64(rigs[i].slide, 0, 0);
                    break;
            }
            assert(!local_end(i, true) && !rigs[i].skips && !rigs[i].controls.tail.passed);
        }
    /* A reused item address and repeated id can be a new showing even
       inside the old 2500 ms reuse heuristic, after a proven end. */
    flight(2010);
    for (unsigned pass = 0; pass < 3; pass++) {
        bool go[2] = {0}, done[2] = {0};
        for (unsigned k = 0; k < 12; k++) {
            for (unsigned i = 0; i < 2; i++)
                if (!go[i])
                    go[i] = !preplay(i, 10000020);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++)
            assert(go[i] && rigs[i].cache.me.cue.seq == pass + 1);
        for (unsigned k = 0; k < 5; k++) {
            for (unsigned i = 0; i < 2; i++)
                if (!done[i])
                    done[i] = !local_end(i, false);
            spin(1);
        }
        assert(done[0] && done[1]);
    }
    puts("Scene end controls: 12 opt-out, stale, replacement, expiry or link controls; three rapid "
         "same-ID cycles.");
}
