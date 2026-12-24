/* A campaign belongs to a roster. Only the local pilot owns the catalog
   and slot numbers. The game never writes user data into a Manager folder.
   This module contains no UI callbacks or executable startup logic. */
#include "library/storage/storage.h"
#include <stdio.h>

_Static_assert(sizeof(PointBook) == 32 && sizeof(PointID) == 16, "storage layout v1");

static const char *schema =
    "CREATE TABLE account (sole INTEGER PRIMARY KEY CHECK(sole=1),owner BLOB NOT NULL "
    "CHECK(length(owner)=32));"
    "CREATE TABLE runs (id BLOB UNIQUE NOT NULL CHECK(length(id)=16),"
    "slot INTEGER PRIMARY KEY CHECK(slot BETWEEN 1 AND 9999),gameplay BLOB NOT NULL "
    "CHECK(length(gameplay)=32),"
    "name TEXT NOT NULL, wing TEXT NOT NULL, phase INTEGER NOT NULL CHECK(phase BETWEEN 0 AND 2),"
    "entered INTEGER NOT NULL DEFAULT 0,book BLOB NOT NULL CHECK(length(book)=32),mission INTEGER "
    "NOT NULL DEFAULT 0);"
    "CREATE INDEX by_entry ON runs(entered DESC,slot DESC);"
    "CREATE TABLE members (run BLOB REFERENCES runs(id), member BLOB NOT NULL "
    "CHECK(length(member)=32),"
    "PRIMARY KEY(run,member));"
    "CREATE TABLE copies (n INTEGER PRIMARY KEY AUTOINCREMENT,run BLOB NOT NULL REFERENCES "
    "runs(id),"
    "receipt BLOB UNIQUE NOT NULL CHECK(length(receipt)=16),parent BLOB NOT NULL "
    "CHECK(length(parent)=16),"
    "registry BLOB NOT NULL CHECK(length(registry)=32),book BLOB NOT NULL CHECK(length(book)=32),"
    "mission INTEGER NOT NULL,phase INTEGER NOT NULL CHECK(phase BETWEEN 1 AND 3),"
    "captured INTEGER NOT NULL,main BLOB NOT NULL,backup BLOB NOT NULL,"
    "hash_main BLOB NOT NULL CHECK(length(hash_main)=32),hash_backup BLOB NOT NULL "
    "CHECK(length(hash_backup)=32),"
    "integrity BLOB NOT NULL CHECK(length(integrity)=32),source_slot INTEGER NOT NULL "
    "CHECK(source_slot BETWEEN 1 AND 9999));"
    "CREATE UNIQUE INDEX one_staging ON copies(run) WHERE phase<3;"
    "CREATE INDEX by_history ON copies(run,phase,n DESC);"
    "CREATE TABLE changes(run BLOB NOT NULL REFERENCES runs(id),ballot BLOB PRIMARY KEY NOT NULL "
    "CHECK(length(ballot)=16),"
    "target BLOB NOT NULL CHECK(length(target)=16),old_slot INTEGER NOT NULL CHECK(old_slot "
    "BETWEEN 1 AND 9999),"
    "new_slot INTEGER UNIQUE NOT NULL CHECK(new_slot BETWEEN 1 AND 9999 AND new_slot!=old_slot),"
    "phase INTEGER NOT NULL CHECK(phase BETWEEN 1 AND 5),integrity BLOB NOT NULL "
    "CHECK(length(integrity)=32));"
    "CREATE UNIQUE INDEX one_move ON changes(run) WHERE phase<=3;"
    "PRAGMA application_id=1413759537;PRAGMA user_version=3;";

static bool scalar(sqlite3 *db, const char *sql, int *v) {
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(db, sql, -1, &statement, NULL) == SQLITE_OK
              && sqlite3_step(statement) == SQLITE_ROW;
    if (ok)
        *v = sqlite3_column_int(statement, 0);
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

static bool identity(sqlite3 *db, const TsAccount *account) {
    int tag = 0, version = 0, tables = 0;
    if (!scalar(db, "PRAGMA application_id", &tag) || !scalar(db, "PRAGMA user_version", &version))
        return false;
    sqlite3_stmt *statement = NULL;
    if (!tag && !version) {
        if (!scalar(db, "SELECT count(*) FROM sqlite_master", &tables) || tables
            || !ts_query(db, schema))
            return false;
        bool ok = sqlite3_prepare_v2(db, "INSERT INTO account VALUES(1,?)", -1, &statement, NULL)
                      == SQLITE_OK
                  && ts_bind(statement, 1, account->owner, 32)
                  && sqlite3_step(statement) == SQLITE_DONE;
        return sqlite3_finalize(statement) == SQLITE_OK && ok;
    }
    uint8_t owner[32];
    bool ok =
        tag == 1413759537 && version == 3
        && sqlite3_prepare_v2(db, "SELECT owner FROM account WHERE sole=1", -1, &statement, NULL)
               == SQLITE_OK
        && sqlite3_step(statement) == SQLITE_ROW && ts_bytes(statement, 0, owner, 32)
        && !memcmp(owner, account->owner, 32) && sqlite3_step(statement) == SQLITE_DONE;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

bool ts_shelf_open(TsShelf *out, sqlite3 *db, const TsAccount *account) {
    if (!out || !account || !db || !account->slot || !account->hash || ts_zero(account->owner)
        || ts_zero(account->local) || ts_zero(account->content.gameplay)
        || ts_zero(account->content.registry) || point_empty(account->session)
        || !sqlite3_get_autocommit(db))
        return false;
    /* Accept only an application-owned, durable journal mode. Do not turn
       this into a generic "upgrade whatever .db the user pointed at". */
    int sync = 0, fk = 0, mode = 0;
    if (!ts_query(db, "PRAGMA trusted_schema=OFF;PRAGMA foreign_keys=ON;PRAGMA synchronous=FULL;")
        || !scalar(db, "PRAGMA synchronous", &sync) || sync < 2
        || !scalar(db, "PRAGMA foreign_keys", &fk) || !fk
        || !scalar(db,
                   "SELECT count(*) FROM pragma_journal_mode WHERE journal_mode IN "
                   "('delete','truncate','persist','wal')",
                   &mode)
        || mode != 1)
        return false;
    if (!ts_begin_db(db))
        return false;
    if (!ts_finish_db(db, identity(db, account)))
        return false;
    *out = (TsShelf){.db = db, .pilot = *account};
    return true;
}

static bool text_col(sqlite3_stmt *statement, int column, char *buf, size_t max) {
    if (sqlite3_column_type(statement, column) != SQLITE_TEXT)
        return false;
    const unsigned char *s = sqlite3_column_text(statement, column);
    int length = sqlite3_column_bytes(statement, column);
    if (!s || length <= 0 || length >= (int)max || memchr(s, 0, length))
        return false;
    memcpy(buf, s, length);
    buf[length] = 0;
    return true;
}

static bool mate_of(TsShelf *shelf, PointID id, uint8_t mate[32]) {
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(shelf->db, "SELECT member FROM members WHERE run=?", -1, &statement,
                           NULL)
        != SQLITE_OK)
        return false;
    bool ok = ts_id(statement, 1, id), seen = false, have = false;
    int step = 0;
    while (ok && (step = sqlite3_step(statement)) == SQLITE_ROW) {
        uint8_t tag[32];
        if (!ts_bytes(statement, 0, tag, 32) || ts_zero(tag)) {
            ok = false;
            break;
        }
        if (!memcmp(tag, shelf->pilot.owner, 32)) {
            if (seen)
                ok = false;
            seen = true;
        } else if (have)
            ok = false; /* no two-of-N subset in a duo */
        else {
            memcpy(mate, tag, 32);
            have = true;
        }
    }
    return sqlite3_finalize(statement) == SQLITE_OK && ok && step == SQLITE_DONE && seen && have;
}

#define CARD_COLUMNS                                                        \
    "SELECT id,slot,gameplay,name,wing,phase,book,mission,"                 \
    "COALESCE(strftime('%Y-%m-%d',nullif(entered,0)/1000,'unixepoch'),'')," \
    "(SELECT count(*) FROM runs b WHERE b.name=runs.name)>1 FROM runs "

static bool row_card(TsShelf *shelf, sqlite3_stmt *statement, TlCard *card, PointBook *book) {
    *card = (TlCard){0};
    uint8_t profile[32];
    PointBook b;
    if (!ts_bytes(statement, 0, card->id.b, 16) || !ts_bytes(statement, 2, profile, 32)
        || ts_zero(profile) || !text_col(statement, 3, card->name, sizeof card->name)
        || !text_col(statement, 4, card->wing, sizeof card->wing)
        || !ts_bytes(statement, 6, &b, sizeof b) || !mate_of(shelf, card->id, card->mate))
        return false;
    int phase = sqlite3_column_int(statement, 5);
    card->slot = sqlite3_column_int(statement, 1);
    if (!card->slot || card->slot > 9999 || phase < 0 || phase > 2)
        return false;
    if (sqlite3_column_int(statement, 9))
        card->flags |= TL_REPEATED;
    if (phase >= 1)
        card->flags |= TL_INITIALIZED;
    if (phase == 2)
        card->flags |= TL_STARTED;
    else
        card->flags |= TL_UNFINISHED;
    if (memcmp(profile, shelf->pilot.content.gameplay, 32)) {
        card->flags |= TL_FOREIGN;
        if (book)
            *book = (PointBook){0};
        return tl_card(card);
    }
    if (memcmp(&b, &(PointBook){0}, sizeof b) && !ts_book(b))
        return false;
    if (book)
        *book = b;
    TsSlot slot = shelf->pilot.slot(shelf->pilot.context, card->slot);
    if (slot == TSLOT_UNUSED && !phase)
        card->flags |= TL_EMPTY;
    else if (slot != TSLOT_VALID)
        card->flags |= TL_MISSING;
    if (point_equal(shelf->current, card->id))
        card->flags |= TL_CURRENT;
    if (sqlite3_column_bytes(statement, 8) > 0
        && !text_col(statement, 8, card->when, sizeof card->when))
        return false;
    card->mission = sqlite3_column_int(statement, 7);
    card->cycle = b.cycle;
    for (uint64_t bits = b.cleared; bits; bits &= bits - 1)
        card->clears++;
    return tl_card(card);
}

bool ts_shelf_read(TsShelf *shelf, PointID id, TlCard *card, PointBook *book) {
    if (!shelf || !shelf->db || !card || point_empty(id))
        return false;
    sqlite3_stmt *statement = NULL;
    bool ok =
        sqlite3_prepare_v2(shelf->db, CARD_COLUMNS "WHERE id=?", -1, &statement, NULL) == SQLITE_OK
        && ts_id(statement, 1, id) && sqlite3_step(statement) == SQLITE_ROW
        && row_card(shelf, statement, card, book);
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

static unsigned catalog(TsShelf *shelf, uint32_t page, TlResponse *response) {
    int count = 0;
    if (!scalar(shelf->db, "SELECT count(*) FROM runs", &count) || count < 0 || count > 9999)
        return TL_DAMAGED;
    response->total = (uint32_t)count;
    response->page = page * (uint64_t)TL_PAGE >= response->total ? 0 : page;
    sqlite3_stmt *statement = NULL;
    const char *recent =
        CARD_COLUMNS "WHERE gameplay=? AND phase=2 AND entered>0 ORDER BY entered DESC,slot DESC";
    bool ok = sqlite3_prepare_v2(shelf->db, recent, -1, &statement, NULL) == SQLITE_OK
              && ts_bind(statement, 1, shelf->pilot.content.gameplay, 32);
    int step = 0;
    if (ok && (step = sqlite3_step(statement)) == SQLITE_ROW) {
        ok = row_card(shelf, statement, &response->selected, NULL);
        if (ok && !(response->selected.flags & TL_MISSING))
            response->last = response->selected.id;
        else
            response->selected = (TlCard){0}; /* no silent Continue on a different campaign */
    } else if (step != SQLITE_DONE)
        ok = false;
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok)
        return TL_DAMAGED;
    const char *list = CARD_COLUMNS "ORDER BY entered DESC,slot DESC LIMIT ? OFFSET ?";
    statement = NULL;
    ok = sqlite3_prepare_v2(shelf->db, list, -1, &statement, NULL) == SQLITE_OK
         && ts_int(statement, 1, TL_PAGE)
         && ts_int(statement, 2, (uint64_t)response->page * TL_PAGE);
    while (ok && (step = sqlite3_step(statement)) == SQLITE_ROW) {
        ok = response->count < TL_PAGE
             && row_card(shelf, statement, response->cards + response->count, NULL);
        if (ok)
            response->count++;
    }
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok || step != SQLITE_DONE
        || !tl_catalog(response))
        return TL_DAMAGED;
    return TL_OK;
}

uint32_t ts_reserve_slot(TsShelf *shelf) {
    bool used[10000] = {false};
    sqlite3_stmt *statement = NULL;
    if (sqlite3_prepare_v2(shelf->db,
                           "SELECT slot FROM runs UNION SELECT old_slot FROM changes "
                           "UNION SELECT new_slot FROM changes",
                           -1, &statement, NULL)
        != SQLITE_OK)
        return 0;
    int v;
    while ((v = sqlite3_step(statement)) == SQLITE_ROW) {
        unsigned n = sqlite3_column_int(statement, 0);
        if (!n || n >= 10000) {
            v = SQLITE_ERROR;
            break;
        }
        used[n] = true;
    }
    if (sqlite3_finalize(statement) != SQLITE_OK || v != SQLITE_DONE)
        return 0;
    for (unsigned i = 1; i <= 9999; i++)
        if (!used[i] && shelf->pilot.slot(shelf->pilot.context, i) == TSLOT_UNUSED)
            return i;
    return 0;
}

static bool add(TsShelf *shelf, const TsExisting *item) {
    const TlCard *card = &item->card;
    uint64_t mask =
        memcmp(item->gameplay, shelf->pilot.content.gameplay, 32) ? INT64_MAX : TD_PROGRESS_MASK;
    uint32_t phase = (card->flags & TL_STARTED) ? 2 : ((card->flags & TL_INITIALIZED) ? 1 : 0);
    if (!tl_card(card) || memcmp(item->owner, shelf->pilot.owner, 32)
        || !memcmp(card->mate, shelf->pilot.owner, 32) || ts_zero(item->gameplay)
        || item->recency < 0 || (item->recency && phase != 2)
        || (memcmp(&item->book, &(PointBook){0}, sizeof item->book)
            && !ts_book_within(item->book, mask)))
        return false;
    sqlite3_stmt *statement = NULL;
    bool ok =
        sqlite3_prepare_v2(shelf->db,
                           "INSERT INTO runs(id,slot,gameplay,name,wing,phase,entered,book,mission)"
                           " VALUES(?,?,?,?,?,?,?,?,?)",
                           -1, &statement, NULL)
            == SQLITE_OK
        && ts_id(statement, 1, card->id) && ts_int(statement, 2, card->slot)
        && ts_bind(statement, 3, item->gameplay, 32)
        && sqlite3_bind_text(statement, 4, card->name, -1, SQLITE_STATIC) == SQLITE_OK
        && sqlite3_bind_text(statement, 5, card->wing, -1, SQLITE_STATIC) == SQLITE_OK
        && ts_int(statement, 6, phase) && ts_int(statement, 7, item->recency)
        && ts_bind(statement, 8, &item->book, sizeof item->book)
        && ts_int(statement, 9, card->mission) && sqlite3_step(statement) == SQLITE_DONE;
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok)
        return false;
    statement = NULL;
    ok =
        sqlite3_prepare_v2(shelf->db, "INSERT INTO members VALUES(?,?),(?,?)", -1, &statement, NULL)
            == SQLITE_OK
        && ts_id(statement, 1, card->id) && ts_bind(statement, 2, shelf->pilot.owner, 32)
        && ts_id(statement, 3, card->id) && ts_bind(statement, 4, card->mate, 32)
        && sqlite3_step(statement) == SQLITE_DONE;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

bool ts_shelf_import(TsShelf *shelf, const TsExisting *items, size_t count) {
    if (!shelf || !shelf->db || !items || !count || count > 9999 || !point_empty(shelf->current)
        || !ts_begin_db(shelf->db))
        return false;
    int n;
    bool ok = scalar(shelf->db, "SELECT count(*) FROM runs", &n) && !n;
    for (size_t i = 0; ok && i < count; i++) {
        const TsExisting *c = items + i;
        ok = c->card.slot > 0 && c->card.slot <= 9999
             && c->card.flags == (TL_INITIALIZED | TL_STARTED)
             && shelf->pilot.slot(shelf->pilot.context, c->card.slot) == TSLOT_VALID
             && add(shelf, c);
    }
    return ts_finish_db(shelf->db, ok);
}

static bool no_move(TsShelf *shelf, PointID key) {
    sqlite3_stmt *statement = NULL;
    bool ok =
        sqlite3_prepare_v2(shelf->db, "SELECT 1 FROM changes WHERE run=? AND phase<=3 LIMIT 1", -1,
                           &statement, NULL)
            == SQLITE_OK
        && ts_id(statement, 1, key) && sqlite3_step(statement) == SQLITE_DONE;
    return sqlite3_finalize(statement) == SQLITE_OK && ok;
}

static unsigned apply(TsShelf *shelf, const TlRequest *request, TlResponse *response) {
    if (request->op == TL_LIST)
        return catalog(shelf, request->page, response);
    if (point_empty(request->id))
        return TL_WRONG;
    if (request->op == TL_RELEASE) {
        if (!point_empty(shelf->current) && !point_equal(request->id, shelf->current))
            return TL_WRONG;
        shelf->current = (PointID){0};
        shelf->bound = shelf->entered = false;
        return catalog(shelf, 0, response);
    }
    if (request->op == TL_LINK || request->op == TL_PRIOR)
        return TL_NO_DUO; /* not a legacy save importer */
    if (!no_move(shelf, request->id))
        return TL_PENDING;
    if (!point_empty(shelf->current) && !point_equal(shelf->current, request->id))
        return TL_PENDING;
    if (request->op == TL_CREATE) {
        if (!tl_name(request->name) || !request->wing[0] || request->wing[TL_WING - 1]
            || ts_zero(request->mate) || !memcmp(request->mate, shelf->pilot.owner, 32))
            return TL_WRONG;
        TsExisting fresh = {.card = {.id = request->id, .slot = ts_reserve_slot(shelf)}};
        memcpy(fresh.owner, shelf->pilot.owner, 32);
        memcpy(fresh.gameplay, shelf->pilot.content.gameplay, 32);
        memcpy(fresh.card.mate, request->mate, 32);
        memcpy(fresh.card.name, request->name, TL_NAME);
        memcpy(fresh.card.wing, request->wing, TL_WING);
        if (!fresh.card.slot || !add(shelf, &fresh))
            return TL_WRONG;
    }
    TlCard card;
    PointBook prior;
    if (!ts_shelf_read(shelf, request->id, &card, &prior))
        return TL_WRONG;
    if (card.flags & TL_FOREIGN)
        return TL_DIFFERENT;
    if (card.flags & TL_MISSING)
        return TL_NO_SAVE;
    if (request->op == TL_SELECT || request->op == TL_CREATE) {
        if (!point_empty(shelf->current))
            return TL_PENDING;
        shelf->current = request->id;
        response->selected = card;
        return TL_OK;
    }
    if (!point_equal(shelf->current, card.id))
        return TL_WRONG;
    bool bind = request->op == TL_BOUND;
    if (bind) {
        if (request->page > 1 || (shelf->entered || shelf->bound)
            || (!request->page && (card.flags & TL_STARTED)) || (card.flags & TL_EMPTY))
            return TL_NO_SAVE;
        shelf->bound = true;
    } else {
        if (!shelf->bound || (request->op != TL_ENTERED && request->op != TL_ADVANCE)
            || (request->op == TL_ADVANCE) != shelf->entered)
            return TL_WRONG;
        if (!ts_book(request->book)) {
            if (request->op != TL_ENTERED
                || memcmp(&request->book, &(PointBook){0}, sizeof request->book))
                return TL_DAMAGED;
        }
        shelf->entered = true;
    }
    PointBook next = (bind || !request->book.cycle) ? prior : request->book;
    if (prior.cycle
        && (next.cycle < prior.cycle || next.cycle > prior.cycle + 1
            || (next.cycle == prior.cycle && (prior.cleared & ~next.cleared))))
        return TL_PENDING;
    /* Display recency only. The last published recovery receipt is separate. */
    sqlite3_stmt *statement = NULL;
    bool ok = sqlite3_prepare_v2(
                  shelf->db,
                  "UPDATE runs SET phase=?,book=?,mission=?,"
                  " entered=CASE WHEN ? THEN max(1+coalesce((SELECT max(entered) FROM runs),0),"
                  " CAST(strftime('%s','now') AS INTEGER)*1000) ELSE entered END"
                  " WHERE id=? AND gameplay=?",
                  -1, &statement, NULL)
                  == SQLITE_OK
              && ts_int(statement, 1, bind ? (request->page ? 2 : 1) : 2)
              && ts_bind(statement, 2, &next, sizeof next)
              && ts_int(statement, 3, (bind || !request->mission) ? card.mission : request->mission)
              && ts_int(statement, 4, !bind) && ts_id(statement, 5, card.id)
              && ts_bind(statement, 6, shelf->pilot.content.gameplay, 32)
              && sqlite3_step(statement) == SQLITE_DONE && sqlite3_changes(shelf->db) == 1;
    if (sqlite3_finalize(statement) != SQLITE_OK || !ok
        || !ts_shelf_read(shelf, card.id, &response->selected, NULL)
        || (response->selected.flags & (TL_FOREIGN | TL_MISSING | TL_EMPTY)))
        return TL_DAMAGED;
    return TL_OK;
}

bool ts_shelf_request(TsShelf *shelf, const TlRequest *request, TlResponse *out) {
    if (!shelf || !shelf->db || !request || !out || !request->serial || request->magic != TL_MAGIC
        || !point_equal(request->session, shelf->pilot.session)
        || memcmp(request->owner, shelf->pilot.local, 32) || request->serial < shelf->serial)
        return false;
    if (request->serial == shelf->serial) {
        if (memcmp(request, &shelf->request, sizeof *request))
            return false;
        *out = shelf->reply;
        return true;
    }
    if (!ts_begin_db(shelf->db))
        return false;
    TsShelf next = *shelf;
    TlResponse reply = {.magic = TL_MAGIC, .serial = request->serial, .session = request->session};
    unsigned code = apply(&next, request, &reply);
    bool persisted = ts_finish_db(shelf->db, code == TL_OK);
    if (!code && !persisted)
        return false;
    if (code)
        reply = (TlResponse){.magic = TL_MAGIC,
                             .serial = request->serial,
                             .session = request->session,
                             .code = code};
    else
        *shelf = next;
    shelf->serial = request->serial;
    shelf->request = *request;
    shelf->reply = reply;
    *out = reply;
    return true;
}

bool ts_shelf_connect(const TsShelf *shelf, const TDSelection *selection, TlPort *port) {
    if (!shelf || !shelf->db || !port || !selection || selection->status != TDP_MATCH
        || !tdp_ready(selection) || tdp_compare(selection, &shelf->pilot.content) != TD_COMPATIBLE
        || shelf->serial)
        return false;
    *port = (TlPort){.trusted = shelf->pilot.content, .session = shelf->pilot.session};
    memcpy(port->member, shelf->pilot.owner, 32);
    memcpy(port->local, shelf->pilot.local, 32);
    atomic_init(&port->phase, TL_PORT_IDLE);
    atomic_init(&port->exchanging, false);
    atomic_init(&port->sample_number, 0);
    return true;
}

bool ts_shelf_service(TsShelf *shelf, TlPort *p) {
    if (!shelf || !shelf->db || !p
        || atomic_load_explicit(&p->phase, memory_order_acquire) != TL_PORT_WAITING
        || !point_equal(p->session, shelf->pilot.session)
        || memcmp(p->member, shelf->pilot.owner, 32)
        || memcmp(&p->trusted, &shelf->pilot.content, sizeof p->trusted))
        return false;
    TlResponse response;
    if (!ts_shelf_request(shelf, &p->request, &response))
        response = (TlResponse){.magic = TL_MAGIC,
                                .session = p->session,
                                .serial = p->request.serial,
                                .code = TL_UNAVAILABLE};
    p->response = response;
    atomic_store_explicit(&p->phase, TL_PORT_SERVED, memory_order_release);
    return true;
}
