static unsigned fall_charges;
static uint32_t protected_check;

static uint32_t debit_stock(uintptr_t a, uint8_t m) {
    (void)a;
    (void)m;
    return protected_check;
}

static void debit_native(uintptr_t data, int32_t amount, uint8_t mode, uint8_t kind) {
    CHECK((data == HOME + DATA || data == WING + DATA) && amount < 0 && mode <= 1 && !kind);
    uintptr_t victim = data - DATA;
    put(TARGET + 0x100, 8, BASE + CR_CONSUMER);
    put(TARGET + 0x130, 8, 0x12345678);
    CHECK(
        !debit_check(victim, mode, amount, TARGET + 0x100)); /* nested service, different caller */
    int64_t next = (int64_t)word(data + 0x278) + amount;
    CHECK(next == 1);
    ++fall_charges;
    put(data + 0x278, 4, next);
}

static inline void debit_test(void) {
    unsigned trials = 0, passes = 0;
    debit.check = debit_stock;
    debit.change = debit_native;
    c.room = 732;
    c.linked = c.synced = c.engine = c.world = true;
    c.guest = &wing;
    c.pin = &pin;
    c.mission = 2120;
    c.friendly_fire = false;
    c.duel = c.down = c.peer_down = false;
    team_checkpoint = 0;
    spectator = false;
    uint32_t site[] = {0x877e11, 0x874ded, 0x869a5a, 0x86b51a};
    for (unsigned host = 0; host < 2; host++)
        for (unsigned input = 0; input < 4; input++)
            for (unsigned m = 0; m < 23; m++) {
                c.host = host;
                c.down = false;
                c.epoch++;
                c.peer_epoch++;
                init(HOME, false);
                init(WING, true);
                put(CHARS + 0xa5a0, 8, HOME);
                mem[SESSION + 8] = mem[HOME + 0x366] = mem[HOME + DATA + 0x384] = 0;
                protected_check = 0;
                protection = false;
                frame(20);
                frame(20);
                CRPair published;
                CHECK(lease_open() && take(&published) && published.campaign && !c.down);
                uintptr_t victim = HOME;
                unsigned before = fall_charges, latched = atomic_load(&saved);
                put(TARGET, 8, BASE + CR_CONSUMER);
                put(TARGET + 0x30, 8, BASE + site[input]);
                int change = -9000;
                switch (m) {
                    case 1:
                        change = -99999;
                        break;
                    case 2:
                        put(HOME + DATA + 0x278, 4, 1);
                        change = -1;
                        break;
                    case 3:
                        victim = WING;
                        break;
                    case 4:
                        change = -8999;
                        break;
                    case 5:
                        change = 1;
                        break;
                    case 6:
                        change = 0;
                        break;
                    case 7:
                        put(TARGET, 8, BASE + CR_CONSUMER - 1);
                        break;
                    case 8:
                        put(TARGET + 0x30, 8, BASE + 0x82a518);
                        break;
                    case 9:
                        put(TARGET + 0x30, 8, BASE + site[input] + 1);
                        break;
                    case 10:
                        protection = true;
                        break;
                    case 11:
                        protected_check = 17;
                        break;
                    case 12:
                        mem[HOME + DATA + 0x384] = 4;
                        break;
                    case 13:
                        mem[HOME + DATA + 0x384] = 8;
                        break;
                    case 14:
                        mem[HOME + DATA + 0x384] = 1;
                        break;
                    case 15:
                        mem[HOME + 0x366] = 2;
                        break;
                    case 16:
                        mem[SESSION + 8] = 1;
                        break;
                    case 17:
                        put(HOME + 8, 8, 888);
                        break;
                    case 18:
                        ms += CR_LEASE + 1;
                        break;
                    case 19:
                        unbind();
                        break;
                    case 20:
                        published.campaign = false;
                        publish(&published);
                        break;
                    case 21:
                        put(HOME + DATA + 0x27c, 4, 9001);
                        break;
                    case 22:
                        victim = ENEMY;
                        break;
                }
                uint32_t result = debit_check(victim, input % 2, change, TARGET);
                CHECK(result == (m < 4 ? 1 : protected_check));
                CHECK(fall_charges == before + (m == 0 || m == 1 || m == 3));
                CHECK(atomic_load(&saved) == latched + (m < 3));
                unsigned recorded = guard_notices, prior_cost = losses_seen;
                if (m < 3) {
                    CHECK(word(HOME + DATA + 0x278) == 1 && !mem[HOME + DATA + 0x384]);
                    CHECK(debit_check(HOME, 0, -100, TARGET) == 1
                          && atomic_load(&saved) == latched + 1);
                    frame(20);
                    CHECK(c.down && recovery_down() && !target(101));
                    CHECK(guard_notices == recorded + 1 && guard_route == input + 1);
                    CHECK(losses_seen == prior_cost + 1 && loss_before == (m == 2 ? 1u : 9000u));
                    CHECK(loss_request == 0u - (uint32_t)change);
                    report_ko(&c);
                    CHECK(losses_seen == prior_cost + 1);
                    ++passes;
                } else if (m == 3) {
                    CHECK(word(WING + DATA + 0x278) == 1 && word(HOME + DATA + 0x278) == 9000);
                    frame(20);
                    CHECK(!c.down && !recovery_down() && target(101));
                    CHECK(guard_notices == recorded && losses_seen == prior_cost);
                }
                ++trials;
            }
    printf("Damage gate: %u contacts, %u owned KOs; four damage sources, both roles, script, "
           "armor, ghost, stale and one-AP controls.\n",
           trials, passes);
}

static inline void sample_test(void) {
    unsigned runs = 0, zero = ap_zeros, before = guard_notices;
    for (unsigned role = 0; role < 2; role++)
        for (unsigned n = 0; n < 13; n++) {
            c.host = !!role;
            c.world = c.engine = c.synced = c.linked = true;
            c.down = c.peer_down = false;
            c.mission = c.peer_mission = 2120;
            c.epoch++;
            c.peer_epoch++;
            init(HOME, false);
            init(WING, true);
            put(CHARS + 0xa5a0, 8, HOME);
            mem[SESSION + 8] = mem[HOME + 0x366] = mem[HOME + DATA + 0x384] = 0;
            frame(18);
            frame(18);
            CHECK(life.ready && !life.down);
            unsigned start = ap_zeros;
            put(HOME + DATA + 0x278, 4, 0);
            switch (n) {
                case 1:
                    put(HOME + DATA + 0x278, 4, 1);
                    break;
                case 2:
                    put(WING + DATA + 0x278, 4, 0);
                    put(HOME + DATA + 0x278, 4, 101);
                    break;
                case 3:
                    put(HOME + 8, 8, 888);
                    break;
                case 4:
                    put(HOME + DATA + 0x27c, 4, 9050);
                    break;
                case 5:
                    mem[SESSION + 8] = 1;
                    break;
                case 6:
                    put(HOME + DATA + 8, 8, WING);
                    break;
                case 7:
                    c.epoch++;
                    break;
                case 8:
                    c.peer_epoch++;
                    break;
                case 9:
                    c.synced = false;
                    break;
                case 10:
                    c.mission = 2080;
                    break;
                case 11:
                    c.linked = false;
                    break;
            }
            frame(n == 12 ? 601 : !n ? 453 : 16);
            CHECK((c.owner_ap == PILOT_ZERO_EDGE) == (n == 0));
            frame(12);
            CHECK(c.owner_ap != PILOT_ZERO_EDGE);
            CHECK(ap_zeros == start + (n == 0) && !life.down && guard_notices == before);
            runs++;
        }
    CHECK(ap_zeros == zero + 2);
    printf("Pilot observations: %u transitions, two valid local zeros, no forced KO.\n", runs);
    const uintptr_t fall = HOME + 0x6c00;
    for (unsigned role = 0; role < 2; role++)
        for (unsigned n = 0; n < 12; n++) {
            c.host = !!role;
            c.world = c.engine = c.synced = c.linked = true;
            c.down = c.peer_down = false;
            c.mission = c.peer_mission = 2120;
            c.epoch++;
            c.peer_epoch++;
            init(HOME, false);
            init(WING, true);
            put(CHARS + 0xa5a0, 8, HOME);
            put(HOME + MODULE + 0x70, 8, fall);
            put(fall, 8, BASE + 0x3817850);
            put(fall + 8, 8, HOME);
            put(fall + 0x12, 5, 0);
            put(fall + 0x18, 4, 0);
            frame(18);
            frame(18);
            CHECK(life.ready && !life.down);
            unsigned initial = fall_edges;
            put(HOME + DATA + 0x278, 4, 0);
            put(fall + 0x13, 1, 1);
            put(fall + 0x15, 1, 1);
            put(fall + 0x18, 4, 9000);
            if (n >= 1 && n <= 5)
                mem[fall + 0x11 + n] ^= 1;
            if (n == 6)
                put(fall + 8, 8, WING);
            if (n == 7)
                put(fall, 8, BASE + 0x3817860);
            if (n == 8)
                put(fall + 0x18, 4, 8999);
            if (n == 9)
                put(HOME + DATA + 0x278, 4, 1);
            if (n == 10)
                ++c.epoch;
            frame(n == 11 ? 601 : 16);
            frame(12);
            CHECK(fall_edges == initial + (!n) && !life.down && guard_notices == before);
        }
    CHECK(fall_edges == 2);
    puts("Pilot loss: two independently matched fall records and 22 exclusions, no outcome "
         "override.");
}
