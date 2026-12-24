/* The same executable source can be compiled against different table
   images. stdin/out are a local test pipe; no Steam, launcher or AC6. */
#include "library/state.h"
#include "campaign/catalog.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static TlSignal choice(void) {
    TlLibrary v = {0};
    const char name[TL_NAME] = "TWO";
    assert(tl_offer(&v, TL_NEW, name));
    v.flight.mine.id = (PointID){{1}};
    return v.flight.mine;
}

static TlLibrary browse(void) {
    return (TlLibrary){.flight = {.mode = TL_BROWSE, .room = 23, .mate = 18}};
}

static void journal(void) {
    uint64_t seen = 0;
    assert(!td_mission_at(TD_PROGRESS_COUNT) && !bit_for(0) && !bit_for(-1) && !bit_for(65537));
    for (unsigned i = 0; i < TD_PROGRESS_COUNT; i++) {
        uint16_t id = td_mission_at(i);
        uint64_t bit = bit_for(id);
        if (!id) {
            assert(!(TD_PROGRESS_MASK & (UINT64_C(1) << i)));
            continue;
        }
        assert(contract(id) && bit == (UINT64_C(1) << i) && !(seen & bit));
        seen |= bit;
    }
    assert(seen == ALL_CONTRACTS && td_mission_at(0) == 2010 && td_mission_at(58) == 7990);
    assert(bit_for(2010) == 1 && bit_for(2080) == (UINT64_C(1) << 7));
    assert(group_mask(contract(2080)) == (bit_for(2080) | bit_for(2250)));
    if (TD_PROGRESS_COUNT == 60) {
        if (TD_COUNT_CONTRACTS == 59)
            assert(!bit_for(2025) && !td_mission_at(2));
        assert(contracts[0].id == 2005 && bit_for(2005) == (UINT64_C(1) << 59));
        assert(td_mission_at(59) == 2005 && contracts[1].id == td_mission_at(0));
    }
}

static void evidence(void) {
    TDWatch w = {0};
    for (int i = 0; i < 250; i++)
        assert(!td_record(&w, 44, 12, 2010, 1000, TD_MAP_SPAN, 8, 102, 103));
    assert(!td_record(&w, 44, 12, 2010, 1500, TD_MAP_SPAN, 8, 102, 103));
    assert(td_current(&w, 44, 12, 2010, 1500) == TD_NONE);
    assert(td_record(&w, 44, 12, 2010, 1600, TD_MAP_SPAN, 8, 102, 103));
    assert(!td_record(&w, 44, 12, 2010, 1800, TD_MAP_SPAN, 8, 102, 103));
    assert(td_current(&w, 44, 12, 2010, 1800) == TD_MAP_SPAN);
    assert(td_current(&w, 44, 12, 2010, 7000) == TD_NONE);
    assert(td_current(&w, 45, 12, 2010, 1800) == TD_NONE);
    assert(td_current(&w, 44, 13, 2010, 1800) == TD_NONE);
    assert(td_current(&w, 44, 12, 2020, 1800) == TD_NONE);
    assert(!td_record(&w, 44, 12, 2010, 1900, TD_MAP_SPAN, 8, 102, 102));
    assert(td_current(&w, 44, 12, 2010, 1900) == TD_NONE);
    for (unsigned i = 0; i < 4; i++)
        td_record(&w, 44, 13, 2010, 2000 + 200 * i, TD_BINDING, 273, 0, 1);
    assert((w.reported & (1u << TD_BINDING)) && td_current(&w, 44, 13, 2010, 2680) == TD_NONE);
}

static void block(const TlSignal *message, unsigned problem) {
    TlLibrary v = browse();
    TlFlight *a = &v.flight;
    assert(!tl_receive(a, 23, 18, message, sizeof *message - 1, 120));
    assert(!tl_receive(a, 20, 18, message, sizeof *message, 130));
    assert(!tl_receive(a, 23, 19, message, sizeof *message, 140));
    assert(!a->error && !a->peer_at);
    assert(!tl_receive(a, 23, 18, message, sizeof *message, 150));
    assert(a->error == problem && !a->reviewed && !tl_sign(&v));
    assert(tl_valid_signal(&a->mine) && a->mine.flags == TL_REJECT && !a->mine.armed
           && !a->mine.recover && !a->peer_at && point_empty(a->mine.history[0]));
    assert(td_compatibility(&a->mine.content) == TD_COMPATIBLE);
    assert(point_empty(a->theirs.id) && !tl_same(message, message));
    tl_barrier(a, 160);
    assert(!a->approval && !a->prepared && !a->admitted && !tl_agreed(a, 23));
    /* Resume (including recovery) cannot reach the slot activation job. */
    TlCard card = {.id = {{1}},
                   .slot = 1,
                   .mate = {1},
                   .name = "TWO",
                   .wing = "OTHER",
                   .flags = TL_STARTED | TL_INITIALIZED};
    v = (TlLibrary){0};
    assert(tl_choose(&v, &card, true));
    a->room = 23;
    a->mate = 18;
    a->registered = true;
    a->mine.recover = 1;
    TlSignal resume = *message;
    resume.mode = TL_RESUME;
    resume.flags = TL_YES | TL_RECORDED | TL_READY | TL_PAIRED | TL_OCCUPIED;
    assert(!tl_receive(a, 23, 18, &resume, sizeof resume, 160));
    tl_barrier(a, 170);
    assert(a->error == problem && !a->prepared && !a->job.ticket && !a->approval);
    v = (TlLibrary){0};
    card.flags |= TL_FOREIGN | TL_UNFINISHED;
    assert(tl_card(&card) && !tl_choose(&v, &card, false) && !tl_reopen(&v, &card));
}

static void accept(const TlSignal *m) {
    TlLibrary v = browse();
    assert(tl_receive(&v.flight, 23, 18, m, sizeof *m, 200));
    assert(!v.flight.reviewed && tl_sign(&v));
    tl_barrier(&v.flight, 210);
    assert(v.flight.approval && !v.flight.prepared && !v.flight.job.ticket);
}

int main(int argc, char **argv) {
    journal();
    evidence();
    TlSignal s = choice();
    if (argc == 2 && !strcmp(argv[1], "emit")) {
        assert(fwrite(&s, sizeof s, 1, stdout) == 1);
    } else if (argc == 2) {
        assert(fread(&s, sizeof s, 1, stdin) == 1 && fgetc(stdin) == EOF);
        if (!strcmp(argv[1], "match"))
            accept(&s);
        else
            block(&s, !strcmp(argv[1], "gameplay") ? TL_DIFFERENT : TL_TABLES);
    } else {
        accept(&s);
        for (unsigned j = 0; j < 32; j++) {
            TlSignal x = s;
            x.content.gameplay[j] ^= 1;
            block(&x, TL_DIFFERENT);
            x = s;
            x.content.registry[j] ^= 1;
            block(&x, TL_TABLES);
        }
        puts("Content: stable receipts; all 64 stamp bytes, roles, denied resume and bounded "
             "evidence.");
    }
    return 0;
}
