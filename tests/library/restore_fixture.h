#ifndef TANDEM_TEST_RESTORE_FIXTURE_H
#define TANDEM_TEST_RESTORE_FIXTURE_H
/* Non-destructive restore rehearsed with two temporary catalogs and local
   byte arrays only. No AC6, users, paths, network or game writers. */
#include "library/storage/cold.h"
#include <assert.h>
#include <stdio.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
typedef struct {
    TsSlot state;
    uint8_t a[24], b[12];
} Pair;

typedef struct {
    TsShelf shelf;
    sqlite3 *db;
    const char *dbpath;
    TsCold reader;
    TsAccount pilot;
    Pair slots[40];
    unsigned side, original, slot;
    bool unavailable, racing;
    TsSample sample;
} Host;

static const PointID run = {{55, 12, 9}};

static PointID point(unsigned i) {
    return (PointID){{i}};
}

static PointBook journal(unsigned n) {
    return (PointBook){.cleared = (1u << n) - 1, .available = 1u << n, .cycle = 1, .chapter = 1};
}

static bool hash(const void *p, size_t n, uint8_t out[32]) {
#ifdef __APPLE__
    return n <= UINT32_MAX && CC_SHA256(p, (CC_LONG)n, out) != NULL;
#else
    return SHA256(p, n, out) != NULL;
#endif
}

static bool quiet(void *ctx) {
    return !((Host *)ctx)->unavailable;
}

static TsSlot slot(void *ctx, uint32_t id) {
    return id < 40 ? ((Host *)ctx)->slots[id].state : TSLOT_UNKNOWN;
}

static bool after(void *ctx, TsSample *out) {
    Host *p = ctx;
    *out = p->sample;
    if (p->racing)
        out->generation++;
    return true;
}

static TsCapture bytes(Host *p, unsigned id, unsigned n) {
    Pair *v = p->slots + id;
    p->sample = (TsSample){.slot = id,
                           .generation = n + 100,
                           .book = journal(n),
                           .campaign = run,
                           .valid = true,
                           .settled = true,
                           .idle = true};
    memcpy(p->sample.owner, p->pilot.owner, 32);
    TsCapture cap = {.before = p->sample,
                     .after = after,
                     .context = p,
                     .main = {v->a, sizeof v->a},
                     .backup = {v->b, sizeof v->b}};
    assert(hash(v->a, sizeof v->a, cap.main_digest) && hash(v->b, sizeof v->b, cap.backup_digest));
    return cap;
}

static void expect(Host *p, unsigned op, unsigned n, unsigned code) {
    TlRequest q = {.id = run,
                   .serial = p->shelf.serial + 1,
                   .op = op,
                   .magic = TL_MAGIC,
                   .page = op == TL_BOUND,
                   .session = p->pilot.session};
    if (n) {
        q.book = journal(n);
        q.mission = td_mission_at(n - 1);
    }
    memcpy(q.owner, p->pilot.local, 32);
    TlResponse reply;
    assert(ts_shelf_request(&p->shelf, &q, &reply) && reply.code == code);
}

static void reopen(Host *p) {
    if (p->db)
        assert(sqlite3_close(p->db) == SQLITE_OK);
    assert(sqlite3_open(p->dbpath, &p->db) == SQLITE_OK);
    p->pilot.session.b[1]++;
    assert(ts_shelf_open(&p->shelf, p->db, &p->pilot));
}

static void prepare(Host *p, const char *file, unsigned side) {
    *p = (Host){.dbpath = file, .side = side, .original = side + 1};
    p->reader = (TsCold){
        .store = &p->shelf, .campaign = run, .peer = {61 + !side}, .quiet = quiet, .context = p};
    p->pilot = (TsAccount){.owner = {61 + side},
                           .local = {91 + side},
                           .content = td_content_stamp(),
                           .session = {{112}},
                           .slot = slot,
                           .context = p,
                           .hash = hash};
    p->slots[p->original].state = TSLOT_VALID;
    for (unsigned j = 1; j < 40; j++)
        if (j != p->original)
            p->slots[j].state = TSLOT_UNUSED;
    if (side)
        p->slots[1].state = TSLOT_INVALID;
    reopen(p);
    TsExisting initial = {.card = {.id = run,
                                   .mate = {61 + !side},
                                   .slot = p->original,
                                   .name = "RAVENS",
                                   .flags = TL_INITIALIZED | TL_STARTED,
                                   .wing = "Pilot"}};
    memcpy(initial.owner, p->pilot.owner, 32);
    memcpy(initial.gameplay, p->pilot.content.gameplay, 32);
    assert(ts_shelf_import(&p->shelf, &initial, 1));
    expect(p, TL_SELECT, 0, 0);
    expect(p, TL_BOUND, 0, 0);
    expect(p, TL_ENTERED, 0, 0);
}

static void store(Host *p, unsigned n) {
    Pair *t = p->slots + p->original;
    memset(t->a, 10 * p->side + n, sizeof t->a);
    memset(t->b, 50 + 10 * p->side + n, sizeof t->b);
    TsReceipt key = {
        run, point(n), point(n - 1), p->pilot.content, journal(n), td_mission_at(n - 1)};
    TsCapture sample = bytes(p, p->original, n);
    expect(p, TL_ADVANCE, n, 0);
    assert(ts_stage(&p->shelf, &key, &sample));
}

static void seed(Host *a, Host *b) {
    for (unsigned i = 1; i <= 5; i++) {
        store(a, i);
        store(b, i);
        for (int j = 0; j < 2; j++) {
            TsProof x, y;
            assert(ts_proof(&a->shelf, point(i), &x) && ts_proof(&b->shelf, point(i), &y));
            assert(ts_witness(&a->shelf, b->pilot.owner, &y)
                   && ts_witness(&b->shelf, a->pilot.owner, &x));
        }
    }
    TsVote candidate;
    assert(!ts_cold_choose(&a->reader, point(1), point(9), true, &candidate)); /* still active */
    expect(a, TL_RELEASE, 0, 0);
    expect(b, TL_RELEASE, 0, 0);
}

static inline bool save_local(void *ctx, uint32_t slot_id, TsBytes main, TsBytes backup) {
    Host *h = ctx;
    assert(slot_id > 0 && slot_id < 40 && h->slots[slot_id].state == TSLOT_UNUSED
           && slot_id != h->original && slot_id == h->slot);
    Pair *t = h->slots + slot_id;
    assert(main.bytes == sizeof t->a && backup.bytes == sizeof t->b);
    memcpy(t->a, main.data, main.bytes);
    memcpy(t->b, backup.data, backup.bytes);
    assert(t->a[0] == 1 + 10 * h->side && t->b[0] == 51 + 10 * h->side);
    t->state = TSLOT_VALID;
    return true;
}

static TsVote status(Host *h, unsigned ballot, TsMovePhase phase) {
    TsVote step;
    assert(ts_cold_status(&h->reader, point(ballot), &step, &h->slot));
    assert(step.phase == phase && h->slot != h->original
           && point_equal(step.proposal.previous, point(1)));
    return step;
}

static void vote(Host *a, Host *b, unsigned key) {
    TsVote x, y;
    assert(!ts_cold_choose(&a->reader, point(1), point(key), false, &x));
    assert(ts_cold_choose(&a->reader, point(1), point(key), true, &x));
    assert(ts_cold_choose(&b->reader, point(2), point(key), true, &y));
    assert(!ts_cold_reserve(&a->reader, &x, &x) && !ts_cold_reserve(&a->reader, &x, &y));
    assert(ts_cold_choose(&b->reader, point(1), point(key), true, &y));
    assert(ts_cold_reserve(&a->reader, &x, &y) && ts_cold_reserve(&b->reader, &y, &x));
    assert(!ts_cold_reserve(&a->reader, &x, &y));
    status(a, key, TSM_RESERVED);
    status(b, key, TSM_RESERVED);
    assert(a->slot != b->slot);
}

static inline void check_active_slot(Host *h, unsigned id, unsigned expected) {
    TlCard c;
    PointBook b;
    assert(ts_shelf_read(&h->shelf, run, &c, &b) && c.slot == id
           && b.cleared == journal(expected).cleared);
}
#endif
