#ifndef TANDEM_STORAGE_INTERNAL_H
#define TANDEM_STORAGE_INTERNAL_H
#include "library/storage/shelf.h"
bool ts_stage_transaction(TsShelf *, const TsReceipt *, const TsCapture *, PointID,
                          const uint8_t peer[32], const TsProof *);
uint32_t ts_reserve_slot(TsShelf *);
bool ts_load_joint(TsShelf *, const TlCard *, PointID, TsReceipt *, TsVisitor, void *);
bool ts_backup_rows(TsShelf *, const TlCard *, PointID out[POINT_LIMIT], size_t *);
bool ts_backup_view(TsShelf *, const TlCard *, const PointID offered[POINT_LIMIT], PointDisplay *,
                    unsigned *);
bool ts_finish_move_copy(TsShelf *, const TlCard *, const TsReceipt *);

static inline bool ts_same_key(const TsReceipt *a, const TsReceipt *b) {
    return point_equal(a->campaign, b->campaign) && point_equal(a->receipt, b->receipt)
           && point_equal(a->previous, b->previous) && a->mission == b->mission
           && !memcmp(&a->content, &b->content, sizeof a->content)
           && !memcmp(&a->book, &b->book, sizeof a->book);
}

/* Time-limited worker transactions. Every binding is a value, never SQL. */
static inline bool ts_zero(const uint8_t a[32]) {
    return !memcmp(a, (const uint8_t[32]){0}, 32);
}

static inline bool ts_book_within(PointBook book, uint64_t mask) {
    return book.cycle > 0 && book.cycle <= 10000 && (book.cleared | book.available)
           && !((book.available | book.cleared | book.locked) & ~mask)
           && !(book.available & (book.cleared | book.locked));
}

static inline bool ts_book(PointBook book) {
    return ts_book_within(book, TD_PROGRESS_MASK);
}

static inline bool ts_query(sqlite3 *db, const char *sql) {
    return sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
}

static inline bool ts_begin_db(sqlite3 *db) {
    return sqlite3_get_autocommit(db) != 0 && ts_query(db, "BEGIN IMMEDIATE");
}

static inline bool ts_finish_db(sqlite3 *db, bool success) {
    if (success && ts_query(db, "COMMIT"))
        return true;
    if (!sqlite3_get_autocommit(db))
        ts_query(db, "ROLLBACK");
    return false;
}

static inline bool ts_bytes(sqlite3_stmt *statement, int column, void *out, size_t n) {
    if (sqlite3_column_type(statement, column) != SQLITE_BLOB
        || sqlite3_column_bytes(statement, column) != (int)n)
        return false;
    const void *p = sqlite3_column_blob(statement, column);
    if (!p)
        return false;
    memcpy(out, p, n);
    return true;
}

static inline bool ts_id(sqlite3_stmt *statement, int i, PointID id) {
    return sqlite3_bind_blob(statement, i, id.b, 16, SQLITE_TRANSIENT) == SQLITE_OK;
}

static inline bool ts_bind(sqlite3_stmt *statement, int i, const void *ptr, size_t bytes) {
    return bytes > 0 && bytes <= INT32_MAX
           && sqlite3_bind_blob(statement, i, ptr, (int)bytes, SQLITE_STATIC) == SQLITE_OK;
}

static inline bool ts_int(sqlite3_stmt *statement, int i, sqlite3_int64 v) {
    return sqlite3_bind_int64(statement, i, v) == SQLITE_OK;
}
#endif
