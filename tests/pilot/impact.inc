/* The original KO may still be visible to a different callback
 * between detecting a knockout and publishing the disabled lease.
 * Deliver a second real damage callback inside this exact window. */
static unsigned overlap_path, overlap_at, overlap_calls;

static void overlapping_contact(void) {
    if (overlap_calls++)
        return;
    if (overlap_path == 0)
        damage(2000, true);
    else {
        const unsigned sources[] = {0x877e11, 0x874ded, 0x869a5a, 0x86b51a};
        put(TARGET, 8, BASE + CR_CONSUMER);
        put(TARGET + 0x30, 8, BASE + sources[overlap_path - 1]);
        CHECK(debit_check(HOME, 0, -9000, TARGET) == 1);
    }
}

static void interleave_notice(const char *s, unsigned n) {
    notice(s, n);
    /* The old campaign notice would cover boss AP. Its replacement
       comes from the HUD, not a damage-thread notification. */
    CHECK(!life.down);
}

static void interleave_report(const char *s, int64_t a, int64_t b, int64_t x) {
    event(s, a, b, x);
    /* Exercise all three synchronous report boundaries between the
       KO claim and publication, including a reentrant AP receipt. */
    if (!overlap_at && !strcmp(s, "pilot.lethal-ap"))
        overlapping_contact();
    if (overlap_at == 1 && !strcmp(s, "pilot.down"))
        overlapping_contact();
    if (overlap_at == 2 && !strcmp(s, "pilot.down-route"))
        overlapping_contact();
}

static inline void impact_handoff_test(void) {
    unsigned trials = 0, duplicate = 0, second = 0, phantom = 0;
    debit.check = debit_stock;
    debit.change = debit_native;
    c.report = interleave_report;
    c.notice = interleave_notice;
    c.guest = &wing;
    c.pin = &pin;
    c.mission = c.peer_mission = 2120;
    c.linked = c.synced = c.engine = c.world = true;
    c.room = 733;
    c.duel = c.friendly_fire = false;
    protection = spectator = false;
    protected_check = 0;
    for (unsigned lead = 0; lead < 2; lead++)
        for (overlap_path = 0; overlap_path <= 4; overlap_path++)
            for (overlap_at = 0; overlap_at < 3; overlap_at++)
                for (unsigned hp = 1; hp <= 9000; hp += 8999) {
                    c.host = !!lead;
                    c.down = c.peer_down = false;
                    ++c.epoch;
                    ++c.peer_epoch;
                    team_checkpoint = 0;
                    overlap_calls = 0;
                    init(HOME, false);
                    init(WING, true);
                    put(CHARS + 0xa5a0, 8, HOME);
                    mem[CONTACT + 0x288] = mem[CONTACT + 0x17d] = 0;
                    mem[SESSION + 8] = mem[HOME + 0x366] = mem[HOME + DATA + 0x384] = 0;
                    put(HOME + DATA + 0x278, 4, hp);
                    frame(10);
                    frame(16);
                    unsigned starting = atomic_load(&saved);
                    uint64_t armed = stamp;
                    unsigned prior_cost = losses_seen;
                    damage(12000, true);
                    frame(17);
                    CHECK(c.down && last.down && last.attempt == 1 && overlap_calls == 1);
                    CHECK(losses_seen == prior_cost + 1 && loss_before == hp
                          && loss_request == 12000);
                    if (atomic_load(&saved) != starting + 1)
                        duplicate++;
                    CBeacon help = {.version = CR_VERSION,
                                    .epoch = c.peer_epoch,
                                    .to = c.epoch,
                                    .observed = last.attempt};
                    team_checkpoint = 910;
                    for (unsigned i = 0; i < 10 && c.down; i++) {
                        ++help.seq;
                        CHECK(recovery_receive(&c, CP_RECOVERY, &help, sizeof help));
                        frame(90);
                    }
                    CHECK(!c.down && !last.down && word(HOME + DATA + 0x278) == 3000);
                    /* A callback that had already taken its own lease before the
                       rescue cannot relatch a KO even if its tail finishes now. */
                    CHECK(armed != stamp && !latch_ko(armed, 5) && !knockout_id());
                    frame(16);
                    trials++;
                    if (c.down) {
                        phantom++;
                        continue;
                    }
                    damage(3999, true);
                    frame(16);
                    CHECK(losses_seen == prior_cost + 2 && loss_before == 3000
                          && loss_request == 3999);
                    if (c.down && last.attempt == 2 && atomic_load(&saved) == starting + 2)
                        second++;
                }
    c.report = event;
    c.notice = notice;
    printf("KO handoff: %u contacts, %u duplicates, %u phantom returns, %u genuine second KOs.\n",
           trials, duplicate, phantom, second);
    CHECK(trials == 60 && !duplicate && !phantom && second == trials);
}
