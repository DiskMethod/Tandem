/* Model pair recovery without ever opening a game file. The title may
   list a damaged local slot's history. Selection always names a shared
   receipt, not a row number. Both shadow slots are verified separately. */
#include "library/storage/cold.h"
#include "library/storage/storage.h"

typedef struct {
    TsVote vote;
    uint32_t from, to;
} Move;

static bool idle(const TsCold *restore) {
    return restore && restore->store && restore->store->db && restore->quiet
           && !point_empty(restore->campaign) && point_empty(restore->store->current)
           && !restore->store->bound && !restore->store->entered
           && restore->quiet(restore->context);
}

static bool eligible(const TsCold *restore, TlCard *card) {
    return idle(restore) && ts_shelf_read(restore->store, restore->campaign, card, NULL)
           && (card->flags & TL_STARTED) && !(card->flags & (TL_FOREIGN | TL_EMPTY))
           && !memcmp(card->mate, restore->peer, 32);
}

bool ts_cold_history(const TsCold *restore, PointID ids[POINT_LIMIT], size_t *count) {
    TlCard card;
    if (count)
        *count = 0;
    if (ids)
        memset(ids, 0, sizeof(PointID) * POINT_LIMIT);
    return eligible(restore, &card) && ts_backup_rows(restore->store, &card, ids, count);
}

bool ts_cold_display(const TsCold *restore, const PointID peer[POINT_LIMIT], PointDisplay *d,
                     unsigned *bad) {
    TlCard card;
    if (d)
        *d = (PointDisplay){0};
    if (bad)
        *bad = 0;
    return eligible(restore, &card) && ts_backup_view(restore->store, &card, peer, d, bad);
}

static bool partner(const TsCold *restore, const TsVote *mine, const TsVote *other) {
    return mine && other && !memcmp(mine->voter, restore->store->pilot.owner, 32)
           && !memcmp(other->voter, restore->peer, 32)
           && ts_same_key(&mine->proposal, &other->proposal);
}

static bool describe(const TsCold *restore, const TlCard *card, PointID target, PointID ballot,
                     TsMovePhase phase, TsVote *out) {
    if (point_empty(target) || point_empty(ballot) || point_equal(target, ballot)
        || point_equal(ballot, card->id))
        return false;
    TsReceipt copy;
    bool done = phase == TSM_FINISHED;
    if (!ts_load_joint(restore->store, card, done ? ballot : target, &copy, NULL, NULL)
        || (done && !point_equal(copy.previous, target)))
        return false;
    copy.previous = target;
    copy.receipt = ballot;
    copy.content = restore->store->pilot.content;
    *out = (TsVote){.proposal = copy, .phase = phase};
    memcpy(out->voter, restore->store->pilot.owner, 32);
    return true;
}

bool ts_cold_choose(const TsCold *restore, PointID target, PointID ballot, bool confirmed,
                    TsVote *out) {
    if (!out)
        return false;
    *out = (TsVote){0};
    TlCard card;
    return confirmed && eligible(restore, &card)
           && describe(restore, &card, target, ballot, TSM_CHOSEN, out) && idle(restore);
}

static bool seal(const TsCold *restore, const Move *m, uint8_t out[32]) {
    const TsReceipt *receipt = &m->vote.proposal;
    uint8_t buf[288] = {"Tandem/move/1"};
    uint32_t phase = m->vote.phase;
    size_t n = 16;
#define STORE(x)                          \
    do {                                  \
        if (sizeof(x) > sizeof buf - n)   \
            return false;                 \
        memcpy(buf + n, &(x), sizeof(x)); \
        n += sizeof(x);                   \
    } while (0)
    STORE(m->vote.voter);
    STORE(restore->peer);
    STORE(receipt->campaign);
    STORE(receipt->receipt);
    STORE(receipt->previous);
    STORE(receipt->content);
    STORE(receipt->book);
    STORE(receipt->mission);
    STORE(m->from);
    STORE(m->to);
    STORE(phase);
#undef STORE
    return restore->store->pilot.hash(buf, n, out) && !ts_zero(out);
}

static bool persist(const TsCold *restore, const Move *m, TsMovePhase before) {
    uint8_t sum[32];
    if (!seal(restore, m, sum))
        return false;
    const TsReceipt *receipt = &m->vote.proposal;
    sqlite3_stmt *statement = NULL;
    sqlite3 *db = restore->store->db;
    const char *stmt =
        before == TSM_CHOSEN
            ? "INSERT INTO changes(phase,integrity,run,ballot,target,old_slot,new_slot) "
              "SELECT ?,?,?,?,?,?,? WHERE NOT EXISTS(SELECT 1 FROM copies WHERE receipt=?)"
            : "UPDATE changes SET phase=?,integrity=? WHERE run=? AND ballot=? AND target=? "
              "AND old_slot=? AND new_slot=? AND phase=?";
    bool ok = sqlite3_prepare_v2(db, stmt, -1, &statement, NULL) == SQLITE_OK
              && ts_int(statement, 1, m->vote.phase) && ts_bind(statement, 2, sum, 32)
              && ts_id(statement, 3, receipt->campaign) && ts_id(statement, 4, receipt->receipt)
              && ts_id(statement, 5, receipt->previous) && ts_int(statement, 6, m->from)
              && ts_int(statement, 7, m->to)
              && (before == TSM_CHOSEN ? ts_id(statement, 8, receipt->receipt)
                                       : ts_int(statement, 8, before))
              && sqlite3_step(statement) == SQLITE_DONE && sqlite3_changes(db) == 1;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

static bool get(const TsCold *restore, const TlCard *card, PointID ballot, Move *out) {
    sqlite3_stmt *statement = NULL;
    uint8_t actual[32], expected[32];
    PointID id, target;
    bool ok =
        sqlite3_prepare_v2(restore->store->db,
                           "SELECT ballot,target,old_slot,new_slot,phase,integrity FROM changes "
                           "WHERE run=? AND (? OR ballot=?) ORDER BY rowid DESC LIMIT 1",
                           -1, &statement, NULL)
            == SQLITE_OK
        && ts_id(statement, 1, card->id) && ts_int(statement, 2, point_empty(ballot))
        && ts_id(statement, 3, ballot) && sqlite3_step(statement) == SQLITE_ROW
        && ts_bytes(statement, 0, id.b, 16) && ts_bytes(statement, 1, target.b, 16)
        && ts_bytes(statement, 5, expected, 32);
    Move m = {0};
    int phase = 0;
    if (ok) {
        m.from = sqlite3_column_int(statement, 2);
        m.to = sqlite3_column_int(statement, 3);
        phase = sqlite3_column_int(statement, 4);
        ok = m.from > 0 && m.from <= 9999 && m.to > 0 && m.to <= 9999 && m.from != m.to
             && phase >= TSM_RESERVED && phase <= TSM_WITHDRAWN
             && card->slot == ((phase == TSM_APPLIED || phase == TSM_FINISHED) ? m.to : m.from);
    }
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok
        || !describe(restore, card, target, id, (TsMovePhase)phase, &m.vote)
        || !seal(restore, &m, actual) || memcmp(actual, expected, 32))
        return false;
    *out = m;
    return true;
}

bool ts_cold_reserve(const TsCold *restore, const TsVote *local, const TsVote *peer) {
    if (!idle(restore) || !partner(restore, local, peer) || local->phase != TSM_CHOSEN
        || peer->phase != TSM_CHOSEN || !ts_begin_db(restore->store->db))
        return false;
    Move m = {0};
    TlCard card;
    bool ok = eligible(restore, &card)
              && describe(restore, &card, local->proposal.previous, local->proposal.receipt,
                          TSM_RESERVED, &m.vote)
              && ts_same_key(&m.vote.proposal, &local->proposal);
    if (ok) {
        m.from = card.slot;
        m.to = ts_reserve_slot(restore->store);
        ok = m.to && m.from != m.to && persist(restore, &m, TSM_CHOSEN) && idle(restore);
    }
    return ts_finish_db(restore->store->db, ok);
}

bool ts_cold_status(const TsCold *restore, PointID ballot, TsVote *out, uint32_t *slot) {
    if (!out || !slot)
        return false;
    *out = (TsVote){0};
    *slot = 0;
    Move m;
    TlCard card;
    if (!eligible(restore, &card) || !get(restore, &card, ballot, &m) || !idle(restore))
        return false;
    *out = m.vote;
    *slot = m.to;
    return true;
}

typedef struct {
    TsShadow writer;
    void *ctx;
    uint32_t dest;
} Export;

static bool copy_out(void *p, TsBytes primary, TsBytes backup) {
    const Export *e = p;
    return e->writer(e->ctx, e->dest, primary, backup);
}

bool ts_cold_export(const TsCold *restore, PointID ballot, TsShadow writer, void *ctx) {
    Move m;
    TlCard card;
    if (!writer || point_empty(ballot) || !eligible(restore, &card)
        || !get(restore, &card, ballot, &m) || m.vote.phase != TSM_RESERVED
        || restore->store->pilot.slot(restore->store->pilot.context, m.to) != TSLOT_UNUSED
        || !idle(restore))
        return false;
    /* A caller must create both files exclusively. Reporting success to
       this visitor neither marks them verified nor makes them current. */
    Export e = {writer, ctx, m.to};
    return ts_load_joint(restore->store, &card, m.vote.proposal.previous, NULL, copy_out, &e);
}

static bool exact(void *state, TsBytes a, TsBytes b) {
    const TsCapture *v = state;
    return v->main.bytes == a.bytes && v->backup.bytes == b.bytes && v->main.data && v->backup.data
           && !memcmp(v->main.data, a.data, a.bytes) && !memcmp(v->backup.data, b.data, b.bytes);
}

static bool measured(const TsCold *restore, const Move *m, const TsSample *v) {
    return v->idle && v->valid && v->settled && v->generation && v->slot == m->to
           && !memcmp(v->owner, restore->store->pilot.owner, 32)
           && point_equal(v->campaign, restore->campaign)
           && !memcmp(&v->book, &m->vote.proposal.book, sizeof v->book);
}

static bool move_card(const TsCold *restore, const Move *m) {
    sqlite3_stmt *statement = NULL;
    sqlite3 *db = restore->store->db;
    const TsReceipt *receipt = &m->vote.proposal;
    bool ok = sqlite3_prepare_v2(db,
                                 "UPDATE runs SET slot=?,book=?,mission=? WHERE id=? AND "
                                 "gameplay=? AND slot=? AND phase=2",
                                 -1, &statement, NULL)
                  == SQLITE_OK
              && ts_int(statement, 1, m->to)
              && ts_bind(statement, 2, &receipt->book, sizeof receipt->book)
              && ts_int(statement, 3, receipt->mission) && ts_id(statement, 4, receipt->campaign)
              && ts_bind(statement, 5, receipt->content.gameplay, 32)
              && ts_int(statement, 6, m->from) && sqlite3_step(statement) == SQLITE_DONE
              && sqlite3_changes(db) == 1;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

bool ts_cold_advance(const TsCold *restore, PointID ballot, const TsCapture *cap,
                     const TsVote *peer) {
    if (!idle(restore) || !cap || !cap->after || point_empty(ballot)
        || !ts_begin_db(restore->store->db))
        return false;
    Move m;
    TlCard card;
    TsShelf *shelf = restore->store;
    bool ok = eligible(restore, &card) && get(restore, &card, ballot, &m)
              && m.vote.phase <= TSM_APPLIED && measured(restore, &m, &cap->before)
              && shelf->pilot.slot(shelf->pilot.context, m.to) == TSLOT_VALID
              && ts_load_joint(shelf, &card, m.vote.proposal.previous, NULL, exact, (void *)cap);
    if (ok) {
        TsMovePhase prior = m.vote.phase;
        if (prior == TSM_RESERVED) {
            ok = !peer; /* read-back is a local statement only */
            m.vote.phase = TSM_VERIFIED;
        } else {
            ok = partner(restore, &m.vote, peer) && peer->phase >= prior
                 && peer->phase <= TSM_FINISHED;
            if (ok && prior == TSM_VERIFIED) {
                ok = move_card(restore, &m);
                m.vote.phase = TSM_APPLIED;
            } else if (ok && prior == TSM_APPLIED) {
                ok = ts_finish_move_copy(shelf, &card, &m.vote.proposal);
                m.vote.phase = TSM_FINISHED;
            }
        }
        TsSample after = {0};
        ok = ok && persist(restore, &m, prior) && cap->after(cap->context, &after)
             && measured(restore, &m, &after) && after.generation == cap->before.generation
             && idle(restore);
    }
    return ts_finish_db(shelf->db, ok);
}

bool ts_cold_withdraw(const TsCold *restore, PointID ballot, const TsVote *peer) {
    if (!idle(restore) || point_empty(ballot) || !ts_begin_db(restore->store->db))
        return false;
    Move m;
    TlCard card;
    bool ok = eligible(restore, &card) && get(restore, &card, ballot, &m);
    if (ok) {
        TsMovePhase prior = m.vote.phase;
        ok = (prior == TSM_RESERVED && !peer)
             || (prior <= TSM_VERIFIED && partner(restore, &m.vote, peer)
                 && peer->phase == TSM_WITHDRAWN);
        m.vote.phase = TSM_WITHDRAWN;
        ok = ok && persist(restore, &m, prior) && idle(restore);
    }
    return ts_finish_db(restore->store->db, ok);
}
