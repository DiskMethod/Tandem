#include "tests/world/fixture.h"

#include "tests/world/snapshots.inc"
#include "tests/world/transitions.inc"
#include "tests/world/damage_credit.inc"
#include "tests/world/equipment.inc"
#include "tests/world/actor_lifetime.inc"
#include "tests/world/boss_phases.inc"
#include "tests/world/duels.inc"
#include "tests/world/targeting.inc"
#include "tests/world/outcomes.inc"
#include "tests/world/phase_pair.inc"
#include "tests/world/arrival.inc"
#include "tests/world/registrations.inc"
#include "tests/world/tuning.inc"
#include "tests/world/focus.inc"
#include "tests/world/depletion.inc"
#include "tests/world/glide.inc"
#include "tests/world/tempo.inc"
#include "tests/world/viewer.inc"
#include "tests/world/steering.inc"
#include "tests/world/placement.inc"

int main(void) {
    CHECK(w_build_index());
    CHECK(w_install(IMAGE, &mock, get) && hook_count == 6);
    w_ready = true;
    registration_test();
    capture();
    WPacket motion = emitted[0];
    size_t motion_size = length[0];
    test_guest_applies_motion_damage_and_defeat_once();
    test_guest_rejects_invalid_world_packets();
    test_activation_needs_two_observations();
    test_gauge_requires_the_active_pilot();
    test_duplicate_damage_credit();
    equipment();
    test_removal_is_not_proof_of_death();
    articulated();
    phases();
    challenge();
    rivalry();
    redeploy();
    selected();
    overload_edges();
    test_npc_launch_belongs_to_one_lifetime();
    test_a_confirmed_projectile_can_finish_after_knockout();
    test_terminal_send_and_scripted_ap_floor();
    terminal_status();
    escort_outcome();
    recurring_stagger();
    phase_pair_test();
    depletion_edges();
    depletion_clock();
    f_suite();
    os_tests();
    receipt_collision();
    glide_test(motion, motion_size);
    tempo_test();
    viewer_test();
    steering_test(motion, motion_size);
    placement_test();
    world_stop();
    CHECK(!w_ready && !hook_count);
    puts("PASS: synthetic AC6 world authority; no game process, renderer or networking.");
    return 0;
}
