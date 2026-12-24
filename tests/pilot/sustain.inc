/* Actual action writer/receiver against two independent 384-row banks.
   Send the real reliable edge once, then references to the same entry. */
static void bank384(unsigned base, unsigned row, unsigned code) {
    unsigned view = base + ROWS + 8, data = base + 0xa0000;
    U32(view, 0x44, 384);
    U64(view, 16, data);
    memset(storage + data, 0, 0x100 + 384 * 0xa0);
    U32(data, 0x100 + 0xa0, 2);
    U32(data, 0x100 + 0xa0 * row, code);
    U32(base + BODY, 0x10, base == ME ? row : 1);
    U32(base + BODY, 0x14, -1);
    U8(base + BODY, 0x38, 0);
}

static void sustained_test(Campaign *c) {
    static const struct {
        unsigned row, id, kind;
    } rows[] = {{25, 26, 14},   {221, 233, 130}, {170, 175, 37}, {89, 90, 138}, {163, 168, 7},
                {175, 180, 37}, {227, 239, 0},   {177, 182, 7},  {80, 81, 125}, {195, 200, 6}};

    static CGestures rx, tx;
    static NrBus bus;
    unsigned cases = 0;
    for (unsigned i = 0; i < sizeof rows / sizeof *rows; i++)
        for (unsigned trial = 0; trial < 12; trial++) {
            memset(&rx, 0, sizeof rx);
            memset(&tx, 0, sizeof tx);
            memset(&bus, 0, sizeof bus);
            unsigned at = rows[i].row, code = (rows[i].kind << 16) | rows[i].id;
            if (trial == 4)
                code ^= 0x40000;
            if (trial == 8) {
                at = 88;
                code = 89;
            } /* launch: not sustained */
            c->down = trial != 1;
            c->peer_down = trial == 2;
            c->synced = true;
            now = c->now += 340;
            events = 0;
            commits = 0;
            torn = false;
            c->send = send_frame;
            actor(c->image, ME);
            actor(c->image, REMOTE);
            bank384(ME, at, code);
            bank384(REMOTE, at, code);
            nr_open(&bus, 21, time_now);
            cg_capture(c, &tx);
            CHECK(events == 2 && type[0] == CP_EDGE && type[1] == CP_REFERENCE);
            CAction b = logbook[0].change[0];
            CHECK(b.group == CG_BODY && b.state == (uint16_t)code);
            stage_one(c, &rx, b, 1, false);
            cg_apply(c, &rx, &bus, 21);
            poll_all(&bus);
            now = c->now += 16;
            cg_apply(c, &rx, &bus, 21);
            CHECK(commits == 1 && rx.rx[0] == 1 && rx.gait.ordinal == 1 && !rx.staging.n);
            unsigned start = writes[0], parts = writes[1] + writes[2] + writes[3];
            rx.watching = trial != 3;
            if (trial == 5)
                U32(REMOTE + BODY, 0x14, 2);
            if (trial == 6 || trial == 7)
                U32(REMOTE + BODY, 0x10, at);
            rx.frozen = trial == 7;
            if (trial == 9)
                U8(REMOTE + BODY, 0x38, 1);
            if (trial == 10)
                U32(REMOTE + BODY, 0x10, 88);
            if (trial == 11)
                rx.retired[0] = 1;
            U32(ME + ACT, 0x1c4, 0x3fc00000);
            for (unsigned j = 0; j < 6; j++) {
                now = c->now += 300;
                cg_capture(c, &tx);
                CHECK(type[events - 1] == CP_REFERENCE);
                CAction ref = logbook[events - 1].change[0];
                CHECK(ref.ordinal == b.ordinal && ref.parameter > 15000 && ref.label == b.label);
                stage_one(c, &rx, ref, 1, true);
                cg_apply(c, &rx, &bus, 21);
                if (!j)
                    CHECK(!rx.staging.n);
                if (rx.staging.n)
                    CHECK(rx.staging.n == 1 && rx.staging.change[0].parameter == ref.parameter);
                poll_all(&bus);
                now = c->now += 16;
                cg_apply(c, &rx, &bus, 21);
            }
            unsigned restored = trial == 0 || trial == 7;
            CHECK(writes[0] == start + restored && rx.realigned == restored && rx.rx[0] == 1);
            CHECK(writes[1] + writes[2] + writes[3] == parts);
            cg_detach(&rx);
            CHECK(!rx.gait.ordinal && !rx.restored && !rx.watching);
            cases++;
        }
    printf("PASS sustained: %u observer and negative cases, one bounded motion renewal and zero "
           "repeated weapon lanes\n",
           cases);
}
