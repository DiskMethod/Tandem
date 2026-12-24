/* Exercise the actual module structs, not a second description of the layout.
   The Go test supplies replies and reads the requests over pipes. */
#include "library/protocol.h"
#include <stdio.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

int main(void) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    const PointID session = {{1, 2, 3}}, run = {{4, 5, 6}}, receipt = {{7, 8, 9}};
    const PointBook book = {.cleared = 5, .locked = 8, .available = 2, .chapter = 4, .cycle = 2};
    TlResponse list;
    PointResponse backup;
    if (!fread(&list, sizeof list, 1, stdin) || !fread(&backup, sizeof backup, 1, stdin)
        || fgetc(stdin) != EOF)
        return 1;
    if (!tl_catalog(&list) || list.magic != TL_MAGIC || list.code != TL_OK
        || !point_equal(list.session, session) || list.serial != 17 || list.total != 1
        || !point_equal(list.last, run) || list.selected.slot != 42 || list.selected.clears != 2
        || strcmp(list.selected.name, "RAVENS") || strcmp(list.cards[0].wing, "Pilot B"))
        return 2;
    if (backup.magic != POINT_MAGIC || !point_equal(backup.session, session)
        || backup.code != P_SAFE || backup.serial != 31 || backup.room != 13
        || !point_wire(&backup.wire, backup.room) || backup.wire.serial != backup.serial
        || !(backup.wire.flags & PW_STEADY) || memcmp(&backup.wire.book, &book, sizeof book)
        || !point_equal(backup.wire.history[0], receipt) || point_slot(&backup.ui, receipt) != 0
        || backup.ui.rows[0].count != 2 || backup.ui.rows[0].cycle != 2
        || backup.ui.flags != (PV_CURRENT | PV_PROTECTED))
        return 3;

    const TDContentStamp content = td_content_stamp();
    const TlRequest update = {.magic = TL_MAGIC,
                              .op = TL_ADVANCE,
                              .session = session,
                              .serial = 18,
                              .owner = {7},
                              .id = run,
                              .mission = 4010,
                              .book = book};
    const PointRequest vote = {.magic = POINT_MAGIC,
                               .flags = PR_REST | PR_GARAGE | PR_LIST | PR_BOOKS,
                               .session = session,
                               .owner = {7},
                               .partner = {8},
                               .room = 13,
                               .serial = 32,
                               .command = 19,
                               .action = PO_VOTE,
                               .target = receipt,
                               .book = book,
                               .peer = backup.wire,
                               .credited = 4,
                               .campaign = run};
    const TlRequest rename_card = {.magic = TL_MAGIC,
                                   .op = TL_RENAME,
                                   .session = session,
                                   .serial = 19,
                                   .owner = {7},
                                   .id = run,
                                   .name = "NIGHT SKY"};
    const TlRequest delete_card = {.magic = TL_MAGIC,
                                   .op = TL_DELETE,
                                   .session = session,
                                   .serial = 20,
                                   .owner = {7},
                                   .id = run};
    return fwrite(&content, sizeof content, 1, stdout) && fwrite(&update, sizeof update, 1, stdout)
                   && fwrite(&vote, sizeof vote, 1, stdout)
                   && fwrite(&rename_card, sizeof rename_card, 1, stdout)
                   && fwrite(&delete_card, sizeof delete_card, 1, stdout)
               ? 0
               : 4;
}
