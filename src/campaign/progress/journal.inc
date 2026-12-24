/* Sample the local journal and select same-attempt checkpoint evidence. */
static void journal_tick(const Campaign *campaign) {
    if (recent(campaign->now, story.book_at, 330))
        return;
    story.book_at = campaign->now;
    StoryFrame *local = &story.me;
    Journal j = {0};
    unsigned guard = !local->live ? writer_state(campaign) : WRITER_UNKNOWN;
    bool ok = read_journal(campaign, &j);
    if (guard == WRITER_IDLE)
        guard = writer_state(campaign);
    if (guard != story.writer) {
        story.writer = guard;
        trace(campaign, "recovery.writer", guard, ok, local->live);
    }
    /* A local profile/cycle reset deauthorizes the old receipt. Never
       restore it from a peer or demand that a new campaign copy it. */
    if (ok && j.cycle && story.credit_cycle && j.cycle != story.credit_cycle) {
        local->credit = story.await_credit = 0;
        story.credit_cycle = 0;
        story.urgent = true;
    }
    if (ok && local->credit && !(j.cleared & bit_for(local->credit)))
        local->credit = 0;
    if (ok && j.cycle && story.await_credit && (j.cleared & bit_for(story.await_credit))) {
        local->credit = story.await_credit;
        trace(campaign, "story.clear", local->credit, j.chapter, local->mode);
        story.await_credit = 0;
        story.urgent = true;
    }
    if (ok && j.cycle && contract(local->live) && local->mode == MODE_STORY
        && (!story.outcome.token || !story.outcome.origin || story.outcome.origin == j.cycle)
        && local->focus && !local->menu_mode && !(j.cleared & bit_for(local->live))
        && !story.await_credit) {
        story.await_credit = local->live;
        story.credit_cycle = j.cycle;
        local->credit = 0;
    }
    if (local->cycle != j.cycle || local->book != ok) {
        trace(campaign, "story.cycle", local->live, j.cycle, ok);
        story.urgent = true;
    }
    local->book = (uint8_t)ok;
    local->chapter = j.chapter;
    local->cycle = j.cycle;
    local->available = j.available;
    local->cleared = j.cleared;
    local->locked = j.locked;
}

/* The mask is local, attempt-scoped and monotonic. A prior checkpoint
   seen on either side must not become "new" when the other report finally
   arrives, or after a brief loss, a rebase, or a second knockout. */
static uint64_t checkpoint_bit(uint16_t mission, uint16_t marker) {
    const Area *area = story_map(mission);
    if (area && marker)
        for (unsigned j = 0; j < area->n_marker && j < 64; j++)
            if (markers[area->marker + j].id == marker)
                return UINT64_C(1) << j;
    return 0;
}

/* recovery_tick runs before outcome_tick. A local command may therefore
   be one tick newer than the serialized outcome. No checkpoint, shared
   or otherwise, authorizes a landing after either pilot's result. An
   earlier contract awaiting a credit readback isn't this sortie's end. */
static bool recovery_window(void) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const OutcomeWire *a = &local->outcome, *b = &peer->outcome;
    uint64_t pending = atomic_load(&bridge.outcome);
    return story.outcome.token && (pending >> 8) == story.outcome.token
           && story.outcome.epoch == local->epoch && a->stamp && a->stamp == b->stamp
           && a->id == local->live && b->id == a->id && a->mode == local->mode && b->mode == a->mode
           && !(finish_signals() & RESOLUTION_END) && !local->handoff && !peer->handoff
           && !story.split_stamp && !story.split_held;
}

bool story_watch_live(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const DuoArrival *pair = &story.departure.anchor;
    return campaign && campaign->down && !campaign->peer_down && campaign->world && campaign->state
           && campaign->state->gate == GATE_INACTIVE && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->scene == campaign->peer_scene
           && local->focus && peer->focus && !local->film && !peer->film && local->down
           && local->knockout && !peer->down && peer->witness == local->knockout && !story_paused()
           && !peer->pause && !story.quiet && !local->pending && !peer->pending
           && !field_action(local->plan.kind) && !field_action(peer->plan.kind)
           && recent(campaign->now, story.rx, 450) && story_simulation(campaign)
           && recovery_window() && pair->ticket == local->duo.ticket
           && pair->host == (campaign->host ? campaign->epoch : campaign->peer_epoch)
           && pair->wing == (campaign->host ? campaign->peer_epoch : campaign->epoch);
}

bool story_spectator_witness(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const DuoArrival *pair = &story.departure.anchor;
    /* A new load, clipped link or matched map alone isn't proof. The
       remote KO must belong to the previously admitted two generations.
       No remote position is needed while the survivor takes a transfer. */
    return campaign && campaign->engine && campaign->world && campaign->state
           && campaign->state->gate == GATE_INACTIVE && !campaign->down && !local->down
           && peer->down && local->focus && !local->film && !story_paused() && !local->pending
           && !peer->pending && !field_action(local->plan.kind) && !field_action(peer->plan.kind)
           && recent(campaign->now, story.rx, 450) && story_simulation(campaign)
           && recovery_window() && pair->ticket == local->duo.ticket
           && pair->host == (campaign->host ? campaign->epoch : campaign->peer_epoch)
           && pair->wing == (campaign->host ? campaign->peer_epoch : campaign->epoch)
           && !movie_active(campaign);
}
