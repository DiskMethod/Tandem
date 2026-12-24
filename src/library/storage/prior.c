/* Normalize completed Tandem campaign records before catalog import.
   Compare claims only after validating each exact original JSON body.
   The primary record is committed first. A lagging spare is normal,
   but disagreement about the immutable run is never a reason to guess. */
#include "library/storage/prior.h"
#include "library/storage/storage.h"
#include <stdio.h>

typedef struct {
    TsExisting row;
    uint8_t pair[32], members[2][32];
    uint64_t created;
    unsigned version;
    bool legacy, paired, started, initialized;
} PriorCard;

static bool digest(const char *s, size_t n, uint8_t value[32]) {
    if (!s || n != 64)
        return false;
    for (size_t i = 0; i < 64; i++) {
        unsigned c = (unsigned char)s[i];
        if (c >= '0' && c <= '9')
            c -= '0';
        else if (c >= 'a' && c <= 'f')
            c = c - 'a' + 10;
        else
            return false;
        if (i & 1)
            value[i / 2] |= c;
        else
            value[i / 2] = (uint8_t)(c << 4);
    }
    return !ts_zero(value);
}

static bool unpack(TsBytes in, TsHash hash, TsBytes *body) {
    const char prefix[] = "{\"Data\":", digest_field[] = ",\"SHA256\":\"", suffix[] = "\"}";
    size_t front = sizeof prefix - 1, end = sizeof suffix - 1,
           tail = sizeof digest_field - 1 + 64 + end;
    if (!in.data || in.bytes > 32768 || in.bytes <= front + tail)
        return false;
    const char *p = in.data;
    if (memcmp(p, prefix, front) || memcmp(p + in.bytes - end, suffix, end)
        || memcmp(p + in.bytes - tail, digest_field, sizeof digest_field - 1))
        return false;
    *body = (TsBytes){p + front, in.bytes - front - tail};
    uint8_t actual[32], expected[32];
    return !memchr(body->data, 0, body->bytes) && digest(p + in.bytes - end - 64, 64, expected)
           && hash(body->data, body->bytes, actual) && !memcmp(actual, expected, 32);
}

/* Verify a complete, fixed grammar, including duplicates, nested types
   and exact integers (the mission mask can exceed 2^53). */
enum {
    DOC,
    VERSION,
    SLOT,
    OWNER,
    PAIR,
    ID,
    MEMBERS,
    M0,
    M1,
    NAME,
    WING,
    LEGACY,
    INITIALIZED,
    STARTED,
    PAIRED,
    CREATED,
    ENTERED,
    BOOK,
    CLEARED,
    LOCKED,
    AVAILABLE,
    CHAPTER,
    CYCLE,
    MISSION,
    PROFILE,
    ID0,
    COUNT = ID0 + 16
};

static int key_index(const char *key) {
    static const char *keys[ID0] = {"$",
                                    "$.Version",
                                    "$.Slot",
                                    "$.Owner",
                                    "$.Partner",
                                    "$.ID",
                                    "$.Members",
                                    "$.Members[0]",
                                    "$.Members[1]",
                                    "$.Name",
                                    "$.Wing",
                                    "$.Legacy",
                                    "$.Initialized",
                                    "$.Started",
                                    "$.Paired",
                                    "$.Created",
                                    "$.Entered",
                                    "$.Book",
                                    "$.Book.Cleared",
                                    "$.Book.Locked",
                                    "$.Book.Available",
                                    "$.Book.Chapter",
                                    "$.Book.Cycle",
                                    "$.Mission",
                                    "$.Profile"};
    for (int j = 0; j < ID0; j++)
        if (!strcmp(keys[j], key))
            return j;
    if (!strncmp(key, "$.ID[", 5)) {
        char path[16];
        for (int j = 0; j < 16; j++) {
            snprintf(path, sizeof path, "$.ID[%d]", j);
            if (!strcmp(key, path))
                return ID0 + j;
        }
    }
    return -1;
}

static bool field(PriorCard *d, int index, const char *kind, sqlite3_stmt *statement) {
    TsExisting *existing = &d->row;
    if (index == DOC || index == BOOK)
        return !strcmp(kind, "object");
    if (index == ID || index == MEMBERS)
        return !strcmp(kind, "array");
    if (index >= LEGACY && index <= PAIRED) {
        bool on = !strcmp(kind, "true");
        if (!on && strcmp(kind, "false"))
            return false;
        switch (index) {
            case LEGACY:
                d->legacy = on;
                break;
            case INITIALIZED:
                d->initialized = on;
                break;
            case STARTED:
                d->started = on;
                break;
            case PAIRED:
                d->paired = on;
                break;
        }
        return true;
    }
    if (!strcmp(kind, "text")) {
        const char *s = (const char *)sqlite3_column_text(statement, 2);
        int n = sqlite3_column_bytes(statement, 2);
        if (!s || n <= 0 || memchr(s, 0, n))
            return false;
        switch (index) {
            case OWNER:
                return digest(s, n, existing->owner);
            case PAIR:
                return digest(s, n, d->pair);
            case M0:
            case M1:
                return digest(s, n, d->members[index - M0]);
            case PROFILE:
                return digest(s, n, existing->gameplay);
            case NAME:
            case WING:
                if (n >= (index == NAME ? TL_NAME : TL_WING))
                    return false;
                for (int j = 0; j < n; j++)
                    if ((unsigned char)s[j] < 32 || (unsigned char)s[j] == 127
                        || strchr("<>%&{}", (unsigned char)s[j]))
                        return false;
                if (s[0] == ' ' || s[n - 1] == ' ')
                    return false;
                memcpy(index == NAME ? existing->card.name : existing->card.wing, s, n);
                return true;
            default:
                return false;
        }
    }
    if (strcmp(kind, "integer") || sqlite3_column_type(statement, 2) != SQLITE_INTEGER)
        return false;
    int64_t v = sqlite3_column_int64(statement, 2);
    if (v < 0)
        return false;
    if (index >= ID0) {
        if (v > 255)
            return false;
        existing->card.id.b[index - ID0] = (uint8_t)v;
        return true;
    }
    switch (index) {
        case CREATED:
            d->created = v;
            return v > 0;
        case ENTERED:
            existing->recency = v;
            return true;
        case CLEARED:
            existing->book.cleared = v;
            return true;
        case LOCKED:
            existing->book.locked = v;
            return true;
        case AVAILABLE:
            existing->book.available = v;
            return true;
    }
    if (v > UINT32_MAX)
        return false;
    switch (index) {
        case VERSION:
            d->version = (unsigned)v;
            return v == 1 || v == 2;
        case SLOT:
            existing->card.slot = (uint32_t)v;
            return v > 0 && v <= 9999;
        case CHAPTER:
            existing->book.chapter = (uint32_t)v;
            return true;
        case CYCLE:
            existing->book.cycle = (uint32_t)v;
            return true;
        case MISSION:
            existing->card.mission = (uint32_t)v;
            return true;
        default:
            return false;
    }
}

static bool prior_decode(TsShelf *shelf, TsBytes source, PriorCard *d) {
    TsBytes body;
    if (!unpack(source, shelf->pilot.hash, &body))
        return false;
    sqlite3_stmt *statement = NULL;
    *d = (PriorCard){0};
    uint64_t seen = 0;
    int step = 0;
    bool ok =
        sqlite3_prepare_v2(
            shelf->db,
            "SELECT fullkey,type,atom FROM json_tree(CASE WHEN json_valid(?1) THEN ?1 END)", -1,
            &statement, NULL)
            == SQLITE_OK
        && sqlite3_bind_text(statement, 1, body.data, (int)body.bytes, SQLITE_STATIC) == SQLITE_OK;
    while (ok && (step = sqlite3_step(statement)) == SQLITE_ROW) {
        const char *path = (const char *)sqlite3_column_text(statement, 0);
        const char *kind = (const char *)sqlite3_column_text(statement, 1);
        if (!path || !kind || strlen(path) != (size_t)sqlite3_column_bytes(statement, 0)) {
            ok = false;
            break;
        }
        int i = key_index(path);
        ok = i >= 0 && i < COUNT && !(seen & (UINT64_C(1) << i)) && field(d, i, kind, statement);
        if (ok)
            seen |= UINT64_C(1) << i;
    }
    if (sqlite3_finalize(statement) != SQLITE_OK || step != SQLITE_DONE || !ok)
        return false;
    uint64_t expected = (UINT64_C(1) << COUNT) - 1;
    const char v1[] = "0495eea0e14e12d54db8b42975eef8f4f651872d33254256f5ada80e910218ad";
    uint8_t stock[32];
    TsExisting *existing = &d->row;
    if (!digest(v1, 64, stock))
        return false;
    if (d->version == 1) {
        expected &= ~(UINT64_C(1) << PROFILE);
        memcpy(existing->gameplay, stock, 32);
    }
    bool retail = !memcmp(stock, existing->gameplay, 32);
    if (seen != expected || (d->legacy && !retail) || (d->started && !d->initialized)
        || (existing->recency && !d->started) || memcmp(d->members[0], d->members[1], 32) >= 0)
        return false;
    if (!memcmp(existing->owner, d->members[0], 32))
        memcpy(existing->card.mate, d->members[1], 32);
    else if (!memcmp(existing->owner, d->members[1], 32))
        memcpy(existing->card.mate, d->members[0], 32);
    else
        return false;
    if (memcmp(&existing->book, &(PointBook){0}, sizeof existing->book)
        && !ts_book_within(existing->book, retail ? ((UINT64_C(1) << 59) - 1) : INT64_MAX))
        return false;
    existing->card.flags = (d->initialized ? TL_INITIALIZED : 0) | (d->started ? TL_STARTED : 0);
    return tl_card(&existing->card);
}

static bool same_origin(const PriorCard *a, const PriorCard *b) {
    const TsExisting *x = &a->row, *y = &b->row;
    return point_equal(x->card.id, y->card.id) && x->card.slot == y->card.slot
           && !memcmp(x->owner, y->owner, 32) && !memcmp(x->card.mate, y->card.mate, 32)
           && !memcmp(x->gameplay, y->gameplay, 32) && !memcmp(a->pair, b->pair, 32)
           && a->created == b->created && a->legacy == b->legacy
           && !strcmp(x->card.name, y->card.name);
}

TsPriorStatus ts_prior_read(TsShelf *shelf, const TsPrior *in, TsExisting *out) {
    if (!out)
        return TSP_DAMAGED;
    *out = (TsExisting){0};
    if (!shelf || !shelf->db || !shelf->pilot.hash || !in || !in->slot || in->slot > 9999)
        return TSP_DAMAGED;
    if (!in->settled || !point_empty(shelf->current))
        return TSP_PENDING;
    bool primary = in->primary.bytes != 0, spare = in->spare.bytes != 0;
    if (!primary && !spare)
        return TSP_NONE;
    PriorCard a = {0}, b = {0};
    if ((primary && !prior_decode(shelf, in->primary, &a))
        || (spare && !prior_decode(shelf, in->spare, &b)))
        return TSP_DAMAGED;
    if (primary && spare && !same_origin(&a, &b))
        return TSP_CONFLICT;
    if (!primary)
        return TSP_SPARE; /* an operator can investigate; no automatic rollback */
    if (a.row.card.slot != in->slot || memcmp(a.row.owner, shelf->pilot.owner, 32)
        || memcmp(in->mate, a.row.card.mate, 32) || memcmp(in->pair, a.pair, 32))
        return TSP_UNRELATED;
    if (!a.started || !a.paired || !a.initialized)
        return TSP_PENDING;
    if (shelf->pilot.slot(shelf->pilot.context, in->slot) != TSLOT_VALID)
        return TSP_DAMAGED;
    *out = a.row;
    return TSP_READY;
}
