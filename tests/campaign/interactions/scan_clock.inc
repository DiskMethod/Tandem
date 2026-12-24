/* A 510/515 actor can need several seconds of stock holds. Pause is
   neither a second press nor evidence that the operator went away. */
static uint64_t clock_scan_bind(unsigned viewer, bool down, unsigned script) {
    flight(5100);
    read_owners();
    Fixture *f = rigs + viewer;
    bind_wing(f);
    talk_owner(f, script, true);
    put32(f->target, 0x8c, 3100);
    put32(f->target, 0x380, story_map_base(story_map(5100)) + 257);
    for (unsigned z = 0; z < 10; z++)
        put16(f->label, 2 * z, "c3100_0015"[z]);
    f->c.down = down;
    spin(3);
    select_rig(viewer);
    story_button_handler(accept_button);
    story_button_probe(probe_pending);
    uint64_t token = story.input.token;
    assert(token && talk_query(325, false) && atomic_load(&scan.active) == token);
    put8(f->component, 0x3d, 1);
    save_rig();
    return token;
}

static void clock_scan_tick(unsigned duration) {
    while (duration) {
        unsigned dt = duration > 41 ? 41 : duration;
        duration -= dt;
        clock_ms += dt;
        step(0, 0);
        step(1, 0);
    }
}

static bool clock_scan_held(unsigned viewer, uint64_t token) {
    select_rig(viewer);
    talk_step(249, 0);
    BorrowedReach b;
    bool ok = borrow_reach(memory, IMAGE, (uintptr_t)active->target, token, clock_ms, &b);
    if (ok)
        restore_reach(&b);
    assert(!active->component[0x3e] && !active->component[0x3f] && !scoped_rate.owner);
    save_rig();
    return ok;
}

static void clock_scan_running(unsigned viewer, uint64_t token, unsigned span) {
    while (span) {
        unsigned dt = span > 17 ? 17 : span;
        clock_scan_tick(dt);
        span -= dt;
        assert(clock_scan_held(viewer, token));
    }
}

static unsigned clock_scan_stop(unsigned viewer, uint64_t token, unsigned starter,
                                unsigned duration, bool release_seat) {
    native_start_button(starter, 7, 1);
    rigs[starter].c.engine = false;
    clock_scan_tick(80);
    if (release_seat) {
        rigs[viewer].c.guest = NULL;
        rigs[viewer].c.synced = false;
    }
    rigs[!starter].c.engine = false;
    clock_scan_tick(duration - 80);
    assert(rigs[0].cache.me.pause && rigs[1].cache.me.pause);
    select_rig(viewer);
    assert(!atomic_load(&scan.live) && atomic_load(&scan.active) == token);
    ScanBreak p = story.input.scan_break;
    assert(p.grant && p.left && p.left <= 350 && p.deadline == atomic_load(&scan.expires));
    /* Lingering commands on a menu callback must not prolong the clock. */
    talk_step(249, 0);
    assert(p.deadline == atomic_load(&scan.expires));
    BorrowedReach b;
    assert(!borrow_reach(memory, IMAGE, (uintptr_t)active->target, token, clock_ms, &b));
    save_rig();
    return p.left;
}

static void clock_scan_go(unsigned viewer, unsigned starter) {
    put64(rigs[starter].root, 0x68, 0);
    clock_scan_tick(75);
    rigs[viewer].c.guest = &rigs[viewer].guest;
    rigs[viewer].c.synced = true;
    rigs[0].c.engine = rigs[1].c.engine = true;
    clock_scan_tick(72);
    assert(!rigs[0].cache.me.pause && !rigs[1].cache.me.pause);
    select_rig(viewer);
    /* Host runs first. When the wing closes, the last echo can be in
       the host inbox at the end of this same tick. Access must still
       be disarmed until receipt. Drain only that echo, no extra time. */
    if (story.peer.pause) {
        assert(story.peer.opened == PAUSE_BACK && !atomic_load(&scan.live) && rigs[!viewer].fresh
               && !rigs[!viewer].out.pause);
        step(viewer, 0);
        select_rig(viewer);
        assert(!story.peer.pause);
    }
    assert(!story.input.scan_break.grant);
}

static void clock_scan_test(void) {
    unsigned visits = 0, refused = 0, readers = 0;
    for (unsigned side = 0; side < 2; side++)
        for (unsigned down = 0; down < 2; down++)
            for (unsigned maker = 0; maker < 2; maker++)
                for (unsigned script = 510; script <= 515; script += 5)
                    for (unsigned clear = 0; clear < 2; clear++) {
                        uint64_t token = clock_scan_bind(side, down, script);
                        uint64_t original = atomic_load(&scan.grant);
                        const unsigned run[] = {1417, 2451}, stop[] = {1232, 31199};
                        for (unsigned j = 0; j < 2; j++) {
                            clock_scan_running(side, token, run[j]);
                            unsigned left = clock_scan_stop(side, token, maker, stop[j], clear);
                            clock_scan_go(side, maker);
                            assert(atomic_load(&scan.grant) == original
                                   && atomic_load(&scan.active) == token);
                            assert(atomic_load(&scan.expires) > clock_ms
                                   && atomic_load(&scan.expires) <= clock_ms + left);
                            assert(clock_scan_held(side, token));
                            visits++;
                        }
                        clock_scan_running(side, token, 118);
                        assert(!talk_query(332, true) && !atomic_load(&scan.active));
                        story_button_handler(NULL);
                        story_button_probe(NULL);
                    }

    for (unsigned side = 0; side < 2; side++)
        for (unsigned p = 0; p < 14; p++) {
            uint64_t token = clock_scan_bind(side, true, 510);
            clock_scan_running(side, token, 55);
            Fixture *f = rigs + side;
            if (p == 0) {
                /* A gap with no recognized pause is NOT time off. */
                clock_scan_tick(440);
                assert(!clock_scan_held(side, token));
                ++refused;
            } else {
                clock_scan_stop(side, token, !side, 1220, false);
                if (p == 1)
                    talk_step(251, 0);
                if (p == 2)
                    assert(!talk_query(332, true));
                if (p == 3)
                    assert(!talk_query(325, true));
                if (p == 4)
                    f->guest.handle++;
                if (p == 5)
                    rigs[!side].c.down = true;
                if (p == 6) {
                    f->c.peer_scene++;
                    f->c.scene++;
                }
                if (p == 7) {
                    f->c.epoch++;
                    f->c.peer_epoch++;
                }
                if (p == 8)
                    f->c.linked = false;
                if (p == 9)
                    f->forbidden = true; /* physical range lost */
                if (p == 10)
                    put32(f->target, 0x380, story_map_base(story_map(5100)) + 254);
                if (p == 11)
                    put8(f->component, 0x3d, 0);
                if (p == 12)
                    put64(f->wing, 8, f->guest.handle + 1);
                if (p <= 3)
                    save_rig();
                if (p == 7 || p == 8) {
                    clock_scan_tick(250);
                    select_rig(side);
                    assert(!atomic_load(&scan.active) && !atomic_load(&scan.live));
                } else {
                    clock_scan_tick(190);
                    clock_scan_go(side, !side);
                    if (p == 13)
                        clock_scan_tick(400); /* no timely next hold */
                    assert(!clock_scan_held(side, token));
                }
                ++refused;
            }
            story_button_handler(NULL);
            story_button_probe(NULL);
        }
    /* A validated reader is another actual simulation stop. It cannot
       give a fresh 350 ms or extend the supply vote. */
    for (unsigned side = 0; side < 2; side++)
        for (unsigned page = 0; page < 2; page++) {
            uint64_t token = clock_scan_bind(side, true, 515);
            clock_scan_running(side, token, 60);
            select_rig(side);
            uint64_t original = atomic_load(&scan.expires);
            for (unsigned i = 0; i < 140; i++)
                read_tick_pair(page ? 0 : 2, page ? 2 : 0, true);
            select_rig(side);
            assert(story_reading() && story.input.scan_break.grant && !supply_link(&active->c));
            assert(atomic_load(&scan.active) == token && !atomic_load(&scan.live)
                   && atomic_load(&scan.expires) == original);
            unsigned left = story.input.scan_break.left;
            assert(left > 0 && left < 350);
            for (unsigned i = 0; i < 70 && rigs[side].cache.input.scan_break.grant; i++)
                read_tick_pair(0, 0, true);
            select_rig(side);
            assert(!story_reading() && !story.input.scan_break.grant
                   && atomic_load(&scan.active) == token
                   && atomic_load(&scan.expires) == clock_ms + left);
            assert(clock_scan_held(side, token));
            ++readers;
            story_button_handler(NULL);
            story_button_probe(NULL);
        }
    printf("Access clock: %u paired resumes, %u canceled or invalid cases, %u reader holds; no "
           "synthetic press.\n",
           visits, refused, readers);
}
