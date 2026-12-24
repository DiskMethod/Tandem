/* Adjudicate a full wipe separately from a surviving pilot and their spectator. */
static bool common_checkpoint(void) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return local->cp && peer->cp == local->cp && peer->marker == local->marker
           && peer->cp_cell == local->cp_cell;
}

StoryDecision story_retry_request(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    /* CP_EMPTY on both screens is a coherent starting position, but
       not a checkpoint to which the pilot can request a return. */
    if (!campaign || !campaign->world || !same_attempt(campaign) || !local->focus || !peer->focus
        || local->film || peer->film || local->pending || peer->pending || story.exit.active
        || local->cp != CP_SAVED || !local->marker || !local->cp_cell || !common_checkpoint()
        || story_checkpoint_split(campaign) || result_preempts_retry(false))
        return (StoryDecision){0};
    return (StoryDecision){.room = campaign->room,
                           .local = campaign->epoch,
                           .peer = campaign->peer_epoch,
                           .mission = local->live,
                           .mode = local->mode,
                           .ticket = ((uint64_t)local->duo.ticket << 32) | peer->duo.ticket,
                           .marker = local->marker,
                           .cell = local->cp_cell,
                           .kind = ASK_RETRY};
}

/* Both owners independently prove a lethal KO. A local press is NOT
   required to see defeat, but is required to select a restart. A receipt
   binds the other KO to this live pilot, attempt and departure ticket.
   Never turn elapsed time, a matching CP, a low AP bar or a stale pose
   into a retry or permission to touch an actor. */
static void clear_team_loss(void) {
    if (story.me.defeat)
        story.urgent = true;
    story.me.defeat = 0;
    story.loss_sent = story.loss_pair = 0;
    story.down_at = story.loss_at = 0;
    story.settlement = 0;
}

static void both_down(const Campaign *campaign) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    if (spectator_defeat(campaign))
        return;
    uint32_t pair = ((uint32_t)local->knockout << 16) | peer->knockout;
    if (!local->down || !peer->down || !campaign->down || !local->knockout || !peer->knockout
        || !contract(local->live) || result_preempts_retry(false)) {
        if (story.down_at && result_preempts_retry(false))
            trace(campaign, "duo.wipe-stop", local->live, finish_signals(), local->marker);
        clear_team_loss();
        return;
    }
    if (story.loss_pair && story.loss_pair != pair)
        clear_team_loss();
    /* A partner can start their real death animation one frame first.
       Keep echoing a committed receipt; never debit the last AP twice. */
    if (story.settlement)
        return;
    if (!story_approved(campaign) || !local->focus || !peer->focus || local->film || peer->film
        || local->pause || peer->pause || local->retry || peer->retry || story.exit.active
        || field_action(local->plan.kind) || field_action(peer->plan.kind)
        || campaign->action == CAMPAIGN_RETRY || campaign->action == CAMPAIGN_RESTART
        || !recent(campaign->now, story.rx, 600) || !live_receipt()
        || !same_outcome(&local->outcome, &peer->outcome) || failure_edges(own_edges())
        || (result_preempts_retry(true) && !local->defeat)) {
        clear_team_loss();
        return;
    }
    if (!story.down_at) {
        story.down_at = campaign->now;
        story.loss_pair = pair;
        trace(campaign, "pilot.wipe", local->marker, peer->marker, local->cp * 10 + peer->cp);
    }
    /* Give a simultaneous native result priority. Only a fresh engine
       step can validate or settle this life, never the menu worker. */
    if (!campaign->engine || recent(campaign->now, story.down_at, 500))
        return;
    if (!campaign->settle || campaign->settle(campaign, false) != 1) {
        if (local->defeat) {
            local->defeat = 0;
            story.loss_sent = 0;
            story.urgent = true;
        }
        return;
    }
    if (!local->defeat) {
        local->defeat = peer->knockout;
        story.urgent = true;
        trace(campaign, "story.team-loss", local->live, pair, 1);
        return;
    }
    if (peer->defeat != local->knockout || local->defeat != peer->knockout || !story.loss_sent
        || !story.departure.echoed || (int32_t)(story.departure.echoed - story.loss_sent) < 0
        || result_preempts_retry(false))
        return;
    int result = campaign->settle(campaign, true);
    if (!result)
        return;
    story.settlement = result;
    story.loss_at = campaign->now;
    story.urgent = true;
    trace(campaign, "story.team-loss", local->live, pair, result == 1 ? 2 : -1);
}
