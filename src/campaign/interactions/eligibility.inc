/* Disarm pending interactions on pause, transition or loss of a live partner. */
/* Never key the attempt only on a placed partner. Both scripts can reach
   cinematics before a guest actor exists, or run with no visible actor. */
static bool world_inputs(const Campaign *campaign, const Campaign *answers,
                         const StoryDecision *pressed) {
    if (!story_simulation(campaign)) {
        atomic_store(&bridge.active, 0);
        if (story.input.scan_break.grant || atomic_load(&scan.active))
            discard_scan(campaign);
        speech_interrupt(campaign);
        moment_disarm();
        if (story.input.token
            && (story.input.local != campaign->epoch
                || (campaign->peer_epoch && story.input.peer != campaign->peer_epoch)))
            reset_inputs();
        return false;
    }
    const Area *area = story_map(story.me.live);
    Inputs *inputs = &story.input;
    if (!area)
        return false;
    if (!inputs->token || inputs->local != campaign->epoch || inputs->peer != campaign->peer_epoch
        || inputs->mission != story.me.live) {
        reset_inputs();
        inputs->local = campaign->epoch;
        inputs->peer = campaign->peer_epoch;
        inputs->mission = story.me.live;
        inputs->token = ((uint64_t)serial() << 8) | (unsigned)(area - areas + 1);
        trace(campaign, "story.bind", inputs->mission, area->mst, area->n_input);
    }
    atomic_store(&bridge.expires, callback_now() + FRESH);
    atomic_store(&bridge.mechanic, (inputs->token << 16) | inputs->mission);
    atomic_store(&bridge.active, inputs->token);
    atomic_store(&bridge.listening, 0);
    input_tick(campaign, area);
    return choice_tick(answers, area, pressed);
}

static void local_gates(const Campaign *campaign) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me;
    if (atomic_load(&bridge.active))
        return;
    inputs->passenger_since = 0;
    /* The first callback can put AC6 into its movie before the worker
       runs again. Publish the consumed ticket even while new grants are
       disabled, but never carry a receipt into a new attempt. */
    if (inputs->active_ride && inputs->token && inputs->local == campaign->epoch
        && inputs->peer == campaign->peer_epoch && inputs->mission == local->live
        && campaign->room == local->room) {
        unsigned i = inputs->active_ride - 1;
        const Area *area = story_map(inputs->mission);
        if (area && i < area->n_input && atomic_load(&bridge.used[i]) == inputs->token)
            boarding_receipt(campaign, story_rule(area, i), i);
        atomic_store(&bridge.cross_before[i], 0);
        atomic_store(&bridge.permit[i], 0);
    }
    memset(inputs->passage, 0, sizeof inputs->passage);
    reading_reset();
    bool here = inputs->token && inputs->local == campaign->epoch && inputs->mission == local->live
                && local->focus && campaign->world && campaign->state
                && campaign->state->gate == GATE_INACTIVE && !local->film
                && campaign->room == local->room && campaign->room && campaign->host == local->host
                && (!campaign->peer_epoch || inputs->peer == campaign->peer_epoch);
    if (!here) {
        atomic_store(&bridge.listening, 0);
        return;
    }
    const Area *area = story_map(local->live);
    if (area)
        for (unsigned i = 0; i < area->n_input; i++) {
            const InputRule *rule = &sensors[area->input + i];
            if (story_unlock(rule)) {
                atomic_store(&bridge.permit[i], 0);
                atomic_store(&bridge.cross_before[i], 0);
                atomic_store(&bridge.inside_at[i], 0);
                if (local->hit[i] && !(local->hit[i] & SG_DONE)) {
                    local->hit[i] = 0;
                    story.urgent = true;
                }
                continue;
            }
            if (!story_boundary(rule))
                continue;
            atomic_store(&bridge.permit[i], 0);
            atomic_store(&bridge.traversed[i], 0);
            atomic_store(&bridge.watching[i], 0);
            if (local->hit[i] && local->hit[i] < CROSSING_RELEASED) {
                local->hit[i] = CROSSING_ABSENT;
                story.urgent = true;
            }
        }
    inputs->aboard = 0;
    if (local->boarding_site && local->boarding_stage < BOARDING_DEPARTED) {
        atomic_store(&bridge.cross_before[local->boarding_site - 1], 0);
        atomic_store(&bridge.permit[local->boarding_site - 1], 0);
        local->boarding_site = local->boarding_stage = BOARDING_ABSENT;
        inputs->board_ack = inputs->board_grant = 0;
        story.urgent = true;
    }
    atomic_store(&bridge.expires, callback_now() + 1050);
    atomic_store(&bridge.listening, inputs->token);
}
