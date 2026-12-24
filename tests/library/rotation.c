/* Disposable databases only. All file images are generated locally. The
   test runner starts a fresh child for every crash boundary. */
#include "library/storage/shelf.h"
#include <stdlib.h>
#include <stdio.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
#define CHECK(x)                                               \
    do {                                                       \
        if (!(x)) {                                            \
            fprintf(stderr, "snapshot:%d %s\n", __LINE__, #x); \
            exit(1);                                           \
        }                                                      \
    } while (0)

typedef struct {
    sqlite3 *db;
    TsShelf shelf;
    TsSample sample;
    uint8_t *main, *backup;
    size_t length;
    int side, rule;
    unsigned reads;
} Fixture;

static PointID token(unsigned n) {
    return (PointID){{n & 255, n >> 8}};
}

static bool digest(const void *p, size_t n, uint8_t h[32]) {
#ifdef __APPLE__
    return n <= UINT32_MAX && CC_SHA256(p, (CC_LONG)n, h) != NULL;
#else
    return SHA256(p, n, h) != NULL;
#endif
}

static unsigned slot_of(int side) {
    return side ? 9 : 1;
}

static TsSlot check_slot(void *p, uint32_t slot) {
    Fixture *f = p;
    return slot == slot_of(f->side) ? TSLOT_VALID : TSLOT_INVALID;
}

static bool observe(void *p, TsSample *o) {
    Fixture *v = p;
    *o = v->sample;
    switch (v->rule) {
        case 0:
            return true;
        case 1:
            o->idle = false;
            return true;
        case 2:
            o->slot++;
            return true;
        case 3:
            o->generation++;
            return true;
        case 4:
            o->book.chapter++;
            return true;
        case 5:
            o->campaign.b[1] ^= 1;
            return true;
        case 6:
            o->valid = false;
            return true;
        case 7:
            o->settled = false;
            return true;
        case 8:
            return false;
        case 9:
            _Exit(73); /* inside write transaction, before commit, bypass teardown */
        case 10:
            o->owner[1] ^= 1;
            return true;
        default:
            return false;
    }
}

static PointBook journal(unsigned step) {
    return (PointBook){.cleared = (UINT64_C(1) << step) - 1,
                       .available = UINT64_C(1) << step,
                       .cycle = step == 7 ? 2u : 1u,
                       .chapter = 5};
}

static unsigned mission(unsigned step) {
    return step == 7 ? 6010 : td_mission_at(step - 1);
}

static TsReceipt descriptor(unsigned step) {
    return (TsReceipt){.campaign = token(94),
                       .receipt = token(step),
                       .previous = token(step - 1),
                       .book = journal(step),
                       .content = td_content_stamp(),
                       .mission = mission(step)};
}

static void tell(Fixture *v, unsigned op, PointBook b, unsigned m, unsigned expected) {
    TsAccount *a = &v->shelf.pilot;
    TlRequest q = {.magic = TL_MAGIC,
                   .op = op,
                   .session = a->session,
                   .id = token(94),
                   .page = op == TL_BOUND,
                   .serial = v->shelf.serial + 1,
                   .book = b,
                   .mission = m};
    memcpy(q.owner, a->local, 32);
    TlResponse r;
    CHECK(ts_shelf_request(&v->shelf, &q, &r) && r.code == expected);
    if (!expected)
        CHECK(r.selected.slot == slot_of(v->side));
}

static void open_fixture(Fixture *v, const char *path, int side, bool seed) {
    *v = (Fixture){.side = side};
    CHECK(sqlite3_open(path, &v->db) == SQLITE_OK);
    TsAccount account = {.owner = {side + 20},
                         .local = {side + 55},
                         .session = token(side + 102),
                         .slot = check_slot,
                         .context = v,
                         .hash = digest,
                         .content = td_content_stamp()};
    CHECK(ts_shelf_open(&v->shelf, v->db, &account));
    if (seed) {
        TsExisting one = {.card = {.id = token(94),
                                   .mate = {(!side) + 20},
                                   .slot = slot_of(side),
                                   .flags = TL_STARTED | TL_INITIALIZED,
                                   .name = "RAVENS",
                                   .wing = "Wingmate"},
                          .book = journal(1),
                          .recency = 700000000};
        memcpy(one.gameplay, account.content.gameplay, 32);
        CHECK(!ts_shelf_import(&v->shelf, &one, 1));
        memcpy(one.owner, account.owner, 32);
        TsExisting bad[2] = {one, one};
        CHECK(!ts_shelf_import(&v->shelf, bad, 2));
        CHECK(ts_shelf_import(&v->shelf, &one, 1));
        CHECK(!ts_shelf_import(&v->shelf, &one, 1));
    }
    tell(v, TL_SELECT, (PointBook){0}, 0, TL_OK);
    tell(v, TL_BOUND, (PointBook){0}, 0, TL_OK);
    tell(v, TL_ENTERED, (PointBook){0}, 0, TL_OK);
}

static void close_fixture(Fixture *v) {
    CHECK(sqlite3_close(v->db) == SQLITE_OK);
    free(v->main);
    free(v->backup);
}

static TsCapture capture(Fixture *v, unsigned step, size_t length) {
    TsReceipt key = descriptor(step);
    tell(v, TL_ADVANCE, key.book, key.mission, TL_OK);
    v->sample = (TsSample){.slot = slot_of(v->side),
                           .generation = step + 92,
                           .campaign = key.campaign,
                           .book = key.book,
                           .idle = true,
                           .settled = true,
                           .valid = true};
    memcpy(v->sample.owner, v->shelf.pilot.owner, 32);
    free(v->main);
    free(v->backup);
    v->length = length;
    v->main = malloc(length);
    v->backup = malloc(length);
    CHECK(v->main && v->backup);
    memset(v->main, step + 10 * v->side, length);
    memset(v->backup, step + 30 + 10 * v->side, length);
    TsCapture q = {.main = {v->main, length},
                   .backup = {v->backup, length},
                   .before = v->sample,
                   .after = observe,
                   .context = v};
    CHECK(digest(v->main, length, q.main_digest) && digest(v->backup, length, q.backup_digest));
    return q;
}

static void stage(Fixture *v, unsigned step, size_t length) {
    TsReceipt key = descriptor(step);
    TsCapture q = capture(v, step, length);
    CHECK(ts_stage(&v->shelf, &key, &q));
}

static void history(Fixture *v, int latest) {
    PointID ids[POINT_LIMIT];
    size_t n;
    CHECK(ts_history(&v->shelf, ids, &n)
          && n == (unsigned)(latest < POINT_LIMIT ? latest : POINT_LIMIT));
    for (unsigned j = 0; j < n; j++)
        CHECK(point_equal(ids[j], token(latest - j)));
}

static TsProof check_phase(Fixture *v, unsigned step, TsPhase phase) {
    TsProof p;
    CHECK(ts_proof(&v->shelf, token(step), &p) && p.phase == phase);
    return p;
}

static PointDisplay displayed(Fixture *a, Fixture *b, unsigned count, unsigned issues) {
    PointID ids[POINT_LIMIT];
    size_t n = 0;
    CHECK(ts_history(&b->shelf, ids, &n));
    PointDisplay d = {0};
    unsigned bad = 0;
    CHECK(!ts_shared_display(&a->shelf, a->shelf.pilot.owner, ids, &d, &bad) && !d.count);
    CHECK(ts_shared_display(&a->shelf, b->shelf.pilot.owner, ids, &d, &bad) && d.count == count
          && bad == issues && !d.flags && !d.listed);
    for (size_t j = 0; j < count; j++) {
        CHECK(strlen(d.rows[j].when) == 14);
        CHECK(d.rows[j].cycle == 1 || d.rows[j].cycle == 2);
    }
    return d;
}

static void damaged_metadata(Fixture *a, Fixture *b) {
    PointID heads[POINT_LIMIT];
    size_t n = 0;
    unsigned bad;
    PointDisplay d;
    CHECK(ts_history(&a->shelf, heads, &n) && n == 5);
    heads[1] = heads[0];
    CHECK(!ts_shared_display(&b->shelf, a->shelf.pilot.owner, heads, &d, &bad) && !d.count);
    CHECK(sqlite3_exec(
              a->db,
              "BEGIN;UPDATE copies SET mission=mission+1 WHERE n=(SELECT max(n) FROM copies)", 0, 0,
              0)
          == SQLITE_OK);
    TsProof proof;
    CHECK(!ts_proof(&a->shelf, token(5), &proof));
    CHECK(ts_history(&a->shelf, heads, &n) && n == 4 && point_equal(heads[0], token(4)));
    CHECK(displayed(a, b, 4, 1).rows[0].last == 4);
    CHECK(sqlite3_exec(a->db, "ROLLBACK", 0, 0, 0) == SQLITE_OK);
    history(a, 5);
}

static bool visit(void *p, TsBytes main, TsBytes bak) {
    Fixture *f = p;
    f->reads++;
    return main.bytes == bak.bytes && main.bytes == 30819552
           && ((const uint8_t *)main.data)[0] == 7 + 10 * f->side
           && ((const uint8_t *)bak.data)[bak.bytes - 1] == 37 + 10 * f->side;
}

static void witness(Fixture *a, Fixture *b, const TsProof *p) {
    CHECK(ts_witness(&a->shelf, b->shelf.pilot.owner, p));
}

static void duet(Fixture *a, Fixture *b, unsigned step, bool interrupt) {
    TsProof pa = check_phase(a, step, TPOINT_STORED), pb = check_phase(b, step, TPOINT_STORED);
    history(a, step - 1);
    history(b, step - 1);
    TsProof wrong = pb;
    wrong.key.content.gameplay[0] ^= 1;
    CHECK(!ts_witness(&a->shelf, b->shelf.pilot.owner, &wrong));
    wrong = pb;
    wrong.key.book.chapter++;
    CHECK(!ts_witness(&a->shelf, b->shelf.pilot.owner, &wrong));
    wrong = pb;
    wrong.key.campaign.b[0] ^= 1;
    CHECK(!ts_witness(&a->shelf, b->shelf.pilot.owner, &wrong));
    CHECK(!ts_witness(&a->shelf, a->shelf.pilot.owner, &pb));
    witness(a, b, &pb);
    witness(a, b, &pb);
    witness(b, a, &pa);
    history(a, step - 1);
    history(b, step - 1);
    CHECK(!ts_inspect_copy(&a->shelf, token(step), visit, a) && !a->reads);
    pa = check_phase(a, step, TPOINT_WITNESSED);
    pb = check_phase(b, step, TPOINT_WITNESSED);
    witness(a, b, &pb);
    history(a, step);
    history(b, step - 1);
    if (interrupt)
        _Exit(75);
    witness(b, a, &pa);
    history(b, step);
}

static void step_failed_capture(Fixture *v) {
    TsReceipt k = descriptor(6);
    TsCapture c = capture(v, 6, 1000);
    for (v->rule = 1; v->rule <= 8; v->rule++)
        CHECK(!ts_stage(&v->shelf, &k, &c));
    v->rule = 10;
    CHECK(!ts_stage(&v->shelf, &k, &c));
    v->rule = 0;
    c.main_digest[0] ^= 1;
    CHECK(!ts_stage(&v->shelf, &k, &c));
    c.main_digest[0] ^= 1;
    k.previous = token(3);
    CHECK(!ts_stage(&v->shelf, &k, &c));
    history(v, 5);
}

int main(int argc, char **argv) {
    CHECK(argc == 4);
    Fixture a, b;
    int mode = atoi(argv[1]);
    open_fixture(&a, argv[2], 0, mode == 0);
    open_fixture(&b, argv[3], 1, mode == 0);
    switch (mode) {
        case 0:
            for (unsigned step = 1; step <= 5; step++) {
                stage(&a, step, 400);
                stage(&b, step, 400);
                duet(&a, &b, step, false);
            }
            step_failed_capture(&a);
            break;
        case 1: /* hot rollback journal with bytes spilled to disk */
            a.rule = 9;
            stage(&a, 6, 4 * 1024 * 1024);
            CHECK(false);
            break;
        case 2: {
            TsProof none;
            history(&a, 5);
            history(&b, 5);
            damaged_metadata(&a, &b);
            CHECK(!ts_proof(&a.shelf, token(6), &none));
            stage(&a, 6, 400);
            _Exit(74);
        }
        case 3: {
            TsProof p = check_phase(&a, 6, TPOINT_STORED);
            CHECK(!ts_witness(&b.shelf, a.shelf.pilot.owner, &p));
            history(&a, 5);
            history(&b, 5);
            stage(&b, 6, 600);
            duet(&a, &b, 6, true);
            break;
        }
        case 4: {
            history(&a, 6);
            history(&b, 5);
            CHECK(point_equal(displayed(&a, &b, 4, 0).rows[0].id, token(5)));
            CHECK(point_equal(displayed(&b, &a, 4, 0).rows[0].id, token(5)));
            TsProof first = check_phase(&a, 6, TPOINT_JOINT);
            CHECK(check_phase(&b, 6, TPOINT_WITNESSED).phase == TPOINT_WITNESSED);
            witness(&b, &a, &first);
            witness(&b, &a, &first);
            history(&b, 6);
            CHECK(displayed(&b, &a, 5, 0).rows[0].last == 6);
            stage(&a, 7, 30819552);
            stage(&b, 7, 30819552);
            duet(&a, &b, 7, false);
            break;
        }
        case 5: {
            history(&a, 7);
            history(&b, 7);
            PointDisplay shared = displayed(&b, &a, 5, 0);
            CHECK(shared.rows[0].cycle == 2 && !shared.rows[0].last && shared.rows[1].last == 6);
            CHECK(ts_inspect_copy(&a.shelf, token(7), visit, &a) && a.reads == 1);
            CHECK(ts_inspect_copy(&b.shelf, token(7), visit, &b) && b.reads == 1);
            tell(&a, TL_ADVANCE, journal(6), mission(6), TL_PENDING);
            CHECK(sqlite3_exec(b.db,
                               "UPDATE copies SET backup=x'01' WHERE n=(SELECT max(n) FROM copies)",
                               0, 0, 0)
                  == SQLITE_OK);
            TsProof bad;
            CHECK(!ts_proof(&b.shelf, token(7), &bad));
            CHECK(!ts_inspect_copy(&b.shelf, token(7), visit, &b) && b.reads == 1);
            CHECK(displayed(&a, &b, 4, 0).rows[0].last == 6);
            CHECK(displayed(&b, &a, 4, 1).rows[0].last == 6);
            CHECK(ts_proof(&b.shelf, token(6), &bad));
            break;
        }
        default:
            CHECK(false);
    }
    close_fixture(&a);
    close_fixture(&b);
    return 0;
}
