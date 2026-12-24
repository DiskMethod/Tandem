/* Spectator regression: a moving remote with timely controller receipts
   can still have a stuck clip clock. Exercise the watch -> real action
   queue -> native batch/reader -> readback chain, not just the camera.
   The two actions and the clip clock are synthetic. No visibility claim. */
static unsigned body_receipts, body_busy, body_oldest, post_changes, post_static, renewals,
    rate_full, rate_slow;

static void posture_log(const char *s, int64_t a, int64_t b, int64_t c) {
    if (!strcmp(s, "rig.posture")) {
        body_receipts += (unsigned)a;
        body_busy += (unsigned)b;
        if (body_oldest < c)
            body_oldest = (unsigned)c;
    } else if (!strcmp(s, "rig.visual")) {
        post_changes += (unsigned)a;
        post_static += (unsigned)b;
    } else if (!strcmp(s, "rig.sustain"))
        renewals += (unsigned)c;
    else if (!strcmp(s, "rig.schedule")) {
        rate_full += (unsigned)a;
        rate_slow += (unsigned)c;
    }
}

static void observer_runs(const Campaign *base) {
    static CGestures rx, tx;
    static NrBus bus;
    unsigned trials = 0;
    const unsigned rates[] = {24, 30, 60, 90, 120};
    for (unsigned hz = 0; hz < sizeof rates / sizeof *rates; hz++)
        for (unsigned mode = 0; mode < 9; mode++)
            for (unsigned buffered = 0; buffered < 2; buffered++) {
                WatchPace p = {0};
                memset(&rx, 0, sizeof rx);
                memset(&tx, 0, sizeof tx);
                memset(&bus, 0, sizeof bus);
                CTrack path = {0};
                Campaign c = *base;
                actor(c.image, ME);
                actor(c.image, REMOTE);
                unsigned code = (37u << 16) | 180u;
                bank384(ME, 175, code);
                bank384(REMOTE, 175, code);
                U32(REMOTE + BODY, 0x10, 175);
                tempo_actor = REMOTE;
                tempo_image = c.image;
                tempo_clock = 0;
                GuestSeat pin = {.manager = SKY_REGISTRY, .actor = ME, .slot = SKY_PROFILE};
                CandidateIdentity guest = {.rows = SKY_ROW,
                                           .actor = REMOTE,
                                           .handle = 2,
                                           .data = SKY_PROFILE,
                                           .data_id = 1,
                                           .controller = {.control = 0x32000,
                                                          .effective = 0x32000,
                                                          .local_effective = 0x42000}};
                TandemState s = {.positioned = true};
                c.report = posture_log;
                c.state = &s;
                c.pin = &pin;
                c.guest = &guest;
                c.read = tempo_read;
                c.send = send_frame;
                c.down = c.linked = c.synced = c.world = c.engine = true;
                c.peer_down = false;
                U64(SKY_REGISTRY, 0xa5a0, ME);
                U64(SKY_REGISTRY, 0x6550, SKY_ROW);
                U64(REMOTE, 8, 2);
                U64(REMOTE, 16, SKY_ROW + 32);
                U64(SKY_ROW, 32, REMOTE);
                U8(SKY_ROW + 32, 8, 4);
                U8(SKY_ROW + 32, 10, 0);
                U64(REMOTE, 0x4700, SKY_PROFILE);
                U8(REMOTE, 0x3b2, 1);
                U8(REMOTE, 0x364, mode == 2);
                U32(REMOTE, 0x18c, -2);
                nr_open(&bus, 91, time_now);
                unsigned before = writes[0], calls = tempo_calls;
                unsigned pieces = writes[1] + writes[2] + writes[3];
                body_receipts = body_busy = body_oldest = post_static = post_changes = renewals =
                    rate_full = rate_slow = 0;
                for (unsigned i = 0; i < 4 * rates[hz]; i++) {
                    unsigned elapsed = i * 1000 / rates[hz];
                    now = c.now = 1000 + elapsed;
                    uint64_t sample = 90000 + elapsed;
                    CPose pose = {
                        .q = {0, 0, 0, 32767}, .flags = CP_HERE | CP_VISITOR, .clock = i + 1};
                    CHECK(cp_append(&path, &pose, 1, 2, sample, c.now));
                    bool switched = (mode == 6 || mode == 7) && elapsed >= 1650 && elapsed < 2050;
                    c.down = mode != 6 || !switched;
                    s.candidate_xyz[2] = 150000 + (int32_t)elapsed * 68;
                    /* The first case keeps moving and firing normally; the
                       next stalls. Fixed-rate, stale and no-follow controls
                       cannot authorize gait retries. A busy native graph owns
                       the queue until release. */
                    U32(REMOTE + BODY, 0x14, (mode == 5 && elapsed < 265) ? 2 : -1);
                    U32(REMOTE, 0x190, -2);
                    U32(REMOTE, 0x188, (!i || mode == 2) ? 30 : 0);
                    if (mode == 0 || mode == 5)
                        tempo_clock = (float)elapsed * .001f;
                    events = 0;
                    cg_capture(&c, &tx);
                    for (unsigned n = 0; n < events; n++) {
                        CHECK(sizes[n] && logbook[n].change[0].group == CG_BODY);
                        bool periodic = type[n] == CP_REFERENCE;
                        if (elapsed > 3500)
                            continue;
                        CPulse row = {.n = 1, .change = {logbook[n].change[0]}};
                        TcHead h = {.kind = (uint16_t)type[n],
                                    .bytes = 4 + sizeof(CAction),
                                    .reliable = !periodic,
                                    .sample_ms = mode == 8 ? 90000 : sample};
                        uint64_t due = buffered ? cp_translate(&path, sample, c.now)
                                                      + cp_buffer(&path) + (periodic ? 25u : 0u)
                                                : c.now;
                        CHECK(cg_receive(&c, &rx, &h, &row, due));
                    }
                    watch_body(&p, &c, &rx, mode != 4 && !switched, mode != 3, demand_tick);
                    CHECK(!rx.watching == (mode == 2 || mode == 3 || mode == 4 || switched));
                    cg_observe(&rx, c.down ? 1u + (mode == 6 && elapsed >= 2050) : 0u, c.now);
                    cg_apply(&c, &rx, &bus, 91);
                    poll_all(&bus);
                    /* Deliberately split one submit and read across a reporting
                       boundary. Reset only counters, not the tracked exposure. */
                    if (i % 13 == 0 || rx.staging.n)
                        watch_report(&p, &c, &rx);
                }
                watch_report(&p, &c, &rx);
                unsigned expected = mode == 6 ? 2 : mode == 1 || mode == 7;
                if (body_receipts != 1 + expected || writes[0] != before + 1 + expected
                    || renewals != expected)
                    fprintf(stderr,
                            "hz%u mode%u body%u wrote%u renew%u rx%u busy%u refused%u count%u "
                            "still%u\n",
                            rates[hz], mode, body_receipts, writes[0] - before, renewals, rx.rx[0],
                            body_busy, rx.refused, rx.count, post_static);
                CHECK(body_receipts == 1 + expected && writes[0] == before + 1 + expected
                      && renewals == expected);
                CHECK(pieces == writes[1] + writes[2] + writes[3] && rx.rx[0] == 1 && !rx.count
                      && !rx.staging.n);
                CHECK((mode == 0 || mode == 5) ? (post_changes > 20 && !post_static)
                                               : (!post_changes && post_static > 10));
                CHECK(mode == 5 ? (body_busy && body_oldest >= (buffered ? 217u : 265u)
                                   && body_oldest < 320)
                                : !body_busy);
                CHECK(tempo_calls - calls == ((mode == 2 || mode == 3) ? 0 : 4 * rates[hz]));
                CHECK(mode == 3 ? (!rate_slow && !rate_full)
                                : rate_slow + rate_full == 4 * rates[hz]);
                cg_detach(&rx);
                trials++;
            }
    tempo_image = SKY_IMAGE;
    tempo_actor = SKY_ACTOR;
    printf("PASS spectator playback: %u integrated clock/queue/receipt runs at 24-120Hz; "
           "independent KO, buffered and duplicate samples.\n",
           trials);
}
