/* Synthetic map and menu ownership; the scripted timer advances only
   inside the fixture's original step. Tandem must never write that timer. */
static unsigned read_steps[2], read_run[2];

static void read_mock(uintptr_t owner, uintptr_t ctx) {
    unsigned n = (unsigned)(active - rigs);
    assert(owner == (uintptr_t)active->step && ctx == (uintptr_t)active->misc);
    read_steps[n]++;
    bool running = active->step[0x161] == 0;
    active->step[0x20f0] = (uint8_t)running;
    read_run[n] += running;
    if (running) {
        float seconds;
        memcpy(&seconds, active->countdown + 0x94, 4);
        seconds -= .016f;
        memcpy(active->countdown + 0x94, &seconds, 4);
    }
}

static void read_owners(void) {
    memset(read_steps, 0, sizeof read_steps);
    memset(read_run, 0, sizeof read_run);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = rigs + i;
        put64(f->step, 0, IMAGE + 0x3a5cfa0);
        put64(f->step, 0x10, IMAGE + 0x4e19b00);
        ptr(f->step, 0x108, f->world);
        ptr(f->step, 0xb8, f->misc);
        ptr(f->world, 0x18, f->misc);
        put64(f->step, 0x1c98, IMAGE + 0x3a5cf40);
        ptr(f->step, 0x1cb0, f->step);
        put64(f->step, 0x1cb8, IMAGE + 0x12742d0);
        ptr(f->profiles, 0x48, f->countdown);
        float start = 150.f;
        memcpy(f->countdown + 0x94, &start, 4);
        ptr(f->manager, 0xa0, f->active_menu[0]);
        f->active_menu[0][0x19] = 1;
        for (unsigned j = 1; j <= 3; j++) {
            ptr(f->active_menu[j], 0, f->active_menu[0]);
            ptr(f->active_menu[j], 0x10, f->active_menu[0]);
            ptr(f->active_menu[j], 0x28, f->panel_name[j]);
        }
        const char *names[] = {"", "00_HUD", "02_ArchiveDialog", "02_ArchiveDialogMore"};
        for (unsigned j = 1; j <= 3; j++)
            for (unsigned k = 0; names[j][k]; k++)
                f->panel_name[j][k] = (uint8_t)names[j][k];
        ptr(f->active_menu[1], 0x10, f->active_menu[2]);
        ptr(f->active_menu[3], 0, f->active_menu[2]);
    }
    spin(3);
}

static void read_setup(void) {
    flight(2100);
    read_owners();
}

static void read_local(unsigned seat, int page) {
    select_rig(seat);
    Fixture *f = active;
    f->manager[0x83] = page == 1;
    f->manager[0x84] = page == 4;
    uint8_t paused = page == 1 || page == 2 || page == 3 || page == 5;
    f->step[0x161] = paused;
    ptr(f->active_menu[0], 8, f->active_menu[page == 2 ? 1 : page == 3 ? 3 : 0]);
    if (page == 5)
        ptr(f->active_menu[0], 8, f->active_menu[3] + 0x20);
    unsigned before = read_steps[seat];
    reading_frame((uintptr_t)f->step, (uintptr_t)f->misc, read_mock);
    assert(read_steps[seat] == before + 1 && f->step[0x161] == paused);
    save_rig();
}

static void read_tick_pair(int a, int b, bool time) {
    clock_ms += 16;
    read_local(0, a);
    read_local(1, b);
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.showtime = (TcMoment){.at = time ? clock_ms : 0, .rtt = 22};
        step(i, 0);
    }
}

static void reading_rounds(void) {
    unsigned cases = 0, worst = 0;
    for (unsigned sync = 0; sync < 2; sync++)
        for (unsigned side = 0; side < 2; side++)
            for (unsigned gap = 1; gap < 68; gap += 5)
                for (unsigned loss = 0; loss < 3; loss++)
                    for (unsigned quick = 0; quick < 2; quick++) {
                        read_setup();
                        for (unsigned j = 0; j < 20; j++)
                            read_tick_pair(2, 2, sync);
                        for (unsigned j = 0; j < gap; j++)
                            read_tick_pair(0, 0, sync);
                        /* A tutorial behind an archive. It can open and close on
                           just one pilot within a single missed heartbeat. */
                        rigs[side].drops = loss;
                        for (unsigned j = 0; j < (quick ? 3u : 16u); j++)
                            read_tick_pair(side ? 0 : 1, side ? 1 : 0, sync);
                        for (unsigned j = 0; j < 120; j++)
                            read_tick_pair(0, 0, sync);
                        unsigned skew = (unsigned)abs((int)read_run[0] - (int)read_run[1]);
                        for (unsigned i = 0; i < 2; i++)
                            assert(!rigs[i].cache.input.reader.waiting && read_run[i] > 30);
                        if (skew > worst)
                            worst = skew;
                        cases++;
                    }
    assert(worst <= 2 && cases == 336);
    for (unsigned i = 1; i < 64; i++) {
        uint16_t tag = (uint16_t)(i << 3);
        assert(valid_page(tag | READ_DONE, true) && valid_page(tag | READ_CLOCK, false));
        assert(valid_page(tag | READ_HELP, true) == !!(i & 7));
        assert(valid_page(tag | READ_ARCHIVE, false) == !!(i & 56));
        assert(!valid_page(tag, true) && !valid_page(tag | 7, true));
        assert(!valid_page(tag | READ_DONE | 512u, true));
        assert(valid_page(read_go(i, 0), true) && !valid_page(read_go(i, 0), false));
        assert(read_tag(read_go(i, 99)) == i && read_tag(tag | READ_DONE) == i);
    }
    for (unsigned rtt = 0; rtt <= 480; rtt += 240)
        for (uint64_t tick = 61440; tick < 65536; tick++) {
            TcMoment host = {.at = tick, .rtt = rtt},
                     wing = {.at = tick + 41100, .rtt = rtt, .shift = -41100};
            uint16_t word = read_go(17, tc_presentation(host, tick));
            unsigned wait = read_delay(host, tick, word);
            assert(wait > 100 && wait <= SYNC_HORIZON
                   && read_delay(wing, tick + 41100, word) == wait);
            assert(read_delay(host, tick + wait, word) == 0
                   && read_delay(host, tick + wait + 1, word) == 0);
        }
    printf("Reading rounds: %u chained pages, worst %u ms in 16 ms simulation, 12288 "
           "clock/rollover pairs.\n",
           cases, worst * 16);
}

static unsigned read_presentations, read_case;

static void read_presented(uintptr_t world, uintptr_t pilot) {
    assert(world == (uintptr_t)active->world && pilot == (uintptr_t)active->actor);
    assert(read_steps[(unsigned)(active - rigs)] == 1);
    read_presentations++;
}

static uintptr_t read_change(uintptr_t task, uintptr_t context) {
    assert(task == (uintptr_t)active->step + (read_case == 7 ? 0x1c70 : 0x1c98));
    read_mock((uintptr_t)active->step, context);
    if (read_case == 1)
        put64(active->step, 0x108, 0);
    if (read_case == 2)
        atomic_store(&control.pages.armed, 0);
    if (read_case == 3)
        atomic_store(&bridge.active, 0);
    if (read_case == 4)
        atomic_store(&control.pages.deadline, callback_now());
    if (read_case == 5)
        atomic_store(&control.pages.pilot, 0);
    if (read_case == 6)
        story_map_presentation(NULL);
    if (read_case == 8)
        put64(active->step, 0x1cb8, IMAGE + 0x12745b0);
    if (read_case == 9)
        put64(active->step, 0x1cb0, 0);
    return task + 1;
}

static void read_present_test(void) {
    for (unsigned i = 0; i < 2; i++)
        for (read_case = 0; read_case < 10; read_case++) {
            read_setup();
            select_rig(i);
            story_map_presentation(read_presented);
            read_presentations = 0;
            uintptr_t task = (uintptr_t)active->step + (read_case == 7 ? 0x1c70 : 0x1c98);
            if (read_case == 7)
                ptr(active->step, 0x1c70 + 0x18, active->step);
            assert(reading_present(task, (uintptr_t)active->misc, read_change) == task + 1);
            assert(read_steps[i] == 1 && read_presentations == !read_case);
            story_map_presentation(NULL);
        }
    puts("Map presentation: after the original task only; 18 replaced, expired or disarmed frames "
         "skipped.");
}

static unsigned pace_reports;

static void pace_check(const char *name, int64_t id, int64_t map, int64_t pilot) {
    assert(!strcmp(name, "story.step-pace") && id == 2100);
    assert(map == 1000);
    assert(pilot == ((pace_reports++ & 1) ? 1000 : 400));
}

static void step_time_test(void) {
    read_setup();
    select_rig(0);
    Campaign demo = active->c;
    demo.report = pace_check;
    ReadingBox box = {0};
    StepPace p = {0};
    uint64_t now = 3000;
    pace_reports = 0;
    pace_tick(&demo, &p, now, (UINT64_C(1) << 48) + (UINT64_C(16000) << 24) + 16000, true);
    now += 16;
    for (unsigned run = 0; run < 3; run++) {
        for (unsigned i = 0; i < 12; i++) {
            float dt = .016f, actor = run == 1 ? .0064f : dt;
            memcpy(active->misc + 8, &dt, 4);
            memcpy(active->actor + 0x180, &actor, 4);
            observe_step(&box, memory, (uintptr_t)active->misc, (uintptr_t)active->actor);
            if (i % 2)
                pace_tick(&demo, &p, now, atomic_exchange(&box.step_time, 0), true);
            now += 16;
        }
    }
    assert(pace_reports == 2 && !p.slow);
    put32(active->actor, 0x188, 4);
    observe_step(&box, memory, (uintptr_t)active->misc, (uintptr_t)active->actor);
    assert(atomic_load(&box.step_time) == (UINT64_C(1) << 63));
    pace_tick(&demo, &p, now, atomic_exchange(&box.step_time, 0), true);
    assert(!p.first);
    for (unsigned i = 0; i < 30; i++) {
        pace_tick(&demo, &p, now, (UINT64_C(1) << 48) + (UINT64_C(12000) << 24) + 1200, false);
        now += 16;
    }
    assert(pace_reports == 2 && !p.first);
    puts(
        "Map pacing: measured local pilot slowdown/recovery; menu and decimated samples excluded.");
}

static void test_reading_and_overlapping_pause(void) {
    step_time_test();
    read_present_test();
    reading_rounds();
    for (unsigned first = 0; first < 2; first++)
        for (unsigned mode = 0; mode < 4; mode++) {
            read_setup();
            bool sync = !(mode & 1), single = (mode & 2) != 0;
            unsigned n = 1 - first;
            for (unsigned pass = 1; pass <= 3; pass++) {
                unsigned initial[] = {read_run[0], read_run[1]};
                int page[2] = {(int)pass, (int)pass};
                if (single)
                    page[first] = 0;
                for (unsigned j = 0; j < 40; j++)
                    read_tick_pair(page[0], page[1], sync);
                assert(!rigs[0].pauses && !rigs[1].pauses);
                assert(read_run[n] == initial[n] && read_run[first] - initial[first] <= 8);
                if (!single)
                    assert(read_run[first] == initial[first]);
                assert(read_kind(rigs[n].out.reading.page)
                       == (pass == 1 ? READ_HELP : READ_ARCHIVE));
                select_rig(n);
                assert(story_archive_window(&active->c)
                       == (pass == 1 ? 0
                           : single  ? ARCHIVE_HERE
                                     : 3));
                select_rig(first);
                assert(story_archive_window(&active->c)
                       == (pass == 1 ? 0
                           : single  ? ARCHIVE_THERE
                                     : 3));
                assert(rigs[n].out.reading.left && rigs[first].out.reading.left);
                page[first] = 0;
                rigs[first].drops = 2;
                unsigned early = read_run[first];
                for (unsigned j = 0; j < 246; j++)
                    read_tick_pair(page[0], page[1], sync);
                assert(read_run[first] == early && read_run[n] == initial[n]);
                assert(rigs[first].cache.input.reader.waiting
                       && rigs[n].cache.input.reader.waiting);
                /* Even though the envelope is held, there is no ordinary
                   pause ticket and the original page stays under local control. */
                assert(!rigs[n].resumes && !rigs[first].resumes);
                rigs[n].drops = 1;
                for (unsigned j = 0; j < 135; j++)
                    read_tick_pair(0, 0, sync);
                assert(!rigs[first].cache.input.reader.waiting
                       && !rigs[n].cache.input.reader.waiting);
                assert(!rigs[first].out.reading.page && !rigs[n].out.reading.page);
                assert(read_run[first] > early + 40 && read_run[n] > initial[n] + 40);
                assert(abs((int)read_run[0] - (int)read_run[1]) < 10);
            }
            for (unsigned j = 0; j < 50; j++)
                read_tick_pair(4, 0, sync); /* Tutorial_Toast */
            assert(!rigs[0].out.reading.page && !rigs[1].out.reading.page);
            StoryFrame f = rigs[1].out;
            f.reading.page = READ_RESUME;
            assert(!frame_valid(&f));
            f = rigs[0].out;
            f.reading.left = 65535;
            assert(!frame_valid(&f));
        }
    read_setup();
    select_rig(0);
    ptr(active->active_menu[0], 8, active->active_menu[3]);
    ptr(active->active_menu[3], 0, active->active_menu[0]);
    assert(!reading_menu(memory, IMAGE)); /* longer name */
    ptr(active->active_menu[3], 0, active->active_menu[3]);
    assert(!reading_menu(memory, IMAGE)); /* malformed tree */
    save_rig();
    for (unsigned j = 0; j < 12; j++)
        read_tick_pair(0, 2, true);
    unsigned count = read_run[0];
    read_local(0, 0);
    assert(read_run[0] == count);
    clock_ms += 750;
    read_local(0, 0);
    assert(read_run[0] == count + 1);
    read_setup();
    for (unsigned j = 0; j < 18; j++)
        read_tick_pair(1, 2, true);
    put64(rigs[0].step, 0x108, 0);
    read_local(0, 0);
    assert(read_run[0] == 1);
    ++rigs[1].c.epoch;
    spin(8);
    assert(!rigs[0].controls.pages.armed && !rigs[1].controls.pages.armed);
    puts("reading: 24 archive/tutorial barriers; single and dual, either order, lost transitions, "
         "numeric countdown, toast, expiry and epoch change");
}
