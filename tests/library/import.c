/* Import synthetic campaign records from prior_cards.py into a temporary database. */
#include "library/storage/prior.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
#define CHECK(x)                                            \
    do {                                                    \
        if (!(x)) {                                         \
            fprintf(stderr, "card %d: %s\n", __LINE__, #x); \
            return 1;                                       \
        }                                                   \
    } while (0)

static TsSlot lookup(void *p, uint32_t n) {
    return n == 27 ? *(TsSlot *)p : TSLOT_UNKNOWN;
}

static bool hash(const void *p, size_t n, uint8_t h[32]) {
#ifdef __APPLE__
    return n <= UINT32_MAX && CC_SHA256(p, (CC_LONG)n, h) != NULL;
#else
    return SHA256(p, n, h) != NULL;
#endif
}

static bool line(char *buf, size_t capacity, TsBytes *part) {
    if (!fgets(buf, (int)capacity, stdin))
        return false;
    size_t used = strlen(buf);
    if (!used || buf[used - 1] != '\n')
        return false;
    *part = (TsBytes){buf, used - 1};
    return true;
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    sqlite3 *db = NULL;
    CHECK(sqlite3_open(argv[1], &db) == SQLITE_OK);
    TsSlot health = TSLOT_VALID;
    TsAccount a = {.session = {{15}},
                   .content = td_content_stamp(),
                   .slot = lookup,
                   .context = &health,
                   .hash = hash};
    memset(a.owner, 17, 32);
    memset(a.local, 64, 32);
    TsShelf s;
    CHECK(ts_shelf_open(&s, db, &a));
    char control[32], main[34000], spare[34000];
    unsigned total = 0, ready = 0;
    TsExisting canonical = {0};
    while (fgets(control, sizeof control, stdin)) {
        unsigned expected, condition;
        CHECK(sscanf(control, "%u%u", &expected, &condition) == 2);
        TsPrior in = {.slot = 27, .settled = condition != 1};
        memset(in.mate, 34, 32);
        memset(in.pair, 51, 32);
        if (condition == 2)
            in.mate[0]++;
        if (condition == 3)
            in.pair[0]++;
        health = condition == 4 ? TSLOT_INVALID : TSLOT_VALID;
        CHECK(line(main, sizeof main, &in.primary) && line(spare, sizeof spare, &in.spare));
        TsExisting record;
        total++;
        TsPriorStatus status = ts_prior_read(&s, &in, &record);
        if (status != expected)
            fprintf(stderr, "case %u status=%u expected=%u\n", total, status, expected);
        CHECK(status == expected);
        if (status == TSP_READY) {
            CHECK(record.card.slot == 27 && record.recency == 1730000000100
                  && !memcmp(record.owner, a.owner, 32) && !memcmp(record.card.mate, in.mate, 32));
            CHECK(record.book.cleared == (UINT64_C(1) << 58) + 3 && record.book.cycle == 2);
            CHECK(!strcmp(record.card.name, "RAVENS") && !strcmp(record.card.wing, "Wing 雪"));
            if (condition == 5)
                CHECK(memcmp(record.gameplay, a.content.gameplay, 32));
            else {
                CHECK(!memcmp(record.gameplay, a.content.gameplay, 32));
                canonical = record;
            }
            ready++;
        } else
            CHECK(point_empty(record.card.id));
    }
    health = TSLOT_VALID;
    CHECK(ready >= 4 && ts_shelf_import(&s, &canonical, 1));
    TsExisting second = canonical;
    second.owner[0]++;
    CHECK(!ts_shelf_import(&s, &second, 1));
    TlRequest q = {.magic = TL_MAGIC, .op = TL_LIST, .session = a.session, .serial = 1};
    memcpy(q.owner, a.local, 32);
    TlResponse response;
    CHECK(ts_shelf_request(&s, &q, &response) && !response.code && response.total == 1
          && point_equal(response.last, canonical.card.id) && response.selected.clears == 3
          && response.selected.cycle == 2 && !response.flags);
    CHECK(sqlite3_close(db) == SQLITE_OK);
    printf("Prior cards: %u synthetic scenarios; %u readable. Stable ID, slot, Unicode caption and "
           "59-bit book retained.\n",
           total, ready);
    return 0;
}
