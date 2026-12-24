#include "library/state.h"
#include <assert.h>
#include <stdio.h>

static TlSignal proposal(void) {
    return (TlSignal){.magic = TL_SIGNAL,
                      .mode = TL_NEW,
                      .id = {{12}},
                      .origin = {{3}},
                      .content = td_content_stamp(),
                      .name = "ASH",
                      .flags = TL_YES};
}

static TlCard original(void) {
    return (TlCard){.id = {{3}},
                    .name = "ORIGINAL DUO",
                    .wing = "Pilot",
                    .mate = {99},
                    .slot = 1,
                    .flags = TL_STARTED | TL_INITIALIZED | TL_CAN_COPY,
                    .cycle = 2};
}

/* The library includes every gameplay, even while Original is running.
   A copied campaign has its own slot but is never itself a source. */
static void library(void) {
    TlResponse list = {.flags = (6u << TL_INSTALLED_SHIFT) | (TD_GAMEPLAY << TL_ACTIVE_SHIFT),
                       .count = 3,
                       .total = 3};
    list.cards[0] = original();
    for (unsigned i = TD_ARMOURY; i <= TD_INFERNO; ++i) {
        TlCard copy = original();
        copy.id = (PointID){{10 + i}};
        copy.origin = list.cards[0].id;
        copy.slot = i + 1;
        copy.flags = TL_STARTED | TL_INITIALIZED | (i << TL_GAMEPLAY_SHIFT);
        list.cards[i] = copy;
        copy.flags |= TL_CAN_COPY;
        assert(!tl_card(&copy));
    }
    assert(tl_catalog(&list));
    TlLibrary local = {0};
    assert(tl_choose(&local, &list.cards[TD_GAMEPLAY], false));
    assert(point_empty(local.flight.mine.origin)); /* Loading isn't another copy. */
    list.resume = (TlTransition){.op = TL_CREATE_AGAIN, .target = TD_GAMEPLAY, .name = "NEW"};
    assert(tl_catalog(&list)); /* Fresh start. */
    list.start = list.cards[0];
    list.resume.id = list.start.id;
    assert(tl_catalog(&list) == (TD_GAMEPLAY != TD_ORIGINAL));
    list.start = list.cards[TD_ARMOURY];
    list.resume.id = list.start.id;
    assert(!tl_catalog(&list));
}

static void consent(void) {
    TlLibrary guest = {0};
    assert(tl_browse(&guest));
    TlFlight *a = &guest.flight;
    a->room = 11;
    a->mate = 546;
    TlSignal host = proposal();
    TlSignal other = host;
    other.content = td_stamp_for(TD_GAMEPLAY == TD_ARMOURY ? TD_INFERNO : TD_ARMOURY);
    TlFlight mismatch = *a;
    assert(!tl_receive(&mismatch, 11, 546, &other, sizeof other, 9));
    assert(mismatch.error == TL_DIFFERENT && !mismatch.approval);
    assert(tl_receive(a, 11, 546, &host, sizeof host, 10));
    assert(!tl_sign(&guest));
    TlFlight failed = *a;
    tl_error(&failed, TL_NO_ORIGINAL);
    assert(!failed.reviewed && tl_valid_signal(&failed.mine) && failed.mine.flags == TL_REJECT);
    assert(tl_same_choice(&failed.mine, &host));
    a->source = original();
    a->proof = (PointID){{4}};
    if (TD_GAMEPLAY == TD_ORIGINAL) {
        assert(!tl_sign(&guest));
        return;
    }
    assert(tl_sign(&guest) && tl_valid_signal(&a->mine));
    tl_barrier(a, 11);
    assert(!a->approval);
    host.flags |= TL_HISTORY;
    host.history[0] = (PointID){{9}};
    TlFlight wrong = *a;
    assert(tl_receive(&wrong, 11, 546, &host, sizeof host, 12));
    tl_barrier(&wrong, 13);
    assert(!wrong.approval && wrong.error == TL_BAD_LOAD);
    host.history[0] = a->proof;
    assert(tl_receive(a, 11, 546, &host, sizeof host, 14));
    tl_barrier(a, 15);
    assert(a->approval && !a->prepared);
    host.origin = (PointID){0};
    host.flags = TL_YES;
    host.history[0] = (PointID){0};
    assert(!tl_receive(a, 11, 546, &host, sizeof host, 16));
    assert(a->error == TL_DISAGREE);
}

int main(void) {
    library();
    consent();
    printf("%s: only shared Originals can seed a supported overhaul.\n",
           td_gameplay_name(TD_GAMEPLAY));
    return 0;
}
