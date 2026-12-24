#include "tests/campaign/fixture.h"

#include "tests/campaign/events/catalog.inc"
#include "tests/campaign/selection/plans.inc"
#include "tests/campaign/interactions/regions.inc"
#include "tests/campaign/interactions/strips.inc"
#include "tests/campaign/interactions/open_field.inc"
#include "tests/campaign/interactions/lookout.inc"
#include "tests/campaign/interactions/boundaries.inc"
#include "tests/campaign/interactions/door_events.inc"
#include "tests/campaign/presentation/phrases.inc"
#include "tests/campaign/interactions/launch_pad.inc"
#include "tests/campaign/interactions/lift_interlock.inc"
#include "tests/campaign/interactions/elevators.inc"
#include "tests/campaign/events/encounter_entry.inc"
#include "tests/campaign/interactions/travel.inc"
#include "tests/campaign/interactions/gauges.inc"
#include "tests/campaign/progress/checkpoint.inc"
#include "tests/campaign/presentation/answers.inc"
#include "tests/campaign/selection/garage.inc"
#include "tests/campaign/presentation/start_button.inc"
#include "tests/campaign/interactions/reading.inc"
#include "tests/campaign/presentation/overlap.inc"
#include "tests/campaign/presentation/pause.inc"
#include "tests/campaign/presentation/films.inc"
#include "tests/campaign/progress/returns.inc"
#include "tests/campaign/events/encounter.inc"
#include "tests/campaign/selection/orders.inc"
#include "tests/campaign/selection/back.inc"
#include "tests/campaign/selection/briefing.inc"
#include "tests/campaign/progress/all_routes.inc"
#include "tests/campaign/presentation/radio.inc"
#include "tests/campaign/progress/team.inc"
#include "tests/campaign/progress/reentry.inc"
#include "tests/campaign/pair_run.inc"
#include "tests/campaign/progress/team_retry.inc"
#include "tests/campaign/transitions.inc"
#include "tests/campaign/events/moments.inc"
#include "tests/campaign/presentation/codas.inc"
#include "tests/campaign/interactions/transit.inc"
#include "tests/campaign/fixture/packets.inc"
#include "tests/campaign/interactions/talk_fixture.inc"
#include "tests/campaign/interactions/resupply.inc"
#include "tests/campaign/interactions/station_handoff.inc"
#include "tests/campaign/interactions/talk.inc"
#include "tests/campaign/interactions/doors.inc"
#include "tests/campaign/progress/save_points.inc"
#include "tests/campaign/selection/hangar.inc"
#include "tests/campaign/events/sequence.inc"
#include "tests/campaign/progress/outcome.inc"
#include "tests/campaign/selection/mission_selection.inc"
#include "tests/campaign/progress/return_capture.inc"
#include "tests/campaign/progress/split.inc"
#include "tests/campaign/events/milestones.inc"
#include "tests/campaign/presentation/speech.inc"
#include "tests/campaign/events/waves.inc"
#include "tests/campaign/events/pipeline.inc"
#include "tests/campaign/presentation/reels.inc"
#include "tests/campaign/presentation/scenes.inc"
#include "tests/campaign/presentation/decisions.inc"
#include "tests/campaign/selection/personal.inc"
#include "tests/campaign/incident.inc"
#include "tests/campaign/presentation/overlapping.inc"
#include "tests/campaign/progress/resolution.inc"
#include "tests/campaign/progress/mission_failure.inc"
#include "tests/campaign/progress/contact.inc"
#include "tests/campaign/interactions/scan_clock.inc"
#include "tests/campaign/selection/sortie_backup.inc"
#include "tests/campaign/selection/unlisted.inc"
#include "tests/campaign/interactions/powered.inc"

/* Focused cases use the same rig and assertions as the full run. Each
   invocation starts a fresh pair, never reusing another test's room. */
static int run_focus(const char *name) {
    if (!strcmp(name, "selection")) {
        test_one_selection_per_pilot();
        test_choice_lifetime();
    } else if (!strcmp(name, "selection_backup")) {
        test_holding_a_choice_during_backup();
    } else if (!strcmp(name, "briefing")) {
        preparation_test();
        order_test();
        hall_test();
    } else if (!strcmp(name, "elevators")) {
        test_spectator_does_not_need_to_board();
        test_lift_entrance_lock();
        test_elevators_require_both_living_pilots();
    } else if (!strcmp(name, "doors")) {
        test_one_pilot_can_open_a_shared_door();
        test_redundant_prompt_is_retired();
    } else if (!strcmp(name, "boundaries")) {
        boundary_test();
        strip_test();
        open_field_test();
    } else if (!strcmp(name, "resupply")) {
        test_resupply_needs_one_use_per_living_pilot();
        supply_handoff_test();
    } else if (!strcmp(name, "checkpoints")) {
        retry_overlap_test();
        retry_test();
        test_checkpoint_verification();
        test_team_wipe_reaches_native_defeat();
    } else if (!strcmp(name, "reading")) {
        pause_test();
        native_pause_test();
        test_reading_and_overlapping_pause();
    } else {
        fprintf(stderr, "Unknown campaign case: %s\n", name);
        return 2;
    }
    puts(name);
    return 0;
}

int main(int argc, char **argv) {
    install_test();
    if (argc == 2)
        return run_focus(argv[1]);
    if (argc != 1)
        return 2;
    content_selection_test();
    powered_controls();
    return_capture();
#ifdef TANDEM_RETURN_HANDOVER
    return 0;
#endif
    test_holding_a_choice_during_backup();
    resolution_cases();
    test_team_wipe_reaches_native_defeat();
    contact_cases();
    catalog_test();
    titles_test();
    plans_test();
    garage_test();
    preparation_test();
    order_test();
    hall_test();
    world_test();
    boundary_test();
    strip_test();
    open_field_test();
    lookout_test();
    test_one_pilot_can_open_a_shared_door();
    catchup_test();
    combined_test();
    gauge_test();
    test_spectator_does_not_need_to_board();
    test_lift_entrance_lock();
    test_elevators_require_both_living_pilots();
    test_encounter_waits_for_shared_interaction();
    handoff_test();
    unlock_test();
    retry_test();
    dialog_test();
    wire_test();
    duo_test();
    reentry_test();
    retry_overlap_test();
    crossings_test();
    retry_movie_test();
    retry_flight_test();
    radio_test();
    paired_run_test();
    progress_test();
    journey_test(64);
    every_contract();
    encounter_test();
    points_story_test();
    hangar_test();
    sequence_test();
    result_test();
    test_garage_outcomes();
    split_test();
    milestone_test();
    speech_test();
    speech_network(32);
    moment_catalog_test();
    moment_failure_test();
    late_echo_test();
    moment_clock_test();
    moment_route_test();
    moment_alert_test();
    moment_group_test();
    moment_pulse_test();
    moment_count_test();
    moment_burst_test();
    coda_tests();
    passage_tests();
    coda_interval_tests();
    chord_pairs();
    phase_expiry();
    moment_radio_test(32);
    wave_catalog_test();
    nested_wave_test();
    wave_guard_test();
    wave_quiet_test();
    wave_radio_test(32);
    pipeline_test(48);
    pause_test();
    native_pause_test();
    test_reading_and_overlapping_pause();
    overlap_test();
    skip_test();
    cinema_test();
    reel_test();
    reel_radio_test(32);
    return_test();
    scene_guard_test();
    scene_radio_test(32);
    test_resupply_needs_one_use_per_living_pilot();
    supply_handoff_test();
    talk_test();
    wing_test();
    clock_scan_test();
    test_redundant_prompt_is_retired();
    test_checkpoint_verification();
    decision_tests();
    personal_test();
    incident_tests();
    puts("story: synthetic two-peer checks passed");
    return 0;
}
