/* A native AC6 row activation and a request caught by our menu callback
   are different events. The former must never issue a second activation.
   This is a local observation, not another type of network ballot. */
typedef struct {
    uint16_t id;
    uint8_t mode;
    uint64_t ticket;
    bool observed;
} ActivatedRow;

static ActivatedRow decode_activation(const Campaign *campaign, uint64_t native) {
    uint16_t id = (uint16_t)native;
    uint8_t mode = (uint8_t)(native >> 16);
    bool seeing = native && story.menu.mode == mode && (story.menu.mask & bit_for(id))
                  && recent(campaign->now, story.menu_at, 8000);

    return (ActivatedRow){id, mode, native >> 24, seeing};
}

static bool ballot_context_valid(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const Ballot *ballot = &local->plan;
    /* The input hook guards the instant of the press. A held choice
       must also lose authority if a named crew subsequently breaks up,
       even when an old campaign heartbeat is still fresh. */
    if (campaign->library && campaign->mission == AC6_GARAGE_MISSION && !story.post
        && (!campaign->crew_present || point_empty(campaign->campaign_id))
        && (!ballot->kind || (ballot->kind == PLAN_SORTIE && ballot->stage <= PLAN_RELEASED))) {
        story.choice = (LocalChoice){0};
        if (ballot->kind)
            cancel(campaign, "Both campaign pilots must be present for this sortie.");
        return false;
    }
    /* A partner may open training after a proposal, or both may
       practice while paired. Never carry a list click across that
       boundary. Leave already committed campaign actions intact. */
    if (!local->live && !peer->live
        && (story_personal(campaign->mission) || story_personal(campaign->peer_mission))) {
        story.choice = (LocalChoice){0};
        if (ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED)
            cancel(campaign,
                   "Campaign selection canceled. Finish solo activities before choosing again.");
        if (!ballot->kind || ballot->stage < PLAN_RELEASED)
            return false;
    }
    /* A guest choice can precede the proposal. Capture and validate it
       HERE, not when a peer message happens to arrive. An already-running
       native row continues to use the separate direct receipt below. */
    if (story.choice.id && !local_choice_live(campaign)) {
        if (ballot->kind == PLAN_SORTIE && ballot->stage <= PLAN_RELEASED && !story.manual_launched
            && ((story.choice.ticket && story.choice.ticket == ballot->ticket)
                || (ballot->vote == VOTE_YES && ballot->id == story.choice.id
                    && ballot->mode == story.choice.mode))) {
            cancel(campaign, "Mission list changed. Selection canceled.");
            return false;
        }
        story.choice = (LocalChoice){0};
    }

    return true;
}

/* Decide which ticket, if any, can still accept a choice on this frame.
   A new click may replace a proposal only before both votes are in. */
static uint16_t reconcile_choice(const Campaign *campaign, ActivatedRow activation, uint16_t click,
                                 bool consumed) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    if (ballot->stage == PLAN_CANCELED
        && ((campaign->host && local->menu_mode
             && (activation.observed || click
                 || (!consumed && campaign->action == CAMPAIGN_CONFIRM)))
            || (!campaign->host && peer_ballot->ticket && peer_ballot->ticket != ballot->ticket
                && (peer_ballot->stage == PLAN_PROPOSED || peer_ballot->stage == PLAN_READY))))
        forget_plan();
    if (activation.observed && !ballot->kind && campaign->host && !story.post)
        propose(campaign,
                (Ballot){.kind = PLAN_SORTIE,
                         .ticket = serial(),
                         .id = activation.id,
                         .mode = activation.mode},
                !branch(activation.id, activation.mode));
    if (!campaign->host && ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED
        && peer_ballot->kind == PLAN_SORTIE && ballot->ticket != peer_ballot->ticket
        && (peer_ballot->stage == PLAN_PROPOSED || peer_ballot->stage == PLAN_READY)
        && !story.manual_launched && !story.post)
        forget_plan();
    bool agreed = ballot->kind == PLAN_SORTIE && ballot->vote == VOTE_YES
                  && same_plan(ballot, peer_ballot) && peer_ballot->vote == VOTE_YES;
    if (agreed && click && click != ballot->id)
        click = 0; /* Back cancels a settled pair */
    if (!campaign->host && click && ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED
        && ballot->vote == VOTE_YES && !agreed && !story.manual_launched
        && (click != ballot->id || ballot->mode != local->menu_mode)) {
        /* If the guest was ready before the host, a new explicit pick
           must retract the old vote BEFORE advertising the new one. */
        ballot->vote = VOTE_PENDING;
        story.urgent = true;
        story.sortie_journal = (Journal){0};
        story.selected_arm = story.proposed_here = 0;
        if (ballot->stage == PLAN_READY)
            stage(campaign, PLAN_PROPOSED);
    }
    if (campaign->host && ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED
        && !story.manual_launched && !agreed && local->menu_mode && local->highlight
        && ((click && (click != ballot->id || ballot->mode != local->menu_mode))
            || (!click && !consumed && campaign->action == CAMPAIGN_CONFIRM
                && (ballot->id != local->highlight || ballot->mode != local->menu_mode)))) {
        /* A fresh host choice replaces, rather than mutating, the old
           ticket. A previous wing vote can never authorize another row. */
        forget_plan();
    }

    return click;
}

static bool open_ballot(const Campaign *campaign, uint16_t click, bool consumed, bool activated) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    if (!consumed && !ballot->kind && campaign->action == CAMPAIGN_DECLINE && story.choice.id) {
        story.choice = (LocalChoice){0};
        return false;
    }
    if (!consumed && click && !story.review.clicked && !activated
        && (!ballot->kind || (ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED))
        && (!peer_ballot->kind
            || (peer_ballot->kind == PLAN_SORTIE
                && (peer_ballot->stage <= PLAN_READY || peer_ballot->stage == PLAN_CANCELED)))) {
        /* Even if the new row can't yet be proved, another explicit
           choice is never agreement with our previous one. */
        if (story.choice.id && (click != story.choice.id || local->menu_mode != story.choice.mode))
            story.choice = (LocalChoice){0};
        if (choose_row(campaign, click) && !campaign->host
            && (!peer_ballot->kind || peer_ballot->id != click
                || peer_ballot->mode != local->menu_mode))
            suggestion_choose(campaign, click, local->menu_mode);
    }
    if (!ballot->kind && (!story.post || local->focus))
        begin_plan(campaign, click, consumed);

    return ballot->kind && !stop_finished_retry(campaign);
}

static bool accept_activation(const Campaign *campaign, ActivatedRow activation, uint16_t *click) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;

    if (!activation.observed || ballot->kind != PLAN_SORTIE || ballot->stage > PLAN_READY)
        return true;
    const uint16_t id = activation.id;
    const uint8_t mode = activation.mode;
    if (id != ballot->id || mode != ballot->mode) {
        cancel(campaign, "AC6 accepted a different row. Return to the shared contract list.");
        return false;
    }
    story.manual_launched = true;
    story.manual = id;
    /* The secondary path has already entered preparation locally.
       Consume its own live receipt as a normal press exactly once.
       apply_action must not activate the same game row again. */
    bool approved = !campaign->host && ballot->vote == VOTE_PENDING
                    && activation.ticket == ballot->ticket && same_plan(ballot, peer_ballot)
                    && (peer_ballot->stage == PLAN_PROPOSED || peer_ballot->stage == PLAN_READY)
                    && campaign->epoch == story.attempt
                    && campaign->peer_epoch == story.attempt_peer && !local->live && !peer->live
                    && (!local->pending || local->pending == id) && !branch(id, mode)
                    && matching_books(local, peer)
                    && same_journal(&story.invitation_journal, local);
    if (approved)
        *click = id;
    trace(campaign, "story.direct", id, mode, approved);
    if (!approved && !campaign->host && ballot->vote == VOTE_PENDING && !branch(id, mode)) {
        cancel(campaign, mode == MODE_REPLAY
                             ? "Selection changed. Return to Replay Mission and choose again."
                             : "Selection changed. Return to Missions and choose again.");
        return false;
    }

    return true;
}

/* Hold the terminal stages long enough for the other copy to see the receipt.
   Once released, do not reconsider the choice while waiting for the guest. */
static bool ballot_delivery_handled(const Campaign *campaign, bool match, bool consumed) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    if (ballot->stage == PLAN_CANCELED || ballot->stage == PLAN_APPLIED) {
        if (ballot->stage == PLAN_APPLIED) {
            if (match && peer_ballot->stage == PLAN_CANCELED) {
                say("Your wingmate could not start. Check both screens before continuing.");
            } else if ((ballot->kind == PLAN_RETRY || ballot->kind == PLAN_RESTART)
                       && campaign->epoch == story.attempt)
                say(ballot->marker ? "Retrying from checkpoint..." : "Restarting mission...");
            else if (ballot->kind == PLAN_SORTIE && !local->focus)
                say("Contract accepted. Continue through AC6's briefing.");
        }
        /* Keep receipts alive through a loading peer's final confirmation. */
        if (match && ballot->stage == PLAN_APPLIED && peer_ballot->stage == PLAN_APPLIED)
            story.receipt = true;
        if (!recent(campaign->now, story.plan_at, ballot->stage == PLAN_CANCELED ? 3500 : 12000)
            || (story.receipt && !recent(campaign->now, story.plan_at, 1800)))
            forget_plan();
        return true;
    }
    if ((match && peer_ballot->stage == PLAN_CANCELED) || (!campaign->host && !match)) {
        cancel(campaign, "Team choice withdrawn.");
        return true;
    }
    if (!consumed && campaign->action == CAMPAIGN_DECLINE && ballot->stage < PLAN_RELEASED) {
        cancel(campaign, "Team choice declined.");
        return true;
    }
    /* Leaving the list one has actually confirmed is unambiguous.
       A partner still at the garage hasn't backed out. Neither an
       editor covering the list nor a gap between frames counts. */
    if (ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED
        && (ballot->vote == VOTE_YES || story.proposed_here == ballot->ticket) && !local->menu_mode
        && !local->focus && !local->live && !local->pending && !local->film
        && campaign->mission == AC6_GARAGE_MISSION && campaign->epoch == story.attempt
        && story.menu_at && !recent(campaign->now, story.menu_at, 600) && hangar_ready()) {
        trace(campaign, "story.selection", ballot->id, ballot->ticket, 3);
        cancel(campaign, "Mission selection canceled.");
        return true;
    }
    bool waiting_selection =
        ballot->kind == PLAN_SORTIE && ballot->stage < PLAN_RELEASED
        && (local->menu_mode == ballot->mode || peer->menu_mode == ballot->mode) && !local->focus
        && !peer->focus;
    /* A pilot may legitimately spend minutes on the list or in Assembly.
       Once both pilots have voted, the nine-second delivery lease starts
       at RELEASE. Never expire it against the old proposal timestamp:
       the wing may already have accepted by the next host tick. */
    bool delivering = ballot->kind == PLAN_SORTIE && ballot->stage == PLAN_RELEASED;
    if ((!waiting_selection && !delivering && !recent(campaign->now, story.plan_at, 120000))
        || (ballot->stage == PLAN_RELEASED && !recent(campaign->now, story.go_at, 9000))) {
        cancel(campaign, "Team choice expired. Check both screens.");
        return true;
    }
    if (ballot->stage == PLAN_RELEASED) {
        if (campaign->host && match && peer_ballot->stage == PLAN_APPLIED)
            apply_action(campaign);
        else
            say("Waiting for your wingmate's confirmation...");
        return true;
    }

    return false;
}

/* One transition per pilot. The guest applies on RELEASE, the host on
   the guest's APPLIED receipt. Neither means that AC6 has loaded the map. */
static void release_ballot(const Campaign *campaign, bool match) {
    const StoryFrame *peer = &story.peer;
    const Ballot *ballot = &story.me.plan, *peer_ballot = &peer->plan;
    stage(campaign, PLAN_READY);
    if (match && campaign->host && peer_ballot->stage == PLAN_READY) {
        stage(campaign, PLAN_RELEASED);
    } else if (match && !campaign->host && peer_ballot->stage == PLAN_RELEASED) {
        apply_action(campaign);
    } else if (ballot->kind == PLAN_SORTIE) {
        if (!peer->menu_mode && !peer->pending)
            say("Your choice is in. Waiting for your partner to open Sortie > %s.",
                ballot->mode == MODE_REPLAY ? "Replay Mission" : "Missions");
        else if (!match || peer_ballot->vote != VOTE_YES)
            say("Waiting for your wingmate to confirm.");
        else
            say("Both ready. Opening the briefing together.");
    } else
        say("Waiting for both pilots to retry.");
}

/* Coordinate the two independent ballots: proposal, consent, release and completion. */
static void mission_vote_tick(const Campaign *campaign, uint16_t click, bool consumed,
                              const StoryDecision *answer) {

    uint64_t native = atomic_exchange(&bridge.natural, 0);
    retry_conflict(campaign);
    if (!ballot_context_valid(campaign))
        return;
    ActivatedRow activation = decode_activation(campaign, native);
    click = reconcile_choice(campaign, activation, click, consumed);
    if (!open_ballot(campaign, click, consumed, activation.observed)
        || !accept_activation(campaign, activation, &click))
        return;
    const Ballot *ballot = &story.me.plan;
    bool match = same_plan(ballot, &story.peer.plan);
    if (ballot_delivery_handled(campaign, match, consumed))
        return;
    bool consent =
        !consumed && campaign->action == CAMPAIGN_CONFIRM && campaign->now > story.plan_at;
    if (ballot->kind == PLAN_SORTIE) {
        if (!sortie_consent_ready(campaign, click, match, consent, answer))
            return;
    } else if (!restart_consent_ready(campaign, match, consent)) {
        return;
    }

    release_ballot(campaign, match);
}

static bool flight_consent(const Campaign *campaign) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    if (!same_attempt(campaign) || !local->focus || !peer->focus || local->menu_mode
        || !branch(local->live, campaign->host ? local->mode : peer->mode)
        || field_action(local->plan.kind) || field_action(peer->plan.kind)
        || campaign->action == CAMPAIGN_RETURN || campaign->action == CAMPAIGN_RETRY
        || campaign->action == CAMPAIGN_RESTART)
        return false;
    if (local->consent == local->live && peer->consent == peer->live && !local->route_veto
        && !peer->route_veto)
        return false;
    /* AC6's direct path. Never infer route consent from
       a matching map: two variants may load the very same map. */
    if (campaign->action == CAMPAIGN_DECLINE) {
        local->route_veto = 1;
        local->consent = 0;
        local->launch = 0;
        story.urgent = true;
        trace(campaign, "story.decline", local->live, local->mode, 0);
    } else if (campaign->action == CAMPAIGN_CONFIRM) {
        local->route_veto = 0;
        local->consent = local->live;
        story.consent_mode = local->mode;
        story.urgent = true;
    }
    if (local->route_veto)
        say("Route declined. Return together or reconsider the route.");
    else if (peer->route_veto)
        say("Your wingmate declined this route. Return together to choose a different mission.");
    else if (local->consent != local->live)
        say("Route choice. Confirm this decision or decline.");
    else
        say("Waiting for your wingmate to accept this route.");
    return true;
}
