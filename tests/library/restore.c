#include "tests/library/restore_fixture.h"

int main(int argc, char **argv) {
    assert(argc == 3);
    Host a, b;
    prepare(&a, argv[1], 0);
    prepare(&b, argv[2], 1);
    seed(&a, &b);
    /* A lost primary must not prevent a cold read of a durable copy. */
    a.slots[a.original].state = TSLOT_INVALID;
    expect(&a, TL_SELECT, 0, TL_NO_SAVE);
    PointID list[POINT_LIMIT];
    size_t n = 0;
    assert(ts_cold_history(&b.reader, list, &n) && n == 5);
    PointDisplay ui;
    unsigned bad = 0;
    assert(ts_cold_display(&a.reader, list, &ui, &bad) && ui.count == 5 && !bad);
    TsCold stranger = a.reader;
    stranger.peer[1]++;
    assert(!ts_cold_display(&stranger, list, &ui, &bad) && !ui.count);
    a.unavailable = true;
    assert(!ts_cold_history(&a.reader, list, &n));
    a.unavailable = false;
    vote(&a, &b, 8);
    unsigned old_a = a.slot, old_b = b.slot;
    assert(ts_cold_export(&a.reader, point(8), save_local, &a));
    TsCapture stale = bytes(&a, a.slot, 1);
    assert(ts_cold_advance(&a.reader, point(8), &stale, NULL));
    assert(!ts_cold_withdraw(&a.reader, point(8), NULL));
    assert(ts_cold_withdraw(&b.reader, point(8), NULL));
    TsVote canceled = status(&b, 8, TSM_WITHDRAWN);
    assert(ts_cold_withdraw(&a.reader, point(8), &canceled));
    check_active_slot(&a, a.original, 5);
    check_active_slot(&b, b.original, 5);
    vote(&a, &b, 9);
    assert(a.slot != old_a && b.slot != old_b);
    PointID ballot = point(9);
    expect(&a, TL_SELECT, 0, TL_PENDING);
    assert(ts_cold_export(&a.reader, ballot, save_local, &a)
           && ts_cold_export(&b.reader, ballot, save_local, &b));
    assert(!ts_cold_export(&b.reader, ballot, save_local, &b));
    TsCapture x = bytes(&a, a.slot, 1), y = bytes(&b, b.slot, 1);
    assert(!ts_cold_advance(&a.reader, ballot, &y, NULL));
    b.slots[b.slot].b[0] ^= 1;
    assert(!ts_cold_advance(&b.reader, ballot, &y, NULL));
    b.slots[b.slot].b[0] ^= 1;
    assert(ts_cold_advance(&a.reader, ballot, &x, NULL));
    TsVote not_ready = status(&b, 9, TSM_RESERVED);
    assert(!ts_cold_advance(&a.reader, ballot, &x, &not_ready));
    assert(ts_cold_advance(&b.reader, ballot, &y, NULL));
    TsVote both = status(&b, 9, TSM_VERIFIED);
    a.racing = true;
    assert(!ts_cold_advance(&a.reader, ballot, &x, &both));
    a.racing = false;
    check_active_slot(&a, a.original, 5);
    status(&a, 9, TSM_VERIFIED);
    assert(ts_cold_advance(&a.reader, ballot, &x, &both));
    check_active_slot(&a, a.slot, 1);
    check_active_slot(&b, b.original, 5);
    /* Process lifetime ends between the two durable local switches. */
    reopen(&a);
    reopen(&b);
    expect(&a, TL_SELECT, 0, TL_PENDING);
    expect(&b, TL_SELECT, 0, TL_PENDING);
    TsVote applied = status(&a, 0, TSM_APPLIED);
    assert(!ts_cold_advance(&a.reader, ballot, &x, &both));
    assert(point_equal(applied.proposal.receipt, ballot));
    assert(ts_cold_advance(&b.reader, ballot, &y, &applied));
    assert(ts_cold_advance(&b.reader, ballot, &y, &applied));
    TsVote done = status(&b, 9, TSM_FINISHED);
    assert(ts_cold_advance(&a.reader, ballot, &x, &done));
    status(&a, 9, TSM_FINISHED);
    assert(!ts_cold_advance(&a.reader, ballot, &x, &done));
    assert(ts_cold_history(&b.reader, list, &n) && n == 5 && point_equal(list[0], ballot));
    assert(ts_cold_display(&a.reader, list, &ui, &bad) && ui.count == 5 && !bad);
    assert(ui.rows[0].count == 1 && ui.rows[0].last == 0 && ui.rows[1].count == 5);
    assert(a.slots[a.original].a[0] == 5 && b.slots[b.original].a[0] == 15);
    check_active_slot(&a, a.slot, 1);
    check_active_slot(&b, b.slot, 1);
    expect(&a, TL_SELECT, 0, 0);
    expect(&b, TL_SELECT, 0, 0);
    assert(sqlite3_close(a.db) == SQLITE_OK && sqlite3_close(b.db) == SQLITE_OK);
    puts("Cold restore: a damaged original, two votes, withdrawal, local readback, split restart, "
         "no overwrite.");
    return 0;
}
