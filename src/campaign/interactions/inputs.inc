/* Consume a bounded set of observations once per simulation tick. */
static void input_tick(const Campaign *campaign, const Area *area) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t now = campaign->now, t = inputs->token;
    trip_tick(campaign, area);
    reading_tick(campaign, area);
    sample_flags(campaign, area);
    moment_tick(campaign, area);
    milestone_tick(campaign, area);
    speech_tick(campaign, area);
    wave_tick(campaign, area);
    encounter_tick(campaign, area);
    sc_publish(campaign);
    sc_report(campaign);
    supply_tick(campaign, area);
    if (!local->film && campaign->engine)
        gauge_tick(campaign, area, t, &inputs->gauge, &local->gauge, &peer->gauge);
    uint16_t common = (local->cp == CP_SAVED && peer->cp == CP_SAVED
                       && local->marker == peer->marker && local->cp_cell == peer->cp_cell)
                          ? local->marker
                          : 0;
    if (common != inputs->agreed_cp) {
        inputs->agreed_cp = common;
        trace(campaign, "story.teamcp", local->live, common, peer->marker);
    }
    checkpoint_watch(campaign);
    visit_tick(campaign, area);
    inputs->waiting_film = false;
    inputs->sent_film = false;
    inputs->waiting_gate = false;
    const SequenceArea *seq = sequence_area(area);
    unsigned count = area->n_input + (seq ? seq->count : 0);
    for (unsigned i = 0; i < count; i++) {
        const InputRule *rule = story_rule(area, i);
        if (rule->kind == FILM_END) {
            film_tick(campaign, rule, i);
            continue;
        }
        if (story_phrase(rule)) {
            phrase_tick(campaign, area, rule, i);
            continue;
        }
        if (story_encounter(rule->kind))
            continue;
        if (story_boundary(rule)) {
            if (boundary_key(area, i) == i)
                boundary_tick(campaign, area, i);
            continue;
        }
        if (story_unlock(rule)) {
            opening_tick(campaign, area, i);
            continue;
        }
        bool raised = atomic_exchange(&bridge.raised[i], 0) == t;
        if (personal_exposure(area, i)) {
            /* Only local telemetry. No shared hit, live level, retry,
               late delivery, condition lease or general region mirror. */
            if (raised) {
                if (!recent(now, inputs->last[i], 500))
                    trace(campaign, "story.exposure", local->live, rule->event, i);
                inputs->last[i] = now;
            }
            continue;
        }
        bool used = (story_travel(rule) ? atomic_load(&bridge.used[i])
                                        : atomic_exchange(&bridge.used[i], 0))
                    == t;
        bool new_peer = peer->hit[i] && peer->hit[i] != inputs->received[i];
        bool local_edge = raised && !recent(now, inputs->last[i], 500)
                          && (!story_travel(rule) || (!inputs->released[i] && !local->hit[i]));
        if (story_level(rule->kind)) {
            /* A single button edge isn't enough for an AND-group such
               as 2252. Keep the level only while AC6 repeatedly reports
               the pilot in the area / on that target. */
            uint64_t bit = UINT64_C(1) << (i % 64);
            if (!recent(now, inputs->last[i], 155))
                local->level[i / 64] &= ~bit;
            else if (raised)
                local->level[i / 64] |= bit;
            bool live = (peer->level[i / 64] & bit) && peer->focus && local->focus && !local->film
                        && !peer->film && recent(now, story.rx, 260);
            if (live || atomic_load(&bridge.level[i]) == t)
                atomic_store(&bridge.level[i], live ? t : 0);
        }
        if (raised) {
            if (local_edge) {
                if (++inputs->out_seq[i] == 0)
                    ++inputs->out_seq[i];
                local->hit[i] = inputs->out_seq[i];
                inputs->since[i] = now;
                trace(campaign, "story.input", local->live, rule->event, i);
                story.urgent = true;
            }
            inputs->last[i] = now;
        }
        if (story_travel(rule)) {
            boarding_tick(campaign, area, rule, i, used);
            continue;
        }
        if (new_peer) {
            inputs->received[i] = peer->hit[i];
            inputs->lease[i] = now;
            if (!recent(now, inputs->last[i], 500)) {
                if (scan_in_progress(area, rule, &inputs->gauge, t))
                    inputs->wait_scan[i] = now;
                else
                    atomic_store(&bridge.permit[i], t);
            }
        }
        /* Let the admitted local gauge finish before the companion
           marker script can retire its controller. Never delay the
           original operator, a door, a ride, or a missing scan. */
        if (inputs->wait_scan[i]) {
            if (raised || used || recent(now, inputs->last[i], 500))
                inputs->wait_scan[i] = 0;
            else if (!recent(now, inputs->wait_scan[i], 450)
                     || !scan_in_progress(area, rule, &inputs->gauge, t)) {
                if (recent(now, inputs->lease[i], 1500) && peer->hit[i] == inputs->received[i])
                    atomic_store(&bridge.permit[i], t);
                inputs->wait_scan[i] = 0;
            }
        }
        {
            /* Keep short-lived area edges and longer Access receipts
               distinct. No synthetic exits. A consumed pulse cannot run
               a later copy of the same event on a duplicated packet. */
            bool scan = story_access(rule->kind);
            bool button = rule->kind == ASSET_BUTTON;
            uint64_t ttl = (scan || button) ? 30000 : 5000;
            if (local->hit[i] && !recent(now, inputs->last[i], ttl)) {
                bool catch_up = event_done(local, area, rule->event)
                                && !event_done(peer, area, rule->event)
                                && recent(now, inputs->last[i], 30000);
                if (!catch_up)
                    local->hit[i] = 0;
            }
            recover_entrance(campaign, rule, i);
            if (!recent(now, inputs->lease[i], ttl))
                atomic_store(&bridge.permit[i], 0);
            if (used) {
                if (button)
                    inputs->recovered[i] = true;
                if (scan)
                    door_consumed(area, rule, now);
                trace(campaign, "story.mirror", local->live, rule->event, i);
            }
            if (rule->kind == ACCESS_DONE)
                circuit_tick(campaign, area, i, raised || used);
        }
    }
    door_tick(campaign, area);
    if (!recent(now, inputs->diag, 5000)) {
        uint64_t diff[FLAG_WORDS];
        for (unsigned i = 0; i < FLAG_WORDS; i++)
            diff[i] = (local->on[i] ^ peer->on[i]) & local->known[i] & peer->known[i];
        trace(campaign, "story.flags", local->live, (int64_t)diff[0], (int64_t)diff[1]);
        trace(campaign, "story.sensors", local->live, atomic_exchange(&bridge.samples, 0),
              atomic_exchange(&bridge.outside, 0));
        if (inputs->moments.crowded) {
            trace(campaign, "story.proof-pressure", local->live, inputs->moments.crowded,
                  inputs->moments.deferred);
            inputs->moments.crowded = inputs->moments.deferred = 0;
        }
        inputs->diag = now;
    }
    if (inputs->waiting_film)
        say("Waiting for your wingmate's cutscene.");
    else if (inputs->waiting_gate)
        say("Approach the launch pad to join your wingmate.");
    else if (inputs->sent_film && local->film)
        say("Your wingmate is waiting at the end of this cutscene.");
}
