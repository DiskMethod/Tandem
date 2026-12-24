#include "campaign/interactions/supply_policy.h"
#include <assert.h>
#include <stdio.h>

static void test_each_station_has_its_own_receipt(void) {
    uint8_t packed = supply_bits(SUPPLY_PRESSED, 0) | supply_bits(SUPPLY_CONSUMED, 2);
    assert(supply_stage(packed, 0) == SUPPLY_PRESSED);
    assert(supply_stage(packed, 1) == SUPPLY_ABSENT);
    assert(supply_stage(packed, 2) == SUPPLY_CONSUMED);
    assert(supply_stages_valid(packed, 5));
    assert(!supply_stages_valid(packed, 3));
    assert(!supply_stages_valid(0x40, 7)); // fourth site isn't part of the wire format
    for (unsigned byte = 0; byte <= UINT8_MAX; ++byte) {
        if (!supply_stages_valid((uint8_t)byte, 7)) {
            assert(byte > 63);
            continue;
        }
        uint8_t roundtrip = 0;
        for (unsigned i = 0; i < STATIONS; ++i)
            roundtrip |= supply_bits(supply_stage((uint8_t)byte, i), i);
        assert(roundtrip == byte);
    }
}

static void test_one_press_can_wait_for_a_later_partner(void) {
    SupplyEvidence here = {.pressed = true, .polling = true, .paired = true, .may_finish = true};
    SupplyDecision first = supply_decide(here);
    assert(first.stage == SUPPLY_PRESSED && !first.grant);
    here.previous = first.stage;
    here.peer = SUPPLY_PRESSED;
    SupplyDecision offered = supply_decide(here);
    assert(offered.stage == SUPPLY_OFFERED && !offered.grant);
    here.previous = offered.stage;
    here.peer = SUPPLY_OFFERED;
    assert(!supply_decide(here).grant);
    here.offered_before = true;
    assert(supply_decide(here).grant);
    here.polling = false;
    assert(!supply_decide(here).grant);
}

static void test_movie_handoff_needs_the_original_local_offer(void) {
    SupplyEvidence here = {.previous = SUPPLY_PRESSED,
                           .peer = SUPPLY_CONSUMED,
                           .pressed = true,
                           .polling = true,
                           .paired = false,
                           .may_finish = true};
    assert(!supply_decide(here).grant);
    here.offered_before = true;
    SupplyDecision finish = supply_decide(here);
    assert(finish.finishing && finish.grant);
    here.pressed = false;
    assert(!supply_decide(here).grant);
    here.pressed = true;
    here.may_finish = false;
    assert(!supply_decide(here).grant);
}

int main(void) {
    test_each_station_has_its_own_receipt();
    test_one_press_can_wait_for_a_later_partner();
    test_movie_handoff_needs_the_original_local_offer();
    puts("Resupply offers are local, station-specific and cannot authorize their own grant.");
    return 0;
}
