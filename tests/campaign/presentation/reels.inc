/* Exercise the playback bridge with two synthetic services. */
static void reel_setup(Fixture *f, uint8_t code, bool sub) {
    const ReelSpec *spec = reel_spec(code);
    assert(spec && reel_id(code));
    uint32_t key = reel_id(code);
    unsigned group = code & REEL_BACK ? spec->end_group : spec->start_group;
    memset(f->screen, 0, sizeof f->screen);
    memset(f->cinema_manager, 0, sizeof f->cinema_manager);
    put64(f->screen, 0, IMAGE + 0x3b4b438);
    put64(f->screen, 8, IMAGE + REEL_TASKS);
    put32(f->screen, 0x40, 4);
    put32(f->screen, 0x44, 4);
    put8(f->screen, 0x168, 1);
    ptr(f->screen, 0xc0, f->movie_data);
    ptr(f->screen, 0xf8, f->movie_track);
    put64(f->cinema_manager, 0, IMAGE + 0x3b4a188);
    ptr(f->cinema_manager, sub ? 0x78 : 0x38, f->screen);
    ptr(f->cinema_manager, sub ? 0x80 : 0xf0, f->screen);
    ptr(f->cinema_manager, 0xe0, f->library);
    ptr(f->library, 8, f->library_head);
    put32(f->library_head, 0x18, 1);
    ptr(f->library_head, 0x20, f->directory_tae);
    ptr(f->directory_tae, 0x10, f->groups_tae);
    put32(f->groups_tae, 0, 144);
    ptr(f->groups_tae, 8, f->group_tae);
    put32(f->group_tae[group], 0, key - 1);
    put32(f->group_tae[group], 4, key);
    ptr(f->group_tae[group], 8, f->movie_tae);
    put32(f->movie_tae, 16, key);
    put32(f->movie_tae, 20, 0);
    ptr(f->movie_tae, 24, f->movie_track);
}

static void reel_end_state(Fixture *f) {
    put32(f->screen, 0x40, 1);
    put32(f->screen, 0x44, 1);
    put8(f->screen, 0x169, 1);
    put64(f->screen, 0xc0, 0);
}

static bool reel_gate(unsigned i, bool end) {
    select_rig(i);
    callback_clock = active->c.now;
    bool held = reel_defer(memory, IMAGE, (uintptr_t)active->screen, end, callback_clock);
    save_rig();
    return held;
}

static void reel_test(void) {
    reset();
    select_rig(0);
    unsigned intro = 0, result = 0;
    for (unsigned i = 1; i < 128; i++) {
        if (!reel_id(i))
            continue;
        assert(reel_number(reel_spec(i)->mission, !!(i & REEL_BACK)) == i);
        if (i & REEL_BACK)
            result++;
        else
            intro++;
        reel_setup(active, (uint8_t)i, false);
        uintptr_t item = (uintptr_t)active->screen;
        assert(reel_local(memory, IMAGE, item, (uint8_t)i, false));
        assert(!reel_local(memory, IMAGE, item, (uint8_t)i, true));
        for (unsigned j = 1; j < 128; j++)
            if (reel_id(j) != reel_id(i))
                assert(!reel_local(memory, IMAGE, item, (uint8_t)j, false));
        active->movie_tae[20] = 1;
        assert(!reel_local(memory, IMAGE, item, (uint8_t)i, false));
        active->movie_tae[20] = 0;
        for (unsigned k = 0; k < 8; k++) {
            const unsigned bad[] = {0, 8, 0x40, 0x44, 0x168, 0x169, 0x178, 0xf8};
            active->screen[bad[k]] ^= 1;
            assert(!reel_local(memory, IMAGE, item, (uint8_t)i, false));
            active->screen[bad[k]] ^= 1;
        }
        reel_end_state(active);
        assert(reel_local(memory, IMAGE, item, (uint8_t)i, true));
        ptr(active->screen, 0xa8, active->movie_tae);
        assert(!reel_local(memory, IMAGE, item, (uint8_t)i, true));
        reel_setup(active, (uint8_t)i, true);
        assert(reel_local(memory, IMAGE, item, (uint8_t)i, false) == !(i & REEL_BACK));
    }
    assert(intro == 57 && result == 9);
    assert(!reel_number(2010, false) && !reel_number(4200, false) && !reel_number(7970, true));
    assert(!reel_valid(&(ReelWire){2, 3, 1, 0, REEL_PLAY}));
    assert(!reel_valid(&(ReelWire){2, 65, 1, 2, 0}));
    assert(!reel_valid(&(ReelWire){2, 128, 1, 2, REEL_READY}));
    assert(!reel_valid(&(ReelWire){0, 65, 1, 2, REEL_PLAY}));
    assert(reel_stamp(&(HallWire){1, 2, 55, 2010, 1, HALL_AFTER, 0})
           != reel_stamp(&(HallWire){1, 3, 55, 2010, 1, HALL_AFTER, 0}));
    puts("57 briefing and 9 return keys, unrelated screens, worker, alias, identity, wire and "
         "generation vetoes.");
    for (unsigned first = 0; first < 2; first++) {
        unsigned slow = !first;
        order_setup();
        uint8_t code = reel_number(2020, false);
        for (unsigned i = 0; i < 2; i++) {
            assert(rigs[i].controls.reel.active && (uint8_t)rigs[i].controls.reel.active == code);
            reel_setup(&rigs[i], code, !!first);
        }
        for (unsigned j = 0; j < 33; j++) {
            assert(reel_gate(first, false));
            spin(1);
        }
        assert(!rigs[slow].controls.reel.ready && !rigs[slow].controls.waiting);
        rigs[slow].drops = 3;
        bool played[2] = {false, false};
        for (unsigned j = 0; j < 30; j++) {
            for (unsigned i = 0; i < 2; i++)
                if (!played[i])
                    played[i] = !reel_gate(i, false);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++)
            assert(played[i] && rigs[i].cache.me.reel.phase == REEL_PLAY);
        reel_end_state(&rigs[first]);
        for (unsigned j = 0; j < 30; j++) {
            assert(reel_gate(first, true));
            spin(1);
        }
        assert(rigs[first].cache.me.reel.phase == REEL_DONE && !rigs[slow].controls.reel.done);
        reel_end_state(&rigs[slow]);
        rigs[slow].drops = 2;
        for (unsigned j = 0; j < 20; j++) {
            reel_gate(0, true);
            reel_gate(1, true);
            spin(1);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(rigs[i].cache.me.reel.phase == REEL_BOTH && !reel_gate(i, true));
            assert(rigs[i].cache.me.order.stage == ORDER_REVIEW && !rigs[i].mail.queued);
            reel_setup(&rigs[i], code, false);
            assert(!reel_gate(i, false)); /* personal Repeat Briefing */
        }
    }
    order_setup();
    reel_setup(&rigs[0], reel_number(2020, false), false);
    assert(reel_gate(0, false));
    cycle(0, 0);
    cycle(CAMPAIGN_DECLINE, 0);
    assert(!reel_gate(0, false));
    assert(rigs[0].cache.post && rigs[0].cache.me.order.stage == ORDER_REVIEW);
    /* A click retained from a prior showing, even on this very same
       sortie, cannot end the new hold or cancel a different ballot. */
    order_setup();
    reel_setup(&rigs[0], reel_number(2020, false), false);
    assert(reel_gate(0, false));
    cycle(0, 0);
    select_rig(0);
    uint64_t local_wait = story_wait_ticket();
    assert(local_wait && local_wait == reel_wait());
    save_rig();
    rigs[0].c.wait_ticket = local_wait ^ 0x100;
    cycle(CAMPAIGN_END_WAIT, 0);
    assert(reel_gate(0, false));
    rigs[0].c.wait_ticket = local_wait;
    cycle(CAMPAIGN_END_WAIT, 0);
    assert(!reel_gate(0, false));
    cycle(CAMPAIGN_END_WAIT, 0);
    assert(rigs[0].cache.post && rigs[0].cache.me.order.stage == ORDER_REVIEW);
    order_setup();
    reel_setup(&rigs[0], reel_number(2020, false), false);
    rigs[0].mail.prepare_view = rigs[0].cache.post;
    cycle(0, 0);
    assert(!reel_gate(0, false));
    order_setup();
    reel_setup(&rigs[0], reel_number(2020, false), false);
    assert(reel_gate(0, false));
    spin(12);
    assert(!reel_gate(0, false)); /* callback vanished */
    order_setup();
    reel_setup(&rigs[0], reel_number(2020, false), false);
    unsigned held = 0;
    while (reel_gate(0, false)) {
        spin(1);
        held++;
        assert(held < 167);
    }
    assert(held > 145);
    order_setup();
    for (unsigned i = 0; i < 2; i++)
        reel_setup(&rigs[i], reel_number(2020, false), false);
    for (unsigned j = 0; j < 15; j++) {
        reel_gate(0, false);
        reel_gate(1, false);
        spin(1);
    }
    assert(rigs[0].cache.me.reel.phase == REEL_PLAY && rigs[1].cache.me.reel.phase == REEL_PLAY);
    reel_end_state(&rigs[0]);
    assert(reel_gate(0, true));
    /* An unobserved native cancellation on the other PC is not a
       completion receipt. It must not cost the finisher three minutes. */
    put64(rigs[1].cinema_manager, 0xf0, 0);
    for (unsigned j = 0; j < 12; j++) {
        reel_gate(0, true);
        spin(1);
    }
    for (unsigned i = 0; i < 2; i++) {
        assert(rigs[i].cache.me.reel.phase == REEL_PASS && !rigs[i].controls.reel.active);
    }
    puts("paired briefing, early skip, loss, no synthetic sortie, repeat, decline, cancellation, "
         "missing owner and omission.");
}

static void show_clock(unsigned j) {
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        uint64_t start = f->c.now - 230, remote = rigs[!i].c.now - 230;
        TcClock estimate = {0};
        tc_ask(&estimate, f->c.room, start);
        assert(tc_answer(&estimate, f->c.room, start, remote + 83 + j % 16, start + 180));
        f->c.showtime = tc_clock(&estimate, f->c.room, f->c.now, !i);
        assert(tc_time_ok(f->c.showtime, f->c.now));
    }
}

static void reel_radio_test(unsigned n) {
    unsigned losses = 0, dupes = 0, skew = 0, plain = 0, remo = 0;
    unsigned handoff = 0, untimed = 0, returns = 0;
    for (unsigned j = 0; j < n; j++) {
        unsigned early = j & 1;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 80201 * (j + 7);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 16302 + 4 * j + i, !i, clock_ms));
        }
        travel(4400, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2010, i);
        travel(2400, 0, 0);
        uint8_t code = reel_number(2010, true);
        bool sync = !(j % 4 == 3);
        if (sync) {
            show_clock(j);
            unsigned started[2] = {0};
            for (unsigned k = 1; k <= 110; k++) {
                for (unsigned i = 0; i < 2; i++)
                    if (!started[i] && !preplay_at(i, 10000020, rigs[i].c.now))
                        started[i] = k;
                travel(20, 0, 0);
            }
            assert(started[0] && started[1] && rigs[0].cache.me.show.scene >= 2);
            unsigned gap = 20u * (unsigned)abs((int)started[0] - (int)started[1]);
            if (gap > remo)
                remo = gap;
            for (unsigned i = 0; i < 2; i++)
                put32(rigs[i].movie_data, 0x150, 0);
            travel(1000, 0, 0);
            show_clock(j);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(rigs[i].cache.projection.owner.id == 2010 && rigs[i].controls.reel.active);
            reel_setup(&rigs[i], code, false);
            assert(!rigs[i].cache.me.film); /* CSRemo never played */
        }
        /* One decoder is already in the garage while the other still
           owns the original battlefield; the ticket must survive. */
        enter(&rigs[early], 9001, 10 + j);
        for (unsigned k = 0; k < 40 + j % 80; k++) {
            assert(reel_gate(early, false));
            travel(20, 0, 0);
        }
        enter(&rigs[!early], 9001, 80 + j);
        unsigned begins[2] = {0};
        for (unsigned k = 1; k <= 110; k++) {
            for (unsigned i = 0; i < 2; i++)
                if (!begins[i] && !reel_gate(i, false))
                    begins[i] = k;
            travel(20, 0, 0);
        }
        assert(begins[0] && begins[1]);
        unsigned diff = 20u * (unsigned)abs((int)begins[0] - (int)begins[1]);
        if (sync) {
            assert(rigs[0].cache.me.show.reel >= 2);
            if (diff > skew)
                skew = diff;
        } else if (diff > plain)
            plain = diff;
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].cache.me.reel.phase == REEL_PLAY);
        reel_end_state(&rigs[early]);
        for (unsigned k = 0; k < 110; k++) {
            assert(reel_gate(early, true));
            travel(20, 0, 0);
        }
        if (sync)
            show_clock(j);
        reel_end_state(&rigs[!early]);
        unsigned left[2] = {0};
        for (unsigned k = 1; k <= 115; k++) {
            for (unsigned i = 0; i < 2; i++)
                if (!left[i] && !reel_gate(i, true))
                    left[i] = k;
            travel(20, 0, 0);
        }
        unsigned gap = (unsigned)abs((int)left[0] - (int)left[1]) * 20u;
        if (sync) {
            assert(rigs[0].cache.me.show.reel >= 2);
            if (gap > handoff)
                handoff = gap;
            returns++;
        } else if (gap > untimed)
            untimed = gap;
        for (unsigned i = 0; i < 2; i++) {
            assert(left[i] && rigs[i].controls.reel.left == rigs[i].cache.projection.token);
            assert(!reel_gate(i, true) && rigs[i].cache.me.reel.phase == REEL_BOTH);
            assert(!rigs[i].launches && !rigs[i].retries && !rigs[i].skips);
        }
        losses += line.drop;
        dupes += line.duplicate;
    }
    assert(skew <= 40 && remo <= 40 && handoff <= 40);
    printf(
        "%u timed video handoffs, peak %u ms; no clock %u ms. Actual retire callback required.\n",
        returns, handoff, untimed);
    printf("%u return pairs, %u losses, %u duplicates; peak skew: movie %u, scene %u, no sample %u "
           "ms.\n",
           n, losses, dupes, skew, remo, plain);
}
