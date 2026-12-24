#include "campaign/interactions/boarding_policy.h"

#include <assert.h>
#include <stdio.h>

static void test_lift_waits_for_two_observations(void) {
    unsigned first = boarding_observe(true, false);
    assert(first == BOARDING_PRESENT);
    assert(!boarding_can_depart(first, BOARDING_ABSENT, true, false));

    unsigned together = boarding_observe(true, true);
    assert(together == BOARDING_BOTH_PRESENT);
    assert(!boarding_can_depart(together, first, true, true));
    assert(!boarding_can_depart(together, together, true, false));
    assert(boarding_can_depart(together, together, true, true));
}

static void test_stepping_off_withdraws_readiness(void) {
    unsigned left = boarding_observe(false, true);
    assert(left == BOARDING_ABSENT);
    assert(!boarding_can_depart(left, BOARDING_BOTH_PRESENT, true, true));
    assert(!boarding_can_depart(left, BOARDING_DEPARTED, true, true));
}

static void test_a_launch_pad_can_finish_during_the_other_pilots_movie(void) {
    const unsigned ready = boarding_observe(true, true);
    assert(boarding_can_depart(ready, BOARDING_DEPARTED, false, false));
    assert(!boarding_can_depart(BOARDING_DEPARTED, ready, false, true));
}

int main(void) {
    assert(boarding_site_id(0) == 1);
    assert(boarding_site_id(1) != boarding_site_id(0));
    assert(!boarding_partner_ready(BOARDING_BOTH_PRESENT, true));
    assert(boarding_partner_ready(BOARDING_DEPARTED, true));
    assert(boarding_partner_ready(BOARDING_BOTH_PRESENT, false));
    assert(!boarding_partner_ready(BOARDING_PRESENT, false));
    test_lift_waits_for_two_observations();
    test_stepping_off_withdraws_readiness();
    test_a_launch_pad_can_finish_during_the_other_pilots_movie();
    puts("Boarding: departure, withdrawal, delayed partner, and one-shot consumption.");
    return 0;
}
