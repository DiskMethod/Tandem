/* Same transmitter and receiver that the campaign runs. Only the
   authored table memory, writer service and callback clock are synthetic. */
static bool locally_full;

static bool edge_queue(uint16_t t, const void *p, size_t n, bool reliable) {
    return !locally_full && send_frame(t, p, n, reliable);
}

static void stage_one(Campaign *c, CGestures *g, CAction e, uint32_t seq, bool periodic) {
    e.ordinal = seq;
    CPulse p = {.n = 1, .change = {e}};
    TcHead h = {.kind = periodic ? CP_REFERENCE : CP_EDGE,
                .bytes = 4 + sizeof(CAction),
                .reliable = !periodic,
                .sample_ms = now};
    CHECK(cg_receive(c, g, &h, &p, now));
}

static void lane_tests(Campaign *c, const CPulse *all) {
    CGestures g = {0};
    NrBus bus = {0};
    nr_open(&bus, 17, time_now);
    actor(c->image, REMOTE);
    torn = false;
    now = c->now += 100;
    unsigned a = cg_lane(CG_MOUNT, 26, 0), b = cg_lane(CG_PART, 45, 0);
    CHECK(all->change[22].group == CG_MOUNT && all->change[20].index == 45);
    U32(REMOTE + ITEM, 4, 1);
    stage_one(c, &g, all->change[22], 7, false);
    stage_one(c, &g, all->change[22], 8, false);
    stage_one(c, &g, all->change[20], 3, true);
    stage_one(c, &g, all->change[0], 9, false);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 2 && g.unstalled == 2 && g.deferred == 1);
    poll_all(&bus);
    now = c->now += 16;
    cg_apply(c, &g, &bus, 17);
    CHECK(g.rx[0] == 9 && g.rx[b] == 3 && !g.rx[a] && g.applied == 2);
    U32(REMOTE + ITEM, 4, -1);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 1);
    now = c->now += 100;
    poll_all(&bus);
    CHECK(bus.expired == 1 && bus.unread_serial == g.staged_serial);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.unread == 1 && g.staging.change[0].ordinal == 7);
    for (unsigned i = 7; i <= 8; i++) {
        poll_all(&bus);
        now = c->now += 16;
        cg_apply(c, &g, &bus, 17);
        CHECK(g.rx[a] == i);
    }
    CHECK(g.applied == 4 && !g.count && !g.staging.n);
    /* Channel 8 has been read but the poll never finished. An unrelated
       expiry or timeout cannot cause a second copy of an ambiguous read. */
    stage_one(c, &g, all->change[0], 10, false);
    cg_apply(c, &g, &bus, 17);
    uint8_t data[256];
    MotionDestination dst = {data, 256, 0};
    MotionReply reply;
    nr_receive(&bus, &reply, &dst, 8);
    CHECK(reply.used);
    ++bus.expired;
    now = c->now += 16;
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 1 && bus.next.mask == 0);
    now = c->now += 420;
    cg_apply(c, &g, &bus, 17);
    stage_one(c, &g, all->change[0], 10, true);
    cg_apply(c, &g, &bus, 17);
    CHECK(!bus.next.mask && g.uncertain == 1 && g.applied == 4);
    poll_all(&bus);
    cg_detach(&g);
    /* A continuously changing set of low indices must not starve a high
       one. Eight complete 20-part generations fit within ten reads. */
    for (unsigned t = 0; t < 12; t++) {
        if (t < 8) {
            CPulse p = {.n = 20};
            for (unsigned j = 0; j < 20; j++) {
                p.change[j] = all->change[j + 1];
                p.change[j].ordinal = t + 1;
            }
            TcHead h = {.kind = CP_EDGE, .bytes = 4 + 20 * sizeof(CAction), .reliable = 1};
            CHECK(cg_receive(c, &g, &h, &p, now));
        }
        cg_apply(c, &g, &bus, 17);
        poll_all(&bus);
        now = c->now += 16;
        if (t == 3)
            CHECK(g.rx[b] >= 2);
    }
    CHECK(g.applied == 164 && g.rx[b] == 8 && !g.count);
    /* On queue pressure evict periodic snapshots before true edges. */
    for (unsigned j = 0; j < CG_QUEUE; j++)
        stage_one(c, &g, all->change[0], j + 1, j == 12);
    stage_one(c, &g, all->change[0], 100, false);
    stage_one(c, &g, all->change[0], 101, true);
    CHECK(g.count == CG_QUEUE && g.dropped == 2 && g.waiting[0].pulse.change[0].ordinal == 1);
    for (unsigned j = 0; j < CG_QUEUE; j++)
        CHECK(!g.waiting[j].periodic);
    cg_detach(&g);
    stage_one(c, &g, all->change[0], 71, false);
    cg_apply(c, &g, &bus, 17);
    CHECK(bus.next.mask);
    unsigned before = commits;
    atomic_store(&bus.retired, g.serial);
    cg_detach(&g);
    poll_all(&bus);
    CHECK(commits == before);
    stage_one(c, &g, all->change[0], 72, false);
    cg_apply(c, &g, &bus, 17);
    CHECK(bus.next.mask);
    atomic_store(&bus.retired, g.serial);
    cg_detach(&g);
    stage_one(c, &g, all->change[0], 73, false);
    cg_apply(c, &g, &bus, 17);
    poll_all(&bus);
    now = c->now += 15;
    cg_apply(c, &g, &bus, 17);
    CHECK(g.rx[0] == 73 && commits == before + 1);
    /* A cell rebase is not an actor change. Do not re-enter a body
       attack or a mounted part if its receipt is ambiguous. */
    stage_one(c, &g, all->change[22], 9, false);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 1 && !nr_available(&bus, 17, g.serial + 1));
    atomic_store(&bus.retired, g.serial);
    cg_rebase(c, &g, &bus);
    CHECK(g.rx[0] == 73 && g.retired[a] == 9 && !g.count && !g.staging.n);
    CHECK(nr_available(&bus, 17, g.serial + 1));
    stage_one(c, &g, all->change[0], 73, true);
    stage_one(c, &g, all->change[22], 9, true);
    cg_apply(c, &g, &bus, 17);
    poll_all(&bus);
    CHECK(commits == before + 1 && !g.count);
    stage_one(c, &g, all->change[22], 10, false);
    cg_apply(c, &g, &bus, 17);
    poll_all(&bus);
    atomic_store(&bus.retired, g.serial);
    cg_rebase(c, &g, &bus);
    CHECK(commits == before + 2 && g.rx[a] == 10 && g.rx[0] == 73);
    /* No new encoder calls while an unread batch occupies the slot.
       Releasing it does not retransmit an indeterminate action. */
    stage_one(c, &g, all->change[22], 11, false);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 1 && bus.next.mask);
    unsigned encoded = writes[CG_MOUNT], refused = g.refused;
    now = c->now += 401;
    for (unsigned j = 0; j < 6; j++) {
        stage_one(c, &g, all->change[22], 12, true);
        cg_apply(c, &g, &bus, 17);
        now = c->now += 25;
    }
    CHECK(writes[CG_MOUNT] == encoded && g.refused == refused && g.backpressure == 6);
    poll_all(&bus);
    cg_apply(c, &g, &bus, 17);
    poll_all(&bus);
    now = c->now += 16;
    cg_apply(c, &g, &bus, 17);
    CHECK(g.rx[a] == 12 && writes[CG_MOUNT] == encoded + 1 && commits == before + 3);
    atomic_store(&bus.busy, 1);
    CHECK(!nr_available(&bus, 17, g.serial + 1));
    atomic_store(&bus.busy, 0);
    /* A newer observation of the same long-blocked weapon action may
       not buy it another 360 ms. The next real entry must still work. */
    CAction old = all->change[22];
    old.age4 = 91;
    CPulse stale = {.n = 1, .change = {old}};
    stale.change[0].ordinal = 13;
    TcHead edge = {.kind = CP_EDGE, .bytes = 4 + sizeof(CAction), .reliable = 1};
    CHECK(!cg_receive(c, &g, &edge, &stale, now));
    stage_one(c, &g, old, 13, true);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.aged_out == 1 && g.retired[a] == 13 && g.rx[a] == 12 && !g.staging.n);
    stage_one(c, &g, all->change[22], 13, false);
    old.age4 = 90;
    stage_one(c, &g, old, 14, true);
    cg_apply(c, &g, &bus, 17);
    CHECK(g.staging.n == 1 && g.staging.change[0].ordinal == 14);
    poll_all(&bus);
    now = c->now += 16;
    cg_apply(c, &g, &bus, 17);
    CHECK(g.rx[a] == 14 && g.aged_out == 1);
    cg_detach(&g);
    /* Failed local admission is retried promptly. Old views, stale
       claims and accepted edges do not use the retry lane. */
    actor(c->image, ME);
    events = 0;
    c->send = edge_queue;
    locally_full = true;
    cg_capture(c, &g);
    CHECK(!events && g.backlog == 1);
    locally_full = false;
    now = c->now += 10;
    cg_capture(c, &g);
    CHECK(events == 2 && g.reposted == 1 && type[0] == CP_EDGE && type[1] == CP_REFERENCE);
    locally_full = true;
    U32(ME + ARM, 0, 3);
    now = c->now += 10;
    cg_capture(c, &g);
    CHECK(g.backlog == 1);
    now = c->now += 100;
    locally_full = false;
    cg_capture(c, &g);
    CHECK(g.abandoned == 1 && g.reposted == 1 && !g.backlog && events == 2);
    puts("PASS D6 independent actions, per-slot order, expiration custody, fair overflow and "
         "admission retry");
}
