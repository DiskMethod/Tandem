/* Use the real foreground rank on either role. Nothing at F9 may
   dereference an actor, ask for a faster tick or send another packet. */
static struct {
    unsigned rows, travel;
    uint64_t id, measured, shown;
} snapshot;

static void wm_row(const char *name, int64_t tag, int64_t id, int64_t value) {
    CHECK(tag == 0x80000003u && id > 0 && value >= 0);
    if (!strcmp(name, "mark.travel")) {
        CHECK(snapshot.rows == 2 && (uint64_t)id == snapshot.id && !snapshot.travel);
        CHECK(!value);
        snapshot.travel++;
        return;
    }
    CHECK(snapshot.rows < 2);
    if (!snapshot.rows) {
        CHECK(!strcmp(name, "mark.actor"));
        snapshot.id = (uint64_t)id;
        snapshot.measured = (uint64_t)value;
    } else {
        CHECK(!strcmp(name, "mark.render") && (uint64_t)id == snapshot.id);
        snapshot.shown = (uint64_t)value;
    }
    snapshot.rows++;
}

static void wm_final_row(const char *name, int64_t index, int64_t life, int64_t packed) {
    CHECK(!strcmp(name, "npc.motion-end") && index == (int64_t)(snapshot.id & 4095)
          && life == (uint32_t)(snapshot.id >> 12) && snapshot.rows == 2);
    uint64_t n = (uint64_t)packed;
    CHECK((n & ((1ULL << 40) - 1)) == (snapshot.shown & ((1ULL << 40) - 1))
          && ((n >> 40) & 1023) == 31 && (n >> 50) == 3980);
    snapshot.rows++;
}

static unsigned motor_rows;
static unsigned age_rows;

static void wm_gap_row(const char *name, int64_t tag, int64_t id, int64_t value) {
    CHECK(tag == 0x80000003u && id > 0 && value >= 0 && (uint64_t)id >> 44 == 498);
    CHECK(!strcmp(name, age_rows == 0   ? "mark.recent"
                        : age_rows == 1 ? "mark.render"
                                        : "mark.travel"));
    ++age_rows;
}

static void wm_motor_row(const char *name, int64_t tag, int64_t id, int64_t value) {
    CHECK(tag == 0x80000003u && id > 0 && value >= 0 && motor_rows < 4);
    if (motor_rows == 2) {
        CHECK(!strcmp(name, "mark.drive") && (uint64_t)id == snapshot.id);
        uint64_t n = (uint64_t)value;
        CHECK((n & 1023) == 200 && ((n >> 10) & 1023) == 40 && ((n >> 20) & 1023) == 100
              && ((n >> 30) & 1023) == 50 && ((n >> 40) & 127) == 78 && ((n >> 47) & 32767) == 1150
              && n >> 62);
    }
    if (motor_rows == 3) {
        uint64_t n = (uint64_t)value;
        CHECK(!strcmp(name, "mark.travel") && (uint64_t)id == snapshot.id);
        CHECK((n & 1023) == 150 && ((n >> 10) & 1023) == 100 && ((n >> 20) & 1023) == 4
              && ((n >> 30) & 1023) == 1 && ((n >> 40) & 1023) == 1 && (n >> 50) == 1);
    }
    ++motor_rows;
}

static bool wm_no_read(uintptr_t p, void *out, size_t n) {
    (void)p;
    (void)out;
    (void)n;
    CHECK(false);
    return false;
}

static void viewer_test(void) {
    for (unsigned h = 0; h < 2; h++) {
        tempo_start(h, h);
        unsigned i = ws.active[0];
        WTrack *t = w_track(i);
        memset(ws.front, 0, sizeof ws.front);
        /* Four seconds with one 80 ms observation gap. */
        uint64_t from = ctx.now;
        t->pace.sample = t->last_motion = 0;
        for (unsigned n = 0; n < 200; n++) {
            ctx.now = ws.now = w_test_time = from + n * 20;
            t->verified = t->pace.at = t->authority = ctx.now;
            i32(NPC + 0x188, 0);
            i32(NPC + 0x190, -2);
            wt_tick(&ctx);
            CHECK(t->pace.priority && t->pace.meter);
            if (n % 2 == 0 && n != 104)
                wt_sample(&ctx, t);
            if (!h) {
                wm_pose(&ctx, t, n > 0, n % 50 == 0);
                t->last_motion = ctx.now;
            }
        }
        unsigned calls = tempo_calls;
        ctx.read = wm_no_read;
        memset(&snapshot, 0, sizeof snapshot);
        ctx.report = wm_row;
        world_mark(NULL, 0x80000003u);
        world_mark(&ctx, 0);
        ctx.epoch++;
        world_mark(&ctx, 0x80000003u);
        ctx.epoch--;
        ctx.peer_scene++;
        world_mark(&ctx, 0x80000003u);
        ctx.peer_scene--;
        ctx.room++;
        world_mark(&ctx, 0x80000003u);
        ctx.room--;
        t->life++;
        world_mark(&ctx, 0x80000003u);
        t->life--;
        if (!h) {
            t->bound_to++;
            world_mark(&ctx, 0x80000003u);
            t->bound_to--;
        }
        ctx.now += 4096;
        world_mark(&ctx, 0x80000003u);
        ctx.now -= 4096;
        CHECK(!snapshot.rows);
        ctx.now += 127;
        world_mark(&ctx, 0x80000003u);
        CHECK(snapshot.rows == 2 && calls == tempo_calls && snapshot.travel == !h);
        CHECK(snapshot.id >> 44 == 127 && (snapshot.id & 4095) == i
              && (uint32_t)(snapshot.id >> 12) == wm_life(&ctx, i));
        uint64_t a = snapshot.measured, b = snapshot.shown;
        CHECK((a & 4095) > 2000 && ((a >> 12) & 4095) < 55);
        CHECK(((a >> 24) & 1023) == 200 && !((a >> 34) & 1023) && ((a >> 44) & 1023) == 80
              && a >> 54 == 99);
        CHECK((b & 1023) == (h ? 0 : 200) && ((b >> 10) & 1023) == (h ? 0 : 199)
              && ((b >> 20) & 1023) == (h ? 0 : 4));
        CHECK(((b >> 30) & 1023) == (h ? 0 : 20) && ((b >> 40) & 1023) == 20 && (b >> 50) == 3980);
        /* Same sample ages out of the receiving foreground before F9.
           A replacement, dead/retired or unswept unit cannot inherit it. */
        uint64_t prior_tick = ws.now;
        unsigned meter = t->pace.meter;
        t->pace.meter = 0;
        ctx.now = ws.now = prior_tick + 498;
        ctx.report = wm_gap_row;
        age_rows = 0;
        ++ws.sweep;
        world_mark(&ctx, 0x80000003u);
        --ws.sweep;
        t->last_summary = wm_life(&ctx, i);
        world_mark(&ctx, 0x80000003u);
        t->last_summary = 0;
        t->terminal = true;
        world_mark(&ctx, 0x80000003u);
        t->terminal = false;
        ++t->life;
        world_mark(&ctx, 0x80000003u);
        --t->life;
        ctx.now += 103;
        world_mark(&ctx, 0x80000003u);
        ctx.now -= 103;
        CHECK(!age_rows);
        world_mark(&ctx, 0x80000003u);
        CHECK(age_rows == (h ? 2 : 3) && !t->pace.meter && tempo_calls == calls);
        ws.now = prior_tick;
        ctx.now = prior_tick + 127;
        t->pace.meter = (uint8_t)meter;
        ctx.report = wm_row;
        if (!h) {
            /* Separate receipt from an AP-zero edge. At no point
               can diagnostic sampling itself grant a cadence slot. */
            WFrontLog *q = ws.front + t->pace.meter - 1;
            t->pace.priority = false;
            ctx.now -= 127;
            for (unsigned k = 0; k < 200; k++)
                wm_offer(&ctx, i,
                         (k % 2 ? (WD_GAIT_SEEN | WD_UPDATE_SEEN) : 0)
                             | (k % 4 ? 0 : WD_STOCK_SEEN),
                         k == 3 ? 78 : 50, k % 5 == 0, k % 4 != 0, k ? 1.15 * 1.15 : 1.);
            /* Same pre-read positions and analytic curve, not the
               requested setter result. Exclude small, stale and warp. */
            const float here[] = {0, 1, 1, 0, 4, 4, 4, 4}, path[] = {0, 1, 2, 3, 4, 4, 61, 62};
            uint64_t at = ctx.now;
            for (unsigned k = 0; k < 8; k++) {
                q->at = ctx.now = at - 200 + k * 16 + (k == 7 ? 70 : 0);
                wm_travel(&ctx, t, (float[]){0, here[k], 0}, (float[]){0, path[k], 0});
            }
            q->at = ctx.now = at;
            CHECK(q->current.offered == 200 && !t->pace.priority);
            ctx.now += 127;
            motor_rows = 0;
            ctx.report = wm_motor_row;
            world_mark(&ctx, 0x80000003u);
            CHECK(motor_rows == 4 && calls == tempo_calls);
        }
        /* A mark made after the kill can use the last four seconds
           of that exact life without sampling a retired object. */
        WFrame end = {.flags = W_DRAINED, .lifetime = (uint32_t)(snapshot.id >> 12)};
        ctx.report = wm_final_row;
        ++end.lifetime;
        wm_departed(&ctx, i, &end);
        --end.lifetime;
        end.health = 1;
        wm_departed(&ctx, i, &end);
        end.health = 0;
        end.flags = W_ACTIVE;
        wm_departed(&ctx, i, &end);
        end.flags = W_HIDDEN | W_DEFEAT;
        wm_departed(&ctx, i, &end);
        CHECK(!t->last_summary && snapshot.rows == 2);
        end.flags = h ? W_DRAINED : W_DEFEAT;
        wm_departed(&ctx, i, &end);
        CHECK(t->last_summary == end.lifetime && snapshot.rows == 3);
        end.flags = W_DEFEAT;
        wm_departed(&ctx, i, &end);
        CHECK(snapshot.rows == 3 && tempo_calls == calls);
        t->last_summary = 0;
        ctx.now += 4000;
        wm_departed(&ctx, i, &end);
        CHECK(snapshot.rows == 3);
        ctx.now -= 4000;
        ctx.report = NULL;
        ctx.read = get;
    }
    /* Stable highest-first insertion, including a full list and ties. */
    for (unsigned limit = 1; limit <= WR_LIMIT; limit++) {
        WRLine q = {0};
        for (unsigned i = 0; i < 180; i++)
            wr_insert(&q, i, i % 9, limit);
        CHECK(q.count == limit);
        for (unsigned k = 0; k < limit; k++) {
            CHECK(q.next[k].rank == 8 - k / 20);
            CHECK(q.next[k].key == q.next[k].rank + 9 * (k % 20));
        }
    }
    puts("Viewer F9: two sample windows, both roles, bounded rows, matching lifetimes, no "
         "additional reads; receiver order verified.");
}
