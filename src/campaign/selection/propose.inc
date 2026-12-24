/* Record explicit local requests and retain the original row across a delayed peer reply. */
static void begin_plan(const Campaign *campaign, uint16_t click, bool consumed) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    bool confirm = !consumed && campaign->action == CAMPAIGN_CONFIRM;
    if (local->live && result_preempts_retry(false)) {
        if (local->retry) {
            local->retry = 0;
            story.retry_at = 0;
            story.urgent = true;
        }
        if (!consumed
            && (campaign->action == CAMPAIGN_RETRY || campaign->action == CAMPAIGN_RESTART))
            note(campaign, "Mission ending. Wait for AC6 to finish.");
        /* The wing may already have received a proposal. Let it send
           an explicit cancellation rather than leaving a stale vote. */
        if (campaign->host)
            return;
    } else if (!local->menu_mode && !consumed
               && (campaign->action == CAMPAIGN_RETRY || campaign->action == CAMPAIGN_RESTART)
               && same_attempt(campaign)) {
        unsigned kind = campaign->action == CAMPAIGN_RESTART ? PLAN_RESTART : PLAN_RETRY;
        story.retry_selection =
            kind == PLAN_RETRY ? story_retry_request(campaign) : (StoryDecision){0};
        story.retry_at = campaign->now;
        local->retry = (uint8_t)kind;
        story.urgent = true;
    }
    if (local->retry && !recent(campaign->now, story.retry_at, 25000))
        local->retry = 0;
    if (!campaign->host) {
        Ballot other = peer->plan;
        if (other.ticket && other.ticket != story.prior_ticket
            && (other.stage == PLAN_PROPOSED || other.stage == PLAN_READY)) {
            propose(campaign, other, false);
        }
        return;
    }
    if (local->menu_mode && (confirm || click)) {
        uint16_t id = click ? click : local->highlight;
        if (!id || !(local->menu_mask & bit_for(id)))
            return;
        propose(
            campaign,
            (Ballot){.kind = PLAN_SORTIE, .ticket = serial(), .id = id, .mode = local->menu_mode},
            confirm || !branch(id, local->menu_mode));
        return;
    }
    /* Direct mouse rows are ordinary AC6 actions and can bypass +100.
       Only recognize one if a displayed row and an actual local pending
       selection agree. Do not replay a pending Continue or a forced link. */
    if (!story.post && !local->focus && !local->menu_mode && local->pending
        && local->pending != story.manual && local->pending == story.menu.current
        && story.previous_mode && recent(campaign->now, story.menu_at, 90000)) {
        story.manual = local->pending;
        story.manual_launched = true;
        propose(campaign,
                (Ballot){.kind = PLAN_SORTIE,
                         .ticket = serial(),
                         .id = local->pending,
                         .mode = story.previous_mode},
                !branch(local->pending, story.previous_mode));
        return;
    }
    if (same_attempt(campaign) && local->focus && peer->focus && !local->film && !peer->film
        && !local->pending && !peer->pending && (local->retry || peer->retry)) {
        unsigned kind = local->retry ? local->retry : peer->retry;
        if (kind == PLAN_RETRY && !common_checkpoint()) {
            if (!local->cp || !peer->cp) {
                say("Checkpoint not verified. Choose the same restart in AC6 on both screens.");
                return;
            }
            /* A mismatch is never an implicit vote to lose progress. */
            kind = PLAN_RESTART;
        }
        propose(campaign,
                (Ballot){.kind = (uint8_t)kind,
                         .ticket = serial(),
                         .id = local->live,
                         .mode = local->mode,
                         .marker = kind == PLAN_RETRY ? local->marker : 0},
                local->retry == kind && (kind != PLAN_RETRY || local->marker));
    }
}

/* Preserve a real native row activation only in the list that produced it.
   Never turn a highlight, a replay, a replaced menu, a different contract,
   a past book or a peer's click into route consent. The owner and ticket
   are scoped by propose/forget_plan. A direct mouse launch uses its own
   receipt and is not fired again here. */
static void remember_early_selection(const Campaign *campaign, const Ballot *ballot,
                                     uint16_t click) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t bit = bit_for(ballot->id);
    unsigned kind = row_kind(ballot->id, ballot->mode);
    if (ballot->vote != VOTE_PENDING || story.manual_launched || !story.menu_arm
        || local->menu_mode != ballot->mode || local->highlight != ballot->id
        || !(local->menu_mask & bit) || campaign->epoch != story.attempt
        || campaign->peer_epoch != story.attempt_peer || kind == ROW_ALTERNATIVES
        || (peer->menu_mode && peer->menu_mode != ballot->mode)
        || (local->book && local->cycle && peer->book && peer->cycle
            && !matching_books(local, peer))
        || (peer->menu_mode == ballot->mode && !(peer->menu_mask & bit))) {
        story.selected_arm = 0;
        return;
    }
    if (story.selected_arm != story.menu_arm)
        story.selected_arm = 0;
    if (!story.selected_arm && click == ballot->id && kind == ROW_UNRESOLVED
        && campaign->mission_view && story.menu_at == campaign->now && local->book && local->cycle
        && (local->available & bit)) {
        pin_sortie();
        story.selected_arm = story.menu_arm;
        trace(campaign, "story.selection", ballot->id, ballot->ticket, 1);
    }
}
