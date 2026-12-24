#ifndef TANDEM_STORY_LAST_PILOT_H
#define TANDEM_STORY_LAST_PILOT_H

/* The last pilot can reach zero AP between damage samples. Treat this as
   a team defeat only with three independent observations: the zero AP
   transition, a matching mission failure and the retained local knockout.
   Otherwise hold the split state; not every mission failure is a wipe.
   The time bound limits correlation, never triggers a vote or restart. */
enum { LAST_AP_WINDOW = 24000 };

static bool loss_admission(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const DuoArrival *arrival = &story.departure.anchor;
    return campaign->world && !campaign->duel && campaign->room && !story.interrupted_retry
           && !local->pending && !peer->pending && !local->menu_mode && !peer->menu_mode
           && !local->film && !peer->film && !local->handoff && !peer->handoff && !local->retry
           && !peer->retry && !local->plan.kind && !peer->plan.kind && !local->pause && !peer->pause
           && !hall_retiring(&local->hall) && !hall_retiring(&peer->hall)
           && !campaign_turn_back(campaign->action) && campaign->action != CAMPAIGN_LEAVE
           && campaign->action != CAMPAIGN_RETRY && campaign->action != CAMPAIGN_RESTART
           && local->saw_epoch == campaign->peer_epoch && story_approved(campaign)
           && recent(campaign->now, story.rx, 600) && live_receipt()
           && same_outcome(&local->outcome, &peer->outcome) && !(finish_signals() & RESOLUTION_WIN)
           && arrival->ticket && arrival->ticket == local->duo.ticket
           && arrival->host == (campaign->host ? campaign->epoch : campaign->peer_epoch)
           && arrival->wing == (campaign->host ? campaign->peer_epoch : campaign->epoch)
           && outcome_stamp(campaign->room, arrival) == local->outcome.stamp;
}

static void last_pilot_tick(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!story.last_ap.at && (!campaign->engine || campaign->owner_ap != PILOT_ZERO_EDGE))
        return;
    if (campaign->down || local->down || !peer->down || !local->witness
        || local->witness != peer->knockout || local->knockout || peer->defeat
        || failure_edges(peer->outcome.edges)
        || (campaign->engine && campaign->owner_ap == PILOT_POSITIVE)
        || !loss_admission(campaign)) {
        story.last_ap.at = 0;
        return;
    }
    if (story.last_ap.at
        && (story.last_ap.ko != local->witness || story.last_ap.token != story.outcome.token
            || story.last_ap.peer != peer->epoch
            || !recent(campaign->now, story.last_ap.at, LAST_AP_WINDOW)))
        story.last_ap.at = 0;
    if (!story.last_ap.at && campaign->engine && campaign->owner_ap == PILOT_ZERO_EDGE) {
        story.last_ap.at = campaign->now;
        story.last_ap.token = story.outcome.token;
        story.last_ap.peer = peer->epoch;
        story.last_ap.ko = local->witness;
        trace(campaign, "story.last-ap", local->live, local->witness, 1);
    }
}

static bool last_pilot_echo(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return story.last_ap.at && recent(campaign->now, story.last_ap.at, LAST_AP_WINDOW)
           && !local->down && !local->knockout && !local->defeat && peer->down
           && local->witness == story.last_ap.ko && peer->knockout == local->witness
           && peer->epoch == story.last_ap.peer && story.outcome.token == story.last_ap.token
           && (story.outcome.path & PATH_AP) && failure_edges(local->outcome.edges)
           && !failure_edges(peer->outcome.edges) && loss_admission(campaign);
}

static bool loss_presenting(const Campaign *campaign) {
    /* The normal result window must never cover a later retry that
       actually went out but could not load. Only wait longer while an
       admitted copy is already at zero and AC6 is handling the loss. */
    bool native = story.me.duo.state == DUO_FLYING && !story.departure.pending && !story.exit.active
                  && !story.me.retry && !field_action(story.me.plan.kind)
                  && ((story.loss_pair && !(story.loss_pair & 0xffff))
                      || (live_receipt() && (story.outcome.path & PATH_AP)));
    return story.settlement == 1 && story.me.down
           && recent(campaign->now, story.loss_at, native ? LAST_AP_WINDOW : 6000);
}

static bool spectator_defeat(const Campaign *campaign) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    if (!local->down || !campaign->down || !local->knockout || peer->down
        || result_preempts_retry(false))
        return false;
    if (story.settlement && story.loss_pair == ((uint32_t)local->knockout << 16))
        return true;
    if (story.settlement || !terminal_echo(peer) || peer->defeat != local->knockout || !local->focus
        || local->defeat || story.split_held || !campaign->engine || !campaign->finish_down
        || !story.held_life || story.held_life != campaign->held_life || !campaign->state
        || campaign->state->gate != GATE_INACTIVE || !loss_admission(campaign)
        || (own_edges() & RESOLUTION_END))
        return false;
    int result = campaign->finish_down(campaign, story.held_life);
    if (!result)
        return false;
    story.settlement = result;
    story.loss_pair = (uint32_t)local->knockout << 16;
    story.loss_at = campaign->now;
    story.urgent = true;
    trace(campaign, "story.last-watch", local->live, local->knockout, result);
    return true;
}
#endif
