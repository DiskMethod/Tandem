/* Test both launch stages with local submission doubles. */
enum { CHARACTERS = 0x4f000 };

static unsigned calls, fails, change, during, tear, invocations;
static uintptr_t fail_at;

static bool watching_read(uintptr_t p, void *out, size_t n) {
    invocations++;
    if (n == 8 && (p == c.image + AC6_CHARS_RVA || p == c.image + AC6_BULLET_RVA)) {
        uintptr_t v = p == c.image + AC6_CHARS_RVA ? CHARACTERS : MANAGER;
        memcpy(out, &v, 8);
        return true;
    }
    if (p == fail_at && fails) {
        fails--;
        switch (change) {
            case 1:
                put(BASE + 0x418, 4, 0x84000);
                break;
            case 2:
                put(BASE + 0x18, 8, 0xc001);
                put(POOL + SHOT_BYTES + 8, 8, 0xc001);
                break;
            case 3:
                put(BASE + 0x490, 8, 72);
                break;
            case 4:
                put(BASE + 0x434, 1, 9);
                break;
            case 5:
                put(MANAGER, 8, POOL + 16);
                break;
            case 6:
                put(BASE + 0x420, 4, 0);
                break;
        }
        return false;
    }
    if (p == BASE + 0x420 && tear && !--tear)
        put(BASE + 0x18, 8, 0x8001);
    return test_read(p, out, n);
}

static void mature(unsigned n, uint64_t first, unsigned flags) {
    REQUIRE(n <= 2);
    put(BASE + 0x420, 4, n);
    put(BASE + 0x434, 1, flags);
    for (unsigned i = 0; i < n; i++) {
        uint64_t key = first + i;
        uintptr_t p = POOL + SHOT_BYTES * (key & CS_KEY_BITS);
        put(BASE + 0x18 + 8 * i, 8, key);
        put(p, 8, c.image + CR_ROUND_TYPE);
        put(p + 8, 8, key);
        put(p + 0x170, 4, 0x44000);
        put(p + 0xce0, 8, receipt.owner);
    }
}

static enum NrFireStep simulate_submit(const ShotLocal *job, uint32_t *out) {
    calls++;
    REQUIRE(job->binding.manager == MANAGER && job->binding.dispatch);
#if defined(TANDEM_BALLISTIC_TEST)
    if (ab_fixture_step)
        return (enum NrFireStep)ab_fixture_step;
#endif
    receipt.owner = job->binding.owner;
    if (!job->binding.reuse) {
        group(0, job->binding.owner, 0x4001, 1, true);
        mature(during, 0x4001, 11);
    }
    put(BASE + 0x41c, 4, nr_source_tag(job->series));
    put(BASE + 0xac4, 4, nr_source_tag(job->series));
    put(BASE + 0x5a0, 1, job->kind);
    put(BASE + 0x5a8, 8, job->target);
    put(BASE + 0x600, 4, job->bone);
    put(BASE + 0x5b0, 8, job->component ? RC : 0);
    if (job->kind >= 4) {
        float v[3];
        for (unsigned j = 0; j < 3; j++)
            v[j] = job->local.point[j] - c.center[j];
        floats(BASE + 0x604, v, 3);
        put(BASE + 0x610, 4, c.scene);
    }
    *out = 0x44000;
    return NF_ACCEPTED;
}

static void new_attempt(bool host) {
    c.host = host;
    c.now = 5000;
    c.read = watching_read;
    c.down = c.peer_down = false;
    sample.gate = GATE_INACTIVE;
    pin.manager = CHARACTERS;
    put(CHARACTERS + 0xa5a0, 8, PC);
    put(MANAGER, 8, POOL);
    memset(&state, 0, sizeof state);
    state.room = c.room;
    state.epoch = c.epoch;
    state.peer = c.peer_epoch;
    state.scene = c.scene;
    state.ready = c.now;
    state.manager = MANAGER;
    state.pool = POOL;
    calls = fails = change = during = tear = projected = 0;
    fail_at = 0;
}

static void drop_report(const char *event, int64_t a, int64_t b, int64_t d) {
    (void)event;
    (void)a;
    (void)b;
    (void)d;
}

static inline void resurvey_cases(void) {
    for (unsigned npc = 0; npc < 2; npc++)
        for (unsigned reason = 0; reason < 6; reason++) {
            new_attempt(true);
            c.report = drop_report;
            c.pin = &pin;
            c.guest = &remote;
            c.synced = true;
            unsigned who = npc ? 77 : 71;
            put(MANAGER + 0x20, 8, BASE);
            put(MANAGER + 0x28, 8, BASE);
            put(MANAGER + 0xb9, 1, 0);
            put(PC + 8, 8, 71);
            put(RC + 8, 8, 72);
            put(NPC + 8, 8, 77);
            envelopes = 0;
            group(0, who, 0x4001, 1, true);
            scan(&c, true);
            launch_tick(&c);
            group(0, who, 0x8001, 1, true);
            c.synced = false;
            c.now += 16;
            if (reason != 5)
                launch_tick(&c); /* or no engine update for a second */
            c.synced = true;
            if (reason > 0 && reason < 5) {
                uintptr_t gaps[] = {MANAGER + 0x28, BASE + 0x434, BASE + 0x490, BASE + 0x18};
                fail_at = gaps[reason - 1];
                fails = 1;
            }
            c.now += reason == 5 ? 1000 : 16;
            launch_tick(&c);
            c.now += 16;
            launch_tick(&c);
            REQUIRE(!envelopes && !fails && !state.baseline);
            group(0, who, 0xc001, 1, true);
            c.now += 16;
            launch_tick(&c);
            c.now += 16;
            launch_tick(&c);
            REQUIRE(envelopes == 1 && state.releases == 1);
        }
    puts("PASS resurvey: 12 pilot/NPC interruptions, no lingering shot replayed; all new releases "
         "once.");
}

static inline void delivery_cases(const CShot *human, const CShot *bot) {
    enum {
        BUFFERED,
        REPEAT_MISS,
        REBOUND,
        SUSPENDED,
        LATE,
        DUE_NOW,
        REPLACED,
        NO_PIN,
        EARLY,
        WAKE_LIMIT,
        OWNER_LOST,
        REVISED,
        UNSYNC,
        CASES
    };

    for (unsigned npc = 0; npc < 2; npc++)
        for (unsigned test = 0; test < CASES; test++) {
            new_attempt(!npc);
            c.report = drop_report;
            c.pin = &pin;
            c.guest = &remote;
            c.synced = true;
            remote.handle = 72;
            put(MANAGER + 0x20, 8, BASE);
            put(MANAGER + 0x28, 8, 0);
            put(MANAGER + 0xb9, 1, 0);
            put(PC + 8, 8, 71);
            put(RC + 8, 8, 72);
            put(NPC + 8, 8, 77);
            CSalvo f = {
                .version = CS_VERSION, .to = c.epoch, .count = 1, .v = {npc ? *bot : *human}};
            uint64_t due = c.now + 48;
            if (test == EARLY)
                c.synced = false;
            REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), due));
            c.synced = true;
            REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), due)); /* same receipt */
            REQUIRE(state.n == (test != EARLY) && state.filtered == (test == EARLY));
            c.now += test == DUE_NOW ? 48 : 16;
            fail_at = MANAGER + 0x20;
            fails = test == REPEAT_MISS ? 2 : 1;
            launch_tick(&c);
            REQUIRE(!calls && state.n == (test != DUE_NOW && test != EARLY));
            if (test == REPEAT_MISS) {
                c.now += 16;
                launch_tick(&c);
                REQUIRE(!state.n);
            }
            if (test == REBOUND) {
                remote.handle = 73;
                put(RC + 8, 8, 73);
            }
            if (test == SUSPENDED)
                put(MANAGER + 0xb9, 1, 1);
            if (test == REPLACED)
                put(MANAGER, 8, POOL + 16);
            if (test == OWNER_LOST)
                put(PC + 8, 8, 77);
            if (test == NO_PIN)
                c.pin = NULL;
            if (test == UNSYNC)
                c.synced = false;
            if (test == REVISED)
                state.queue[0].revision++;
            c.now = due + (test == LATE ? 66 : test == WAKE_LIMIT ? 65 : 0);
            launch_tick(&c);
            REQUIRE(!state.n);
            bool ok = test == BUFFERED || test == WAKE_LIMIT;
            REQUIRE(calls == ok && !projected && state.discarded + state.lost == !ok);
            if (ok) {
                mature(1, 0x4001, 5);
                c.now += 18;
                launch_tick(&c);
                c.now += 18;
                launch_tick(&c);
                REQUIRE(calls == 1 && projected == 1);
            }
        }
    c.pin = &pin;
    c.synced = true;
    remote.handle = 72;
    puts("PASS delivery: pilot and NPC pre-due read recovery, duplicate, stale, suspended, lost or "
         "changed owner rejected.");
}

static inline void arrival_tests(const CShot *human, const CShot *bot) {
    REQUIRE(human->target == 0x562b && bot->target == CS_PILOT);
    unsigned births = 0, invalid = 0;
    for (unsigned role = 0; role < 2; role++)
        for (unsigned test = 0; test < 29; test++) {
            new_attempt(role);
            CRBook *b = &state.book;
            const CShot *shot = role ? human : bot;
            unsigned result = receive_one(&c, shot);
            REQUIRE(result == NF_ACCEPTED && state.accepted == 1 && calls == 1 && b->live == 1);
            REQUIRE(!projected && !b->confirmed);
            c.now += 16;
            cr_tick(b, &c);
            REQUIRE(!projected && !b->confirmed);
            mature(1, 0x4001, 5);
            uintptr_t object = POOL + SHOT_BYTES;
            switch (test) {
                case 0:
                    break;
                case 1:
                    mature(2, 0x4001, 7);
                    break;
                case 2:
                    put(BASE + 0x490, 8, 99);
                    break;
                case 3:
                    put(BASE + 0x418, 4, 0x84000);
                    break;
                case 4:
                    put(BASE + 0xac4, 4, UINT32_MAX);
                    break;
                case 5:
                    put(BASE + 0x41c, 4, 0x44000);
                    break;
                case 6:
                    put(object, 8, 0);
                    break;
                case 7:
                    put(object + 8, 8, 0x8001);
                    break;
                case 8:
                    put(object + 0x170, 4, 0x84000);
                    break;
                case 9:
                    put(object + 0xce0, 8, 0);
                    break;
                case 10:
                    mature(2, 0x4001, 5);
                    put(BASE + 0x20, 8, 0x4001);
                    break;
                case 11:
                    put(BASE + 0x420, 4, 129);
                    break;
                case 12:
                    put(BASE + 0x434, 1, 0);
                    break;
                case 13:
                    tear = 2;
                    break;
                case 14:
                    c.now += CR_WINDOW_MS;
                    break;
                case 15:
                    put(BASE + 0x5a8, 8, receipt.owner);
                    break;
                case 16:
                    put(BASE + 0x5a0, 1, 4);
                    break;
                case 17:
                    put(BASE + 0x600, 4, 130);
                    break;
                case 18:
                    put(BASE + 0x5b0, 8, PC);
                    break;
                case 19:
                    put(BASE + 0x484, 4, 99);
                    break;
                case 20:
                    put(BASE + 0x488, 4, 99);
                    break;
                case 21:
                    put(BASE + 0x480, 4, 99);
                    break;
                case 22:
                    put(MANAGER, 8, POOL + 0x10);
                    break;
                case 23:
                    put(BASE + 0x5a0, 1, 6);
                    break;
                case 24:
                    c.now = 100;
                    break;
                case 25:
                    c.epoch++;
                    break;
                case 26:
                    c.peer_epoch++;
                    break;
                case 27:
                    c.scene++;
                    break;
                case 28:
                    cr_forget(b);
                    break;
            }
            c.now += 17;
            cr_tick(b, &c);
            bool yes = test < 2;
            REQUIRE(calls == 1 && projected == (unsigned)yes && !b->live);
            if (yes) {
                REQUIRE(b->late == 1 && b->confirmed == 1 && b->locked == 1 && b->rounds == test + 1
                        && receipt.revision == 17 && receipt.target == (role ? 77 : 72)
                        && resident.count == test + 1 && resident.ids[0] == 0x4001);
                births += b->rounds;
            } else {
                if (test >= 15 && test <= 18)
                    REQUIRE(b->confirmed == 1 && b->changed == 1);
                else
                    REQUIRE(!b->confirmed);
                invalid++;
            }
            if (test == 25)
                c.epoch--;
            if (test == 26)
                c.peer_epoch--;
            if (test == 27)
                c.scene--;
            cr_tick(b, &c);
            REQUIRE(calls == 1 && projected == (unsigned)yes);
        }
    new_attempt(true);
    during = 1;
    CRBook *b = &state.book;
    REQUIRE(receive_one(&c, human) == NF_ACCEPTED && projected == 1 && b->confirmed == 1
            && !b->late);
    REQUIRE(receive_one(&c, human) == NF_ACCEPTED && state.reused == 1 && b->live == 1);
    c.now++;
    cr_tick(b, &c);
    REQUIRE(b->confirmed == 1);
    mature(1, 0x8001, 5);
    cr_tick(b, &c);
    REQUIRE(projected == 1 && b->confirmed == 2 && b->retained == 1 && b->rounds == 2);
    new_attempt(true);
    REQUIRE(receive_one(&c, human) == NF_ACCEPTED && receive_one(&c, human) == NF_ACCEPTED);
    REQUIRE(b->overlap == 1);
    mature(1, 0xc001, 5);
    cr_tick(b, &c);
    c.now += 300;
    cr_tick(b, &c);
    REQUIRE(!projected && !b->confirmed && !b->live);
    new_attempt(true);
    REQUIRE(receive_one(&c, &sent[0].v[0]) == NF_ACCEPTED);
    mature(1, 0x4001, 5);
    cr_tick(b, &c);
    REQUIRE(b->confirmed == 1 && projected == 1 && receipt.kind == CS_FREE);
    const uintptr_t offsets[] = {0x480, 0x484, 0x488, 0x49c, 0x4a0, 0x4a4, 0x760,
                                 0x764, 0xa70, 0xaa0, 0xaa8, 0xaac, 0xab0, 0xac0};
    unsigned recovered = 0, miss = 0;
    for (unsigned i = 0; i < sizeof(offsets) / sizeof(*offsets); i++)
        for (unsigned mode = 0; mode < 8; mode++) {
            new_attempt(true);
            group(0, 71, 0x8001, 1, false);
            change = mode;
            fails = mode == 7 ? 2 : 1;
            fail_at = BASE + offsets[i];
            unsigned n = envelopes;
            scan(&c, false);
            REQUIRE(!fails && state.retried == 1 && envelopes == n + !mode);
            if (!mode) {
                scan(&c, false);
                REQUIRE(envelopes == n + 1 && state.recovered == 1);
                recovered++;
            } else {
                REQUIRE(state.unreadable == 1);
                miss++;
            }
        }
    new_attempt(false);
    invocations = 0;
    for (unsigned i = 0; i < CR_TICKETS; i++) {
        LaunchClaim q = {.room = c.room,
                         .epoch = c.epoch,
                         .peer = c.peer_epoch,
                         .scene = c.scene,
                         .at = c.now,
                         .group = BASE,
                         .manager = MANAGER,
                         .serial = i + 100};
        REQUIRE(cr_begin(b, &q, NULL));
    }
    LaunchClaim q = {.serial = 999, .manager = MANAGER};
    REQUIRE(!cr_begin(b, &q, NULL) && b->full == 1);
    put(BASE + 0x420, 4, 0);
    cr_tick(b, &c);
    REQUIRE(invocations == 2 * CR_BUDGET && b->live == CR_TICKETS - CR_BUDGET);
    cr_tick(b, &c);
    REQUIRE(!b->live);
    printf("D6 arrival: %u fresh rounds, %u exclusions; immediate, recycled, retained, overflow "
           "budget, overlap, free aim. %u same-scan recoveries, %u torn/failed drops.\n",
           births, invalid, recovered, miss);
}
