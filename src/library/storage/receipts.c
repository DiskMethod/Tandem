/* Snapshot agreement with no dependency on an exit notification.
 *
 * 'stored' follows the commit containing this pilot's two local copies.
 * 'witnessed' means both pilots had the same stable story facts and each
 * retained its own copy. Only a second, matching witness can make it joint.
 * A lost acknowledgement is retried by receipt, not by the UI row number.
 * No game save writer or file replacement function is present here. */
#include "library/storage/storage.h"
#include <time.h>
#include <stdio.h>

enum { TS_MEMBER_LIMIT = 128 * 1024 * 1024 };

static bool current_run(TsShelf *shelf, TlCard *card, PointBook *book) {
    return shelf && shelf->db && shelf->bound && shelf->entered && !point_empty(shelf->current)
           && ts_shelf_read(shelf, shelf->current, card, book) && (card->flags & TL_STARTED)
           && !(card->flags & (TL_MISSING | TL_FOREIGN | TL_EMPTY));
}

static bool has_hash(const TsShelf *shelf, TsBytes in, const uint8_t expected[32]) {
    uint8_t actual[32];
    return in.data && in.bytes && in.bytes <= TS_MEMBER_LIMIT && !ts_zero(expected)
           && shelf->pilot.hash(in.data, in.bytes, actual) && !memcmp(expected, actual, 32);
}

static bool title_known(const TsSample *o, const TsReceipt *key, uint32_t slot) {
    return o->generation && o->slot == slot && o->idle && o->settled && o->valid
           && point_equal(o->campaign, key->campaign)
           && !memcmp(&o->book, &key->book, sizeof o->book);
}

static bool same_slot(const TsCapture *capture, const TsReceipt *key, uint32_t slot) {
    TsSample o = {0};
    return capture->after(capture->context, &o) && title_known(&o, key, slot)
           && !memcmp(capture->before.owner, o.owner, 32)
           && capture->before.generation == o.generation;
}

/* Checksums cover the identity and phase of a copy, not just its two
   byte streams. This detects damaged/mixed rows, not deliberate forgery.
   Local storage format only. Never compare the pilots' local checksums. */
typedef struct {
    int64_t captured;
    uint8_t digests[2][32];
} Local;

static bool checksum(TsShelf *shelf, const TlCard *card, const TsProof *proof, const Local *saved,
                     uint8_t out[32]) {
    uint8_t raw[384] = {"Tandem/copy/v2"};
    size_t used = 16;
    uint32_t phase = (uint32_t)proof->phase;
#define FIELD(x)                             \
    do {                                     \
        if (sizeof(x) > sizeof raw - used)   \
            return false;                    \
        memcpy(raw + used, &(x), sizeof(x)); \
        used += sizeof(x);                   \
    } while (0)
    FIELD(shelf->pilot.owner);
    FIELD(card->mate);
    FIELD(card->slot);
    FIELD(proof->key.campaign);
    FIELD(proof->key.receipt);
    FIELD(proof->key.previous);
    FIELD(proof->key.content);
    FIELD(proof->key.book);
    FIELD(proof->key.mission);
    FIELD(phase);
    FIELD(saved->captured);
    FIELD(saved->digests);
#undef FIELD
    return saved->captured > 0 && shelf->pilot.hash(raw, used, out) && !ts_zero(out);
}

static bool check_blobs(TsShelf *shelf, const TlCard *card, const TsProof *proof, Local *meta,
                        sqlite3_stmt *statement, TsVisitor visitor, void *context) {
    TsBytes b[2];
    uint8_t expected[32], got[32];
    if (sqlite3_column_type(statement, 10) != SQLITE_INTEGER
        || !ts_bytes(statement, 11, expected, 32))
        return false;
    Local saved = {.captured = sqlite3_column_int64(statement, 10)};
    for (int i = 0; i < 2; i++) {
        if (sqlite3_column_type(statement, 6 + i) != SQLITE_BLOB
            || !ts_bytes(statement, 8 + i, saved.digests[i], 32))
            return false;
        b[i] = (TsBytes){sqlite3_column_blob(statement, 6 + i),
                         (size_t)sqlite3_column_bytes(statement, 6 + i)};
        if (!has_hash(shelf, b[i], saved.digests[i]))
            return false;
    }
    /* Restoring uses a fresh local slot. Verify an older copy against
       where it was taken, not whichever slot is current today. */
    int64_t slot = sqlite3_column_int64(statement, 12);
    if (sqlite3_column_type(statement, 12) != SQLITE_INTEGER || slot < 1 || slot > 9999)
        return false;
    TlCard original = *card;
    original.slot = (uint32_t)slot;
    if (!checksum(shelf, &original, proof, &saved, got) || memcmp(expected, got, 32))
        return false;
    if (meta)
        *meta = saved;
    return !visitor || visitor(context, b[0], b[1]);
}

/* A zero requested ID means newest (including pending). With a nonzero ID
   a peer missing the last acknowledgement can still verify that point,
   even if we have a newer pending point. */
static bool inspect(TsShelf *shelf, const TlCard *card, PointID receipt, TsProof *out, Local *meta,
                    TsVisitor visitor, void *context) {
    sqlite3_stmt *statement = NULL;
    TsProof state = {.key = {.campaign = card->id}};
    memcpy(state.key.content.gameplay, shelf->pilot.content.gameplay, 32);
    const char *query = point_empty(receipt)
                            ? "SELECT "
                              "receipt,parent,registry,book,mission,phase,main,backup,hash_main,"
                              "hash_backup,captured,integrity,source_slot "
                              "FROM copies WHERE run=? ORDER BY n DESC LIMIT 1"
                            : "SELECT "
                              "receipt,parent,registry,book,mission,phase,main,backup,hash_main,"
                              "hash_backup,captured,integrity,source_slot "
                              "FROM copies WHERE run=? AND receipt=?";
    bool ok =
        sqlite3_prepare_v2(shelf->db, query, -1, &statement, NULL) == SQLITE_OK
        && ts_id(statement, 1, card->id) && (point_empty(receipt) || ts_id(statement, 2, receipt))
        && sqlite3_step(statement) == SQLITE_ROW && ts_bytes(statement, 0, state.key.receipt.b, 16)
        && ts_bytes(statement, 1, state.key.previous.b, 16)
        && ts_bytes(statement, 2, state.key.content.registry, 32)
        && ts_bytes(statement, 3, &state.key.book, sizeof state.key.book);
    if (ok) {
        state.key.mission = (uint32_t)sqlite3_column_int64(statement, 4);
        state.phase = (TsPhase)sqlite3_column_int(statement, 5);
        ok = sqlite3_column_type(statement, 4) == SQLITE_INTEGER
             && sqlite3_column_type(statement, 5) == SQLITE_INTEGER
             && sqlite3_column_int64(statement, 4) == state.key.mission
             && state.phase >= TPOINT_STORED && state.phase <= TPOINT_JOINT
             && (!visitor || state.phase == TPOINT_JOINT) && ts_book(state.key.book)
             && !point_empty(state.key.receipt)
             && !point_equal(state.key.receipt, state.key.previous)
             && !ts_zero(state.key.content.registry)
             && check_blobs(shelf, card, &state, meta, statement, visitor, context);
    }
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok)
        return false;
    if (out)
        *out = state;
    return true;
}

bool ts_proof(TsShelf *shelf, PointID id, TsProof *proof) {
    TlCard card;
    if (!proof)
        return false;
    *proof = (TsProof){0};
    return current_run(shelf, &card, NULL) && inspect(shelf, &card, id, proof, NULL, NULL, NULL);
}

bool ts_inspect_copy(TsShelf *shelf, PointID id, TsVisitor visit, void *ctx) {
    TlCard card;
    return visit && !point_empty(id) && current_run(shelf, &card, NULL)
           && inspect(shelf, &card, id, NULL, NULL, visit, ctx);
}

bool ts_load_joint(TsShelf *shelf, const TlCard *card, PointID id, TsReceipt *key,
                   TsVisitor visitor, void *ctx) {
    TsProof proof;
    if (point_empty(id) || !inspect(shelf, card, id, &proof, NULL, visitor, ctx)
        || proof.phase != TPOINT_JOINT)
        return false;
    if (key)
        *key = proof.key;
    return true;
}

static bool history(TsShelf *shelf, PointID run, PointID out[POINT_LIMIT], size_t *count) {
    sqlite3_stmt *statement = NULL;
    *count = 0;
    memset(out, 0, sizeof(PointID) * POINT_LIMIT);
    bool ok = sqlite3_prepare_v2(
                  shelf->db, "SELECT receipt FROM copies WHERE run=? AND phase=3 ORDER BY n DESC",
                  -1, &statement, NULL)
                  == SQLITE_OK
              && ts_id(statement, 1, run);
    int result = 0;
    while (ok && (result = sqlite3_step(statement)) == SQLITE_ROW) {
        ok = *count < POINT_LIMIT && ts_bytes(statement, 0, out[*count].b, 16)
             && !point_empty(out[*count]);
        if (ok)
            (*count)++;
    }
    return sqlite3_finalize(statement) == SQLITE_OK && ok && result == SQLITE_DONE;
}

bool ts_history(TsShelf *shelf, PointID out[POINT_LIMIT], size_t *count) {
    TlCard card;
    return current_run(shelf, &card, NULL) && ts_backup_rows(shelf, &card, out, count);
}

bool ts_backup_rows(TsShelf *shelf, const TlCard *card, PointID out[POINT_LIMIT], size_t *count) {
    if (!out || !count)
        return false;
    *count = 0;
    memset(out, 0, sizeof(PointID) * POINT_LIMIT);
    size_t n = 0;
    PointID all[POINT_LIMIT];
    if (!history(shelf, card->id, all, &n))
        return false;
    for (size_t i = 0; i < n; i++) {
        TsProof proof;
        if (inspect(shelf, card, all[i], &proof, NULL, NULL, NULL) && proof.phase == TPOINT_JOINT)
            out[(*count)++] = all[i];
    }
    return true;
}

static bool copy_time(sqlite3 *db, int64_t created, char when[16]) {
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(
                  db, "SELECT substr(strftime('%Y-%m-%d %H:%M',?,'unixepoch','localtime'),3)", -1,
                  &statement, NULL)
                  == SQLITE_OK
              && ts_int(statement, 1, created) && sqlite3_step(statement) == SQLITE_ROW
              && sqlite3_column_bytes(statement, 0) == 14;
    if (ok) {
        const unsigned char *date = sqlite3_column_text(statement, 0);
        if (date)
            memcpy(when, date, 14);
        else
            ok = false;
    }
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

/* Deliberately on-demand worker I/O. No one-second polling of save images.
   Describe only the intersection. A one-sided commit is not a choice and
   a previously shared row cannot supply the missing row's mission title. */
bool ts_shared_display(TsShelf *shelf, const uint8_t peer[32], const PointID offered[POINT_LIMIT],
                       PointDisplay *out, unsigned *bad_copies) {
    TlCard card;
    if (out)
        *out = (PointDisplay){0};
    if (bad_copies)
        *bad_copies = 0;
    return offered && peer && current_run(shelf, &card, NULL) && !memcmp(card.mate, peer, 32)
           && ts_backup_view(shelf, &card, offered, out, bad_copies);
}

bool ts_backup_view(TsShelf *shelf, const TlCard *card, const PointID offered[POINT_LIMIT],
                    PointDisplay *out, unsigned *bad_copies) {
    if (!out || !bad_copies)
        return false;
    *out = (PointDisplay){0};
    *bad_copies = 0;
    PointID all[POINT_LIMIT];
    size_t n = 0, m = 0;
    if (!offered || !history(shelf, card->id, all, &n))
        return false;
    for (size_t i = 0; i < POINT_LIMIT; i++) {
        if (point_empty(offered[i]))
            continue;
        if (i != m)
            return false;
        for (size_t j = 0; j < m; j++)
            if (point_equal(offered[j], offered[i]))
                return false;
        m++;
    }
    PointDisplay result = {0};
    TsProof proof[POINT_LIMIT] = {0};
    Local meta[POINT_LIMIT] = {0};
    unsigned issues = 0;
    for (size_t i = 0; i < n; i++) {
        if (!inspect(shelf, card, all[i], proof + i, meta + i, NULL, NULL)
            || proof[i].phase != TPOINT_JOINT) {
            proof[i] = (TsProof){0};
            issues++;
        }
    }
    size_t cursor = 0;
    for (size_t i = 0; i < n; i++) {
        if (proof[i].phase != TPOINT_JOINT)
            continue;
        size_t j = 0;
        while (j < m && !point_equal(all[i], offered[j]))
            j++;
        if (j == m)
            continue;
        if (j < cursor)
            return false;
        cursor = j + 1;
        PointRow *row = result.rows + result.count++;
        const TsReceipt *here = &proof[i].key;
        row->id = here->receipt;
        row->cycle = (uint16_t)here->book.cycle;
        for (uint64_t v = here->book.cleared; v; v &= v - 1)
            row->count++;
        if (!copy_time(shelf->db, meta[i].captured, row->when))
            return false;
        if (i + 1 >= n || proof[i + 1].phase != TPOINT_JOINT
            || meta[i].captured < meta[i + 1].captured)
            continue;
        const TsReceipt *prior = &proof[i + 1].key;
        if (!point_equal(here->previous, prior->receipt) || prior->book.cycle != here->book.cycle
            || (prior->book.cleared & ~here->book.cleared))
            continue;
        uint64_t added = here->book.cleared & ~prior->book.cleared;
        if (!added || (added & (added - 1)))
            continue;
        unsigned bit = 0;
        while ((added >> bit) > 1)
            bit++;
        if (td_mission_at(bit) && td_mission_at(bit) == here->mission)
            row->last = (uint8_t)(bit + 1);
    }
    *bad_copies = issues;
    *out = result;
    return true;
}

/* One-sided interruptions: the other account has *already* committed a
   newer local copy, from this exact fresh clearance and this same known
   parent. Replace only the unwitnessed staging record; all operations
   share the new write's transaction. A cancellation or write failure
   must restore the staging record as well as the last complete history. */
static bool replace_unwitnessed(TsShelf *shelf, const TlCard *card, const TsReceipt *next,
                                PointID old, const uint8_t peer[32], const TsProof *other) {
    if (point_empty(old))
        return !other && !peer;
    TsProof prior;
    if (!peer || memcmp(card->mate, peer, 32) || !other || other->phase != TPOINT_STORED
        || !ts_same_key(&other->key, next) || point_equal(old, next->receipt)
        || !inspect(shelf, card, old, &prior, NULL, NULL, NULL) || prior.phase != TPOINT_STORED
        || !point_equal(prior.key.previous, next->previous)
        || memcmp(&prior.key.content, &next->content, sizeof next->content))
        return false;
    const PointBook *a = &prior.key.book, *book = &next->book;
    bool forward =
        (a->cycle == book->cycle && !(a->cleared & ~book->cleared) && a->cleared != book->cleared)
        || a->cycle + 1 == book->cycle;
    sqlite3_stmt *statement = NULL;
    bool ok =
        forward
        && sqlite3_prepare_v2(shelf->db, "DELETE FROM copies WHERE run=? AND receipt=? AND phase=1",
                              -1, &statement, NULL)
               == SQLITE_OK
        && ts_id(statement, 1, next->campaign) && ts_id(statement, 2, old)
        && sqlite3_step(statement) == SQLITE_DONE && sqlite3_changes(shelf->db) == 1;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

bool ts_stage_transaction(TsShelf *shelf, const TsReceipt *key, const TsCapture *cap,
                          PointID unresolved, const uint8_t peer[32], const TsProof *other) {
    if (!shelf || !shelf->db || !key || !cap || !cap->after || !ts_book(key->book)
        || point_empty(key->receipt) || point_equal(key->receipt, key->previous)
        || !point_equal(shelf->current, key->campaign)
        || memcmp(cap->before.owner, shelf->pilot.owner, 32)
        || memcmp(&key->content, &shelf->pilot.content, sizeof key->content)
        || !has_hash(shelf, cap->main, cap->main_digest)
        || !has_hash(shelf, cap->backup, cap->backup_digest) || !ts_begin_db(shelf->db))
        return false;
    PointID previous[POINT_LIMIT];
    size_t count;
    TlCard card;
    PointBook book;
    sqlite3_stmt *statement = NULL;
    Local saved = {.captured = (int64_t)time(NULL)};
    memcpy(saved.digests[0], cap->main_digest, 32);
    memcpy(saved.digests[1], cap->backup_digest, 32);
    uint8_t sum[32];
    bool ok =
        current_run(shelf, &card, &book) && title_known(&cap->before, key, card.slot)
        && !memcmp(&book, &key->book, sizeof book) && card.mission == key->mission
        && history(shelf, card.id, previous, &count) && point_equal(previous[0], key->previous)
        && checksum(shelf, &card, &(TsProof){*key, TPOINT_STORED}, &saved, sum)
        && replace_unwitnessed(shelf, &card, key, unresolved, peer, other)
        && sqlite3_prepare_v2(shelf->db,
                              "INSERT INTO copies(run,receipt,parent,registry,book,mission,phase,"
                              "captured,main,backup,hash_main,hash_backup,integrity,source_slot) "
                              "VALUES(?,?,?,?,?,?,1,?,?,?,?,?,?,?)",
                              -1, &statement, NULL)
               == SQLITE_OK
        && ts_id(statement, 1, key->campaign) && ts_id(statement, 2, key->receipt)
        && ts_id(statement, 3, key->previous) && ts_bind(statement, 4, key->content.registry, 32)
        && ts_bind(statement, 5, &book, sizeof book) && ts_int(statement, 6, key->mission)
        && ts_int(statement, 7, saved.captured)
        && ts_bind(statement, 8, cap->main.data, cap->main.bytes)
        && ts_bind(statement, 9, cap->backup.data, cap->backup.bytes)
        && ts_bind(statement, 10, cap->main_digest, 32)
        && ts_bind(statement, 11, cap->backup_digest, 32) && ts_bind(statement, 12, sum, 32)
        && ts_int(statement, 13, card.slot) && sqlite3_step(statement) == SQLITE_DONE;
    ok = sqlite3_finalize(statement) == SQLITE_OK && ok && same_slot(cap, key, card.slot);
    return ts_finish_db(shelf->db, ok);
}

bool ts_stage(TsShelf *shelf, const TsReceipt *key, const TsCapture *cap) {
    return ts_stage_transaction(shelf, key, cap, (PointID){0}, NULL, NULL);
}

static bool prune(TsShelf *shelf, PointID run) {
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(shelf->db,
                                 "DELETE FROM copies WHERE n IN (SELECT n FROM copies "
                                 "WHERE run=? AND phase=3 ORDER BY n DESC LIMIT -1 OFFSET ?)",
                                 -1, &statement, NULL)
                  == SQLITE_OK
              && ts_id(statement, 1, run) && ts_int(statement, 2, POINT_LIMIT)
              && sqlite3_step(statement) == SQLITE_DONE;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

/* Called only after both stores have switched to read-back-verified new
   local slots. Re-anchor both histories to the same vote ID, with the
   *selected* parent. This is a new chronological copy, not a new clear. */
bool ts_finish_move_copy(TsShelf *shelf, const TlCard *card, const TsReceipt *next) {
    TsProof original;
    Local local;
    if (sqlite3_get_autocommit(shelf->db) || point_empty(next->previous)
        || !point_equal(next->campaign, card->id)
        || !inspect(shelf, card, next->previous, &original, &local, NULL, NULL)
        || original.phase != TPOINT_JOINT
        || memcmp(&next->book, &original.key.book, sizeof next->book)
        || next->mission != original.key.mission
        || memcmp(&next->content, &shelf->pilot.content, sizeof next->content))
        return false;
    local.captured = (int64_t)time(NULL);
    uint8_t sum[32];
    if (!checksum(shelf, card, &(TsProof){*next, TPOINT_JOINT}, &local, sum))
        return false;
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(
                  shelf->db,
                  "INSERT INTO copies(run,receipt,parent,registry,book,mission,phase,"
                  "captured,main,backup,hash_main,hash_backup,integrity,source_slot) "
                  "SELECT run,?,receipt,?,book,mission,3,?,main,backup,hash_main,hash_backup,?,? "
                  "FROM copies WHERE run=? AND receipt=? AND phase=3",
                  -1, &statement, NULL)
                  == SQLITE_OK
              && ts_id(statement, 1, next->receipt)
              && ts_bind(statement, 2, next->content.registry, 32)
              && ts_int(statement, 3, local.captured) && ts_bind(statement, 4, sum, 32)
              && ts_int(statement, 5, card->slot) && ts_id(statement, 6, card->id)
              && ts_id(statement, 7, next->previous) && sqlite3_step(statement) == SQLITE_DONE
              && sqlite3_changes(shelf->db) == 1;
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok)
        return false;
    /* An agreed cold restore retires any unconfirmed candidate from the
       abandoned future, not previously shared history outside rotation. */
    statement = NULL;
    ok = sqlite3_prepare_v2(shelf->db, "DELETE FROM copies WHERE run=? AND phase<3", -1, &statement,
                            NULL)
             == SQLITE_OK
         && ts_id(statement, 1, card->id) && sqlite3_step(statement) == SQLITE_DONE;
    return sqlite3_finalize(statement) == SQLITE_OK && ok && prune(shelf, card->id);
}

bool ts_witness(TsShelf *shelf, const uint8_t peer[32], const TsProof *other) {
    if (!shelf || !shelf->db || !peer || !other || point_empty(other->key.receipt)
        || other->phase < TPOINT_STORED || other->phase > TPOINT_JOINT || !ts_begin_db(shelf->db))
        return false;
    TlCard card;
    TsProof own;
    Local saved;
    bool ok = current_run(shelf, &card, NULL) && !memcmp(card.mate, peer, 32)
              && inspect(shelf, &card, other->key.receipt, &own, &saved, NULL, NULL)
              && ts_same_key(&own.key, &other->key);
    if (!ok || own.phase == TPOINT_JOINT
        || (own.phase == TPOINT_WITNESSED && other->phase == TPOINT_STORED))
        return ts_finish_db(shelf->db, ok);
    PointID previous[POINT_LIMIT];
    size_t n;
    sqlite3_stmt *statement = NULL;
    TsPhase next = own.phase == TPOINT_STORED ? TPOINT_WITNESSED : TPOINT_JOINT;
    uint8_t sum[32];
    ok = history(shelf, card.id, previous, &n) && point_equal(previous[0], own.key.previous)
         && checksum(shelf, &card, &(TsProof){own.key, next}, &saved, sum)
         && sqlite3_prepare_v2(
                shelf->db,
                "UPDATE copies SET phase=?,integrity=? WHERE receipt=? AND run=? AND phase=?", -1,
                &statement, NULL)
                == SQLITE_OK
         && ts_int(statement, 1, next) && ts_bind(statement, 2, sum, 32)
         && ts_id(statement, 3, own.key.receipt) && ts_id(statement, 4, shelf->current)
         && ts_int(statement, 5, own.phase) && sqlite3_step(statement) == SQLITE_DONE
         && sqlite3_changes(shelf->db) == 1;
    ok = sqlite3_finalize(statement) == SQLITE_OK && ok
         && (next != TPOINT_JOINT || prune(shelf, card.id));
    return ts_finish_db(shelf->db, ok);
}
