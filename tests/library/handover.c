/* Linked to the portable story fixtures. Every tested outcome is produced
   by story_read_capture, not manually constructed in a storage test. */
#include "library/storage/shelf.h"
#include <assert.h>
#include <stdio.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
typedef struct {
    TsShelf s;
    TlPort port;
    TsPlan plan;
    TsSample sample;
    uint8_t primary[120], backup[120];
    uint64_t time;
    const StoryCapture *seen;
    unsigned change;
} TestPilot;

static const PointID run = {{12, 34}};

static bool hash(const void *p, size_t n, uint8_t out[32]) {
#ifdef __APPLE__
    return n <= UINT32_MAX && CC_SHA256(p, (CC_LONG)n, out) != NULL;
#else
    return SHA256(p, n, out) != NULL;
#endif
}

static uint64_t clock_ms(void *p) {
    return ((TestPilot *)p)->time;
}

static TsSlot slot(void *ctx, uint32_t n) {
    return ((TestPilot *)ctx)->sample.slot == n ? TSLOT_VALID : TSLOT_INVALID;
}

static void send(TestPilot *t, const StoryCapture *e) {
    tl_observe_return(&t->port, run, t->sample.slot, e, t->time);
}

static bool observe(void *ctx, TsSample *out) {
    TestPilot *t = ctx;
    *out = t->sample;
    if (t->change == 1)
        out->generation++;
    if (t->change == 2)
        t->time += 751;
    if (t->change == 3) {
        send(t, NULL);
        send(t, t->seen);
    } /* departure and return */
    if (t->change == 4) {
        atomic_store(&t->port.exchanging, true);
        send(t, t->seen);
        atomic_store(&t->port.exchanging, false);
    }
    if (t->change == 5) {
        StoryCapture next = *t->seen;
        next.host_epoch++;
        send(t, &next);
        send(t, t->seen);
    }
    if (!t->change) {
        t->time += 350;
        send(t, t->seen);
    }
    return true;
}

static void record(TestPilot *t, unsigned op) {
    TlRequest q = {.magic = TL_MAGIC,
                   .op = op,
                   .session = t->s.pilot.session,
                   .id = run,
                   .serial = t->s.serial + 1,
                   .page = op == TL_BOUND};
    if (op == TL_ADVANCE) {
        q.book = t->seen->book;
        q.mission = t->seen->mission;
    }
    memcpy(q.owner, t->s.pilot.local, 32);
    TlResponse r;
    assert(tl_submit(&t->port, &q) && ts_shelf_service(&t->s, &t->port) && tl_collect(&t->port, &r)
           && r.code == TL_OK);
}

static const PointID stranded = {{76, 12, 7}};

static bool fixed(void *c, TsSample *out) {
    *out = *(const TsSample *)c;
    return true;
}

static void prepare(TestPilot *t, int side, const StoryCapture *seen, bool orphan) {
    *t = (TestPilot){.time = 1500, .seen = seen};
    sqlite3 *db;
    assert(sqlite3_open("", &db) == SQLITE_OK);
    TsAccount a = {.content = td_content_stamp(),
                   .owner = {91 + side},
                   .local = {5 + side},
                   .session = {{11 + side}},
                   .context = t,
                   .slot = slot,
                   .hash = hash};
    assert(ts_shelf_open(&t->s, db, &a));
    TDSelection choice = {TDP_MATCH, a.content};
    assert(ts_shelf_connect(&t->s, &choice, &t->port));
    t->sample = (TsSample){.owner = {91 + side},
                           .campaign = run,
                           .generation = 14 + side,
                           .slot = side ? 7 : 2,
                           .book = seen->book,
                           .settled = true,
                           .valid = true,
                           .idle = true};
    TsExisting row = {.card = {.id = run,
                               .flags = TL_INITIALIZED | TL_STARTED,
                               .slot = t->sample.slot,
                               .name = "RAVENS",
                               .wing = "Pilot",
                               .mate = {92 - side}}};
    memcpy(row.gameplay, a.content.gameplay, 32);
    memcpy(row.owner, a.owner, 32);
    assert(ts_shelf_import(&t->s, &row, 1));
    record(t, TL_SELECT);
    record(t, TL_BOUND);
    record(t, TL_ENTERED);
    send(t, seen);
    assert(ts_plan_capture(&t->s, &t->port, t->time, &t->plan) == TS_WAIT);
    if (orphan) {
        assert(seen->rollover);
        StoryCapture earlier = {.book = {.cycle = 1, .cleared = 1, .available = 2},
                                .mission = td_mission_at(0)};
        t->seen = &earlier;
        record(t, TL_ADVANCE);
        TsReceipt old = {.campaign = run,
                         .receipt = stranded,
                         .book = earlier.book,
                         .mission = earlier.mission,
                         .content = a.content};
        TsSample stale = t->sample;
        stale.book = earlier.book;
        TsCapture one = {.main = {"old", 3},
                         .backup = {"other", 5},
                         .before = stale,
                         .after = fixed,
                         .context = &stale};
        assert(hash(one.main.data, one.main.bytes, one.main_digest)
               && hash(one.backup.data, one.backup.bytes, one.backup_digest)
               && ts_stage(&t->s, &old, &one));
        t->seen = seen;
    }
    record(t, TL_ADVANCE);
    assert(ts_plan_capture(&t->s, &t->port, t->time, &t->plan)
           == (orphan ? TS_NEED_PEER_COPY : TS_PLANNED));
}

static TsProof copy_to_database(TestPilot *t) {
    memset(t->primary, t->sample.slot, sizeof t->primary);
    memset(t->backup, t->sample.slot + 1, sizeof t->backup);
    TsCapture source = {.main = {t->primary, sizeof t->primary},
                        .backup = {t->backup, sizeof t->backup},
                        .before = t->sample,
                        .after = observe,
                        .context = t};
    assert(hash(source.main.data, source.main.bytes, source.main_digest));
    assert(hash(source.backup.data, source.backup.bytes, source.backup_digest));
    TsProof proof;
    for (t->change = 1; t->change <= 5; t->change++) {
        send(t, t->seen);
        assert(ts_plan_capture(&t->s, &t->port, t->time, &t->plan) == TS_PLANNED);
        assert(!ts_capture_return(&t->s, &t->port, &t->plan, &source, clock_ms, t));
        assert(!ts_proof(&t->s, t->plan.key.receipt, &proof));
    }
    t->change = 0;
    send(t, t->seen);
    assert(ts_plan_capture(&t->s, &t->port, t->time, &t->plan) == TS_PLANNED);
    assert(ts_capture_return(&t->s, &t->port, &t->plan, &source, clock_ms, t));
    assert(ts_proof(&t->s, t->plan.key.receipt, &proof) && proof.phase == TPOINT_STORED);
    return proof;
}

static void unilateral(const StoryCapture seen[2]) {
    TestPilot a, b;
    prepare(&a, 0, seen, true);
    prepare(&b, 1, seen + 1, false);
    TsProof y = copy_to_database(&b);
    assert(point_equal(a.plan.unresolved, stranded)
           && point_equal(y.key.receipt, a.plan.key.receipt));
    TsCapture src = {.main = {"new", 3},
                     .backup = {"backup", 6},
                     .before = a.sample,
                     .after = observe,
                     .context = &a};
    assert(hash(src.main.data, src.main.bytes, src.main_digest)
           && hash(src.backup.data, src.backup.bytes, src.backup_digest));
    assert(!ts_capture_return(&a.s, &a.port, &a.plan, &src, clock_ms, &a));
    assert(!ts_join_capture(&a.s, &a.port, &a.plan, &src, clock_ms, &a, a.s.pilot.owner, &y));
    TsProof wrong = y, retained;
    wrong.key.mission++;
    assert(!ts_join_capture(&a.s, &a.port, &a.plan, &src, clock_ms, &a, b.s.pilot.owner, &wrong));
    a.change = 1;
    assert(!ts_join_capture(&a.s, &a.port, &a.plan, &src, clock_ms, &a, b.s.pilot.owner, &y));
    assert(ts_proof(&a.s, stranded, &retained) && retained.phase == TPOINT_STORED);
    a.change = 0;
    assert(ts_join_capture(&a.s, &a.port, &a.plan, &src, clock_ms, &a, b.s.pilot.owner, &y));
    assert(!ts_proof(&a.s, stranded, &retained));
    TsProof x;
    assert(ts_proof(&a.s, y.key.receipt, &x) && x.phase == TPOINT_STORED);
    assert(ts_witness(&a.s, b.s.pilot.owner, &y) && ts_witness(&b.s, a.s.pilot.owner, &x));
    assert(ts_proof(&a.s, y.key.receipt, &x) && ts_proof(&b.s, x.key.receipt, &y));
    assert(ts_witness(&a.s, b.s.pilot.owner, &y) && ts_witness(&b.s, a.s.pilot.owner, &x));
    assert(ts_proof(&a.s, y.key.receipt, &x) && x.phase == TPOINT_JOINT);
    assert(ts_proof(&b.s, x.key.receipt, &y) && y.phase == TPOINT_JOINT);
    assert(sqlite3_close(a.s.db) == SQLITE_OK && sqlite3_close(b.s.db) == SQLITE_OK);
    puts("One-sided missed capture healed on a later verified transition.");
}

void exercise_storage(const StoryCapture seen[2]) {
    assert(story_same_capture(seen, seen + 1));
    if (seen->rollover)
        unilateral(seen);
    TestPilot a, b;
    prepare(&a, 0, seen, false);
    prepare(&b, 1, seen + 1, false);
    assert(point_equal(a.plan.key.receipt, b.plan.key.receipt));
    TsProof x = copy_to_database(&a), y = copy_to_database(&b);
    assert(ts_witness(&a.s, b.s.pilot.owner, &y) && ts_witness(&b.s, a.s.pilot.owner, &x));
    assert(ts_proof(&a.s, x.key.receipt, &x) && ts_proof(&b.s, y.key.receipt, &y));
    assert(x.phase == TPOINT_WITNESSED && y.phase == TPOINT_WITNESSED);
    assert(ts_witness(&a.s, b.s.pilot.owner, &y) && ts_witness(&b.s, a.s.pilot.owner, &x));
    TestPilot *pilot[] = {&a, &b};
    for (int k = 0; k < 2; k++) {
        TestPilot *t = pilot[k];
        TsProof ready;
        assert(ts_proof(&t->s, x.key.receipt, &ready) && ready.phase == TPOINT_JOINT);
        send(t, t->seen);
        assert(ts_plan_capture(&t->s, &t->port, t->time, &t->plan) == TS_ALREADY);
        assert(sqlite3_close(t->s.db) == SQLITE_OK);
    }
    puts("Two local copies, one shared receipt; stale inputs rolled back.");
}
