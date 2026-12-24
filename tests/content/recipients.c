/* Two machines can have different runtime seats for the same event members.
   These samples contain only synthetic ordinals and local generations. */
#include "content/recipients.h"
#include <assert.h>
#include <stdio.h>

static TrSample sample(const TrOccupant members[2]) {
    return (TrSample){
        .query = {.scope = {1}, .occurrence = 10, .number = 5500, .dispatch = TR_MEMBERS},
        .first = 100,
        .width = 128,
        .expected = 2,
        .count = 2,
        .members = members,
        .local_attempt = 8,
        .sequence = 1};
}

static TrBinding stable_pair(TrSample *current) {
    TrSample first = *current;
    TrBinding binding;
    current->sequence++;
    assert(tr_stable(&first, current, &binding));
    current->sequence++;
    return binding;
}

static void test_partner_confirms_identity_but_never_selects_our_seat(void) {
    TrOccupant local[] = {
        {.part = 110, .seat = 8, .resident = true, .generation = 11},
        {.part = 209, .seat = 7, .resident = true, .generation = 12, .helper = true}};
    TrOccupant remote[] = {
        {.part = 209, .seat = 2, .resident = true, .generation = 14, .helper = true},
        {.part = 110, .seat = 3, .resident = true, .generation = 17}};
    TrSample here = sample(local), there = sample(remote);
    there.local_attempt = 25;
    TrBinding ours = stable_pair(&here), theirs = stable_pair(&there);
    assert(tr_which(&ours.common, &theirs.common));

    uint16_t seat = UINT16_MAX;
    assert(tr_combat_seat(&ours, &here, &theirs.common, 10, &seat));
    assert(seat == 8);
    assert(tr_combat_seat(&theirs, &there, &ours.common, 10, &seat));
    assert(seat == 3);
    assert(!tr_combat_seat(&ours, &here, &theirs.common, 109, &seat)); // helper
    assert(!tr_combat_seat(&ours, &here, &theirs.common, 11, &seat));  // not a member

    local[0].generation++;
    assert(!tr_combat_seat(&ours, &here, &theirs.common, 10, &seat));
    local[0].generation--;
    theirs.common.query.occurrence++;
    assert(!tr_combat_seat(&ours, &here, &theirs.common, 10, &seat));
}

static void test_incomplete_or_ambiguous_group_is_not_a_recipient(void) {
    TrOccupant actors[] = {{.part = 100, .seat = 9, .resident = true, .generation = 1},
                           {.part = 227, .seat = 1, .resident = true, .generation = 1}};
    TrSample before = sample(actors);
    TrSample after = before;
    TrBinding binding;
    after.sequence++;
    assert(tr_stable(&before, &after, &binding));
    after.sequence++;
    assert(!tr_stable(&before, &after, &binding)); // a missing observation
    after.sequence--;
    after.count--;
    assert(!tr_stable(&before, &after, &binding)); // not the whole group
    after.count++;
    actors[1].seat = actors[0].seat;
    assert(!tr_complete(&after, &binding));
    actors[1].seat = 1;
    actors[1].part = actors[0].part;
    assert(!tr_complete(&after, &binding));
    actors[1].part = 228;
    assert(!tr_complete(&after, &binding)); // outside this map
}

int main(void) {
    test_partner_confirms_identity_but_never_selects_our_seat();
    test_incomplete_or_ambiguous_group_is_not_a_recipient();
    puts("Recipients: local binding, generation, repeated visits and incomplete groups.");
    return 0;
}
