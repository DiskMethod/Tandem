/* Proposal lifetime, explicit cancellation and retry conflicts. */
static bool same_plan(const Ballot *a, const Ballot *ballot) {
    return a->ticket && a->ticket == ballot->ticket && a->id == ballot->id
           && a->mode == ballot->mode && a->kind == ballot->kind
           && (a->kind == PLAN_SORTIE || a->marker == ballot->marker);
}

static void stage(const Campaign *campaign, unsigned value) {
    Ballot *ballot = &story.me.plan;
    if (ballot->stage == value)
        return;
    if (ballot->kind == PLAN_SORTIE && (value == PLAN_PROPOSED || value == PLAN_CANCELED)) {
        ballot->protection = SAVE_NONE;
        story.protecting = story.protect_arm = 0;
    }
    ballot->stage = (uint8_t)value;
    if (value == PLAN_RELEASED)
        story.go_at = campaign->now;
    if (value == PLAN_APPLIED || value == PLAN_CANCELED)
        story.plan_at = campaign->now;
    trace(campaign, "story.plan", ballot->id, ballot->kind, ballot->stage);
    story.urgent = true;
}

/* RELEASE is not an undoable two-machine transaction. If one game has
   already accepted the request and the other cancels, never issue a
   compensating reload or authorize one-player combat. Keep each game's
   own result and the original anchor available to the regroup path. */
static void retry_conflict(const Campaign *campaign) {
    StoryFrame *local = &story.me;
    const Ballot *ballot = &local->plan, *p = &story.peer.plan;
    if (!field_action(ballot->kind) || !same_plan(ballot, p) || !local->live
        || local->live != ballot->id
        || !((ballot->stage == PLAN_APPLIED && p->stage == PLAN_CANCELED)
             || (p->stage == PLAN_APPLIED && ballot->stage == PLAN_CANCELED))
        || story.interrupted_retry == ballot->ticket
        || (campaign->epoch != story.attempt
            && local->duo.ticket != duo_vote_ticket(ballot->ticket, ballot->marker != 0)))
        return;
    DuoDeparture *departure = &story.departure;
    story.interrupted_retry = ballot->ticket;
    if ((departure->pending >> 8) == ballot->ticket && duo_vote_load(departure->pending)) {
        departure->pending = departure->accepted_at = 0;
        departure->target = 0;
    }
    departure->eligible = false;
    departure->interrupted = true;
    if (local->duo.state != DUO_LOBBY)
        local->duo.state = DUO_RECOVER;
    local->retry = 0;
    story.retry_at = story.down_at = 0;
    story.urgent = true;
    trace(campaign, "duo.retry-split", ballot->id, ballot->marker, ballot->stage == PLAN_APPLIED);
    note(campaign, "Only one game accepted the retry. Let AC6 finish, then regroup in the garage.");
}

static void close_review(void) {
    atomic_store(&bridge.review, 0);
    story.review.prompt = story.review.arm = 0;
    story.review.ticket = 0;
    story.review.clicked = false;
}

static void cancel(const Campaign *campaign, const char *explanation) {
    if (story.me.plan.stage == PLAN_CANCELED)
        return;
    story.me.retry = 0;
    story.retry_at = 0;
    if (story.me.plan.ticket && (story.departure.pending >> 8) == story.me.plan.ticket) {
        story.departure.pending = 0;
        story.departure.target = 0;
    }
    story.selected_arm = 0;
    story.choice = (LocalChoice){0};
    close_review();
    story.proposed_here = 0;
    story.me.plan.vote = VOTE_NO;
    stage(campaign, PLAN_CANCELED);
    if (explanation)
        note(campaign, explanation);
    retry_conflict(campaign);
}

static bool stop_finished_retry(const Campaign *campaign) {
    const StoryFrame *local = &story.me;
    const Ballot *ballot = &local->plan;
    if (!field_action(ballot->kind) || ballot->stage >= PLAN_APPLIED
        || !result_preempts_retry(false))
        return false;
    trace(campaign, "duo.retry-result", ballot->id, ballot->stage, finish_signals());
    cancel(campaign, "Restart canceled. AC6 is resolving the mission.");
    return true;
}

static void forget_plan(void) {
    atomic_store(&bridge.invitation, 0);
    close_review();
    story.proposed_here = 0;
    story.selected_arm = 0;
    if (story.choice.ticket)
        story.choice = (LocalChoice){0};
    story.prior_ticket = story.me.plan.ticket;
    story.me.plan = (Ballot){0};
    story.manual_launched = false;
    story.receipt = false;
    story.protecting = story.protect_arm = 0;
    story.follow = 0;
    story.plan_at = story.go_at = story.nav_at = 0;
    story.urgent = true;
}

static void pin_sortie(void) {
    const StoryFrame *local = &story.me;
    story.sortie_journal = (Journal){.available = local->available,
                                     .cleared = local->cleared,
                                     .locked = local->locked,
                                     .chapter = local->chapter,
                                     .cycle = local->cycle};
}

static void propose(const Campaign *campaign, Ballot ballot, bool voted) {
    atomic_store(&bridge.invitation, 0);
    close_review();
    story.proposed_here = 0;
    story.selected_arm = 0;
    story.plan_at = campaign->now;
    story.retry_target = (RetryTarget){0};
    story.retry_blocked = 0;
    story.retry_reason = 0;
    story.attempt = campaign->epoch;
    story.attempt_peer = campaign->peer_epoch;
    story.attempt_cell = ballot.kind == PLAN_RETRY ? story.me.cp_cell : 0;
    if (ballot.kind == PLAN_SORTIE) {
        ballot.protection = SAVE_NONE; /* copying a proposal never copies backup consent */
        story.protecting = story.protect_arm = 0;
        story.sortie_journal = (Journal){0};
        voted = voted && story.me.book && story.me.cycle;
        if (voted)
            pin_sortie();
    }
    ballot.vote = voted ? VOTE_YES : VOTE_PENDING;
    ballot.stage = PLAN_IDLE;
    story.me.plan = ballot;
    story.follow = ((uint64_t)serial() << 8) | ballot.mode;
    story.go_at = story.nav_at = 0;
    stage(campaign, PLAN_PROPOSED);
}

static bool same_journal(const Journal *j, const StoryFrame *local) {
    return local->book && j->cycle && j->cycle == local->cycle && j->chapter == local->chapter
           && j->cleared == local->cleared && j->locked == local->locked
           && j->available == local->available;
}
