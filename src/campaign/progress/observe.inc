/* Reduce local observations to the state reported to the partner. */
static void observe_story(const Campaign *campaign) {
    StoryFrame *local = &story.me;
    const TandemState *state = campaign->state;
    enum StoryActivity activity = story_activity(campaign->mission);
    uint16_t id = activity ? (uint16_t)campaign->mission : 0;
    if (local->live != id || local->epoch != campaign->epoch) {
        hangar_clear();
        story.garage_diag = 0;
        story.garage_report = 0;
        story.split_since = story.split_stamp = 0;
        story.split_held = false;
        story.interrupted_retry = 0;
        story.book_at = 0; /* never admit a fresh load on the previous world's sample */
        cinema_clear();
        story.previous_marks = 0;
        story.cp_baseline = false;
        local->cp_history = story.seen_marks = 0;
        local->knockout = local->witness = story.ko_serial = 0;
        story.held_life = story.last_ap.at = 0;
        story.loss_at = story.loss_sent = story.loss_pair = 0;
        story.settlement = 0;
        local->route_veto = 0;
        local->marker = local->cp = local->cp_cell = 0;
        story.cp_reason = 0;
        if (local->live != id && id && local->consent != id) {
            back_disarm();
            story.back_order = 0;
            if (story.post)
                order_cancel();
            local->consent = 0;
            local->launch = 0;
            story.post = 0;
            local->order = (OrderWire){0};
        }
        if (id && story.await_credit && id != story.await_credit)
            story.await_credit = 0;
        reset_inputs();
        release_controls();
        story.pause_token = story.clip_token = 0;
        local->pause = local->opened = local->clip = local->scene = local->skip = 0;
        local->revision = 0;
        local->retry = local->defeat = 0;
        local->mode = 0;
        story.down_at = story.retry_at = 0;
        trace(campaign, "story.world", local->live, id, state ? state->replay : UNKNOWN);
        story.urgent = true;
    }
    local->epoch = campaign->epoch;
    local->saw_epoch = campaign->peer_epoch;
    local->pending = state && contract(state->selection) ? (uint16_t)state->selection : 0;
    local->live = id;
    bool was_down = local->down;
    if (local->down != (id && campaign->down))
        story.urgent = true;
    local->down = (uint8_t)(id && campaign->down);
    if (!local->down)
        local->defeat = 0;
    local->focus = (uint8_t)(id && campaign->world);
    if (id && state && state->mission == id && (state->replay == 0 || state->replay == 1))
        local->mode = (uint8_t)(state->replay + 1);
    if (!id)
        local->mode = 0;
    if (id && local->consent == id && local->mode && story.consent_mode != local->mode
        && !story.post) {
        local->consent = 0;
        local->launch = 0;
    }
    if (id && (story.urgent || !recent(campaign->now, story.observed_at, 100))) {
        story.observed_at = campaign->now;
        CheckpointInfo cp = observe_checkpoint(campaign, local->marker, local->cp_cell);
        bool film = movie_active(campaign);
        if (film != local->film)
            story.urgent = true;
        local->film = (uint8_t)film;
        if (local->cp != cp.state || local->marker != cp.marker || local->cp_cell != cp.cell
            || story.cp_reason != cp.reason) {
            local->cp = cp.state;
            local->marker = cp.marker;
            local->cp_cell = cp.cell;
            story.cp_reason = cp.reason;
            trace(campaign, "story.checkpoint", id, local->marker, local->cp);
            trace(campaign, "story.cp-state", cp.reason, cp.cell, campaign->scene);
            story.urgent = true;
        }
    } else if (!id) {
        local->cp = local->marker = local->cp_cell = 0;
        bool film = (campaign->mission == AC6_GARAGE_MISSION || story.post || story.result.source)
                    && movie_active(campaign);
        if (local->film != film) {
            story.urgent = true;
            trace(campaign, "cine.lobby", campaign->mission, film, local->hall.source);
        }
        local->film = (uint8_t)film;
    }
    if (id) {
        bool paired = same_attempt(campaign);
        uint64_t bit = checkpoint_bit(id, local->marker);
        story.seen_marks |= (uint8_t)bit;
        if (local->down && !local->knockout) {
            if (!++story.ko_serial)
                ++story.ko_serial;
            local->knockout = story.ko_serial;
            story.held_life = campaign->engine ? campaign->held_life : 0;
        } else if (!local->down) {
            local->knockout = 0;
            story.held_life = 0;
        }
        if (!local->down || !was_down || (paired && story.peer.down)) {
            story.previous_marks |= bit;
            if (paired)
                story.previous_marks |= checkpoint_bit(id, story.peer.marker);
            if (paired && local->cp && story.peer.cp)
                story.cp_baseline = true;
        }
        /* Freeze once per observed KO. Losing the single "alive" frame
           between a rescue and another hit must not carry the previous
           witness forward. Keep the full local history while frozen. */
        uint16_t witness = local->down ? 0 : paired ? story.peer.knockout : local->witness;
        if (local->witness != witness || (!witness && local->cp_history != story.seen_marks)) {
            local->witness = witness;
            local->cp_history = story.seen_marks;
            story.urgent = true;
        }
    }
    journal_tick(campaign);
    /* Keep observing while a briefing is outstanding. A real Back can
       go straight to the parent without ever revisiting the list. The
       pending-order veto remains in story_read_point, not the sensor. */
    if (campaign->mission == AC6_GARAGE_MISSION && !local->live && !local->film && !local->launch
        && campaign->linked) {
        atomic_store(&control.hangar.lease, callback_now() + 480);
        unsigned evidence = atomic_load(&control.hangar.source) | ((unsigned)story_lobby() << 8)
                            | ((unsigned)local->menu_mode << 12);
        if (evidence != story.garage_report || !recent(campaign->now, story.garage_diag, 12000)) {
            trace(campaign, "recovery.hangar", evidence, story.writer, local->book);
            story.garage_report = evidence;
            story.garage_diag = campaign->now;
        }
    } else if (atomic_load(&control.hangar.lease))
        hangar_clear();
}
