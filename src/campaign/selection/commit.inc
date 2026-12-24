/* Numbers also appear in retry diagnostics. */
enum RetryCheck {
    RETRY_ALLOWED = 0,
    RETRY_WAIT_FOR_PEER = 1,
    RETRY_UNAVAILABLE = 2,
    RETRY_TARGET_CHANGED = 3,
    RETRY_PROGRESS_CHANGED = 4,
    RETRY_WRITER_BUSY = 5
};

/* Recheck local preconditions immediately before asking the game to launch or restart. */
/* The previous flight can stay paired through a momentary one-sided
   credit. That window cannot authorize discarding either pilot's CP.
   Pin progression at READY and re-read this pilot at invocation. The
   other journal may already be away in a legitimate teardown by then. */
static enum RetryCheck retry_precheck(const Campaign *campaign, const Ballot *ballot, bool apply,
                                      RetryTarget *target) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!apply
        && (!story.departure.confirmed
            || duo_silence(&story.departure, campaign->now) >= DUO_HICCUP))
        return RETRY_WAIT_FOR_PEER;
    if (writer_state(campaign) != WRITER_IDLE)
        return RETRY_WRITER_BUSY;
    if (!apply
        && (!same_progress(local, peer) || waiting_result()
            || (!local->book && (!story.departure.blank || !story.departure.anchor.ticket))
            || (branch(ballot->id, ballot->mode)
                && (local->route_veto || peer->route_veto || local->consent != ballot->id
                    || peer->consent != ballot->id))))
        return RETRY_PROGRESS_CHANGED;
    Journal current = {0};
    bool known = read_journal(campaign, &current);
    if (known != !!local->book || (known && !same_journal(&current, local)))
        return RETRY_PROGRESS_CHANGED;
    if (story.retry_target.cell
        && (known != story.retry_known || current.cleared != story.retry_journal.cleared
            || current.locked != story.retry_journal.locked
            || current.available != story.retry_journal.available
            || current.chapter != story.retry_journal.chapter
            || current.cycle != story.retry_journal.cycle))
        return RETRY_PROGRESS_CHANGED;
    if (!retry_ready_at(campaign, ballot->id, local->mode, ballot->marker, story.attempt_cell,
                        ballot->kind == PLAN_RESTART, target))
        return RETRY_UNAVAILABLE;
    if ((apply || story.retry_target.cell) && !same_retry_target(&story.retry_target, target))
        return RETRY_TARGET_CHANGED;
    if (writer_state(campaign) != WRITER_IDLE)
        return RETRY_WRITER_BUSY;
    if (!apply) {
        story.retry_journal = current;
        story.retry_known = known;
    }
    return RETRY_ALLOWED;
}

static void apply_action(const Campaign *campaign) {
    Ballot *ballot = &story.me.plan;
    if (ballot->kind == PLAN_SORTIE) {
        unsigned mode = ballot->mode;
        Journal current = {0};
        if (cross_route(ballot) || waiting_result() || pending_other(ballot)
            || !same_journal(&story.sortie_journal, &story.me) || !read_journal(campaign, &current)
            || !same_journal(&current, &story.me)) {
            cancel(campaign, "Campaign record changed. Reopen Missions and confirm together.");
            return;
        }
        if (!story.manual_launched) {
            if (!campaign->mission_view)
                return;
            Menu direct;
            if (!read_menu(campaign->read, campaign->image, campaign->mission_view, &direct)
                || direct.mode != mode || !(direct.mask & bit_for(ballot->id))
                || direct.mask != story.menu.mask || direct.instance != story.menu.instance
                || !story.menu_arm || (story.choice.ticket && !choice_matches(campaign, ballot))) {
                cancel(campaign, "Mission list changed. Choose the contract again.");
                return;
            }
            if (direct.current != ballot->id && !choice_focus(campaign, ballot))
                return;
        }
        story.me.route_veto = 0;
        story.me.consent = ballot->id;
        story.sortie_blocked = 0;
        story.consent_mode = (uint8_t)mode;
        story.me.launch = 0;
        story.post = ((uint64_t)ballot->ticket << 24) | ((uint64_t)mode << 16) | ballot->id;
        story.post_epoch = story.manual_launched ? story.attempt : campaign->epoch;
        story.accepted_at = campaign->now;
        story.accepted_menu = story.menu_arm;
        story.back_order = story.back_start = 0;
        story.back_reported = false;
        story.requested_at = 0;
        story.terminal = story.returned = false;
        story.me.order = (OrderWire){ballot->ticket, ballot->id, ballot->mode, ORDER_REVIEW};
        order_arm(story.post);
        trace(campaign, "story.sortie", ballot->id, ballot->ticket, ORDER_REVIEW);
        atomic_store(&bridge.prompt, 0);
        atomic_store(&bridge.prepared, story.post);
        story.choice = (LocalChoice){0};
        duo_expect(&story.departure, story.post_epoch, ballot->id, ballot->ticket, DUO_SORTIE);
        stage(campaign, PLAN_APPLIED);
        /* The original accepts the current row, not an ID from the network.
           AC6 remains responsible for its briefing, player confirmation,
           sortie assembly, map handoff and all campaign state changes. */
        if (!story.manual_launched) {
            reel_assign(campaign,
                        (HallWire){0, 0, ballot->ticket, ballot->id, ballot->mode, HALL_BRIEF, 0});
            activate_row(campaign->image, campaign->mission_view);
        }
    } else if (ballot->kind == PLAN_RETRY || ballot->kind == PLAN_RESTART) {
        if (!campaign->engine || stop_finished_retry(campaign))
            return;
        RetryTarget request;
        DuoArrival before = {.host = campaign->host ? story.attempt : story.attempt_peer,
                             .wing = campaign->host ? story.attempt_peer : story.attempt,
                             .ticket = duo_vote_ticket(ballot->ticket, ballot->marker != 0)};
        /* The wing may have loaded before its APPLIED receipt reached
           the host. Match that response to the OLD pair at proposal,
           never to the then-current, possibly advanced, peer epoch. */
        bool advanced = campaign->peer_epoch != story.attempt_peer;
        bool stale = story.attempt != campaign->epoch || !before.host || !before.wing
                     || (advanced
                         && (!campaign->host
                             || (story.peer.epoch != story.attempt_peer
                                 && !duo_pair(&before, &story.peer.duo.arrival))));
        enum RetryCheck problem =
            stale ? RETRY_TARGET_CHANGED : retry_precheck(campaign, ballot, true, &request);
        /* The wing may have committed the same retry while AC6 queued a
           local save between our READY and its APPLIED. Keep that vote
           briefly rather than stranding one pilot in the old attempt.
           Nothing is queued here: every subsequent attempt re-reads the
           writer, original target, ticket and journal before ONE call. */
        bool committed = campaign->host && ballot->stage == PLAN_RELEASED
                         && story.peer.plan.stage == PLAN_APPLIED
                         && same_plan(ballot, &story.peer.plan) && story.retry_target.cell;
        if (committed && story.retry_blocked && !recent(campaign->now, story.retry_blocked, 7500)) {
            cancel(campaign, "Save took too long. Regroup with your wingmate.");
            return;
        }
        if (committed && problem == RETRY_WRITER_BUSY) {
            if (!story.retry_blocked) {
                story.retry_blocked = campaign->now;
                story.retry_reason = RETRY_WRITER_BUSY;
                trace(campaign, "duo.retry-block", ballot->id, ballot->marker, RETRY_WRITER_BUSY);
            }
            say("Wingmate restarting. Waiting for AC6 to finish saving here.");
            return;
        }
        if (problem) {
            trace(campaign, "duo.retry-block", ballot->id, ballot->marker, problem);
            trace(campaign, "story.retryguard", ballot->kind, ballot->marker, story.cp_reason);
            cancel(campaign, "Local restart state changed. Retry canceled.");
            return;
        }
        /* The local result callback is independent of the last snapshot.
           Check it again after the writer and target preflight. */
        if (stop_finished_retry(campaign))
            return;
        story.retry_blocked = 0;
        story.retry_reason = 0;
        stage(campaign, PLAN_APPLIED);
        story.retry_at = 0;
        story.me.retry = 0;
        atomic_store(&bridge.active, 0);
        bool accepted = reload_here(campaign->image, ballot->marker != 0);
        trace(campaign, "story.retry", ballot->id, ballot->marker, accepted);
        if (!accepted)
            cancel(campaign, "AC6 did not accept the restart. Check both screens.");
        else {
            trace(campaign, "duo.retry-queue", ballot->id, ballot->marker,
                  retry_queue(campaign, &request, ballot->id));
            duo_expect(&story.departure, campaign->epoch, ballot->id, ballot->ticket,
                       ballot->marker ? DUO_CHECKPOINT : DUO_RESTART);
            story.departure.voted = before;
            story.departure.accepted_at = campaign->now;
        }
    }
}
