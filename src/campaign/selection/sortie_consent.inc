static inline bool sortie_consent_ready(const Campaign *campaign, uint16_t click, bool match,
                                        bool consent, const StoryDecision *answer) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    /* A vote belongs to the journal the pilot saw. A missing sample can
       wait, but a confirmed change cancels the vote even if both pilots
       now have identical progress. */
    if (story.sortie_journal.cycle && local->book && local->cycle
        && !same_journal(&story.sortie_journal, local)) {
        cancel(campaign, "Campaign record changed. Select the mission again to confirm.");
        return false;
    }
    /* Only the list visit, its contents and the campaign record own
       the choice. Hovering is never an activation or a withdrawal. */
    if (story.protect_arm && !story.manual_launched && local->menu_mode
        && (story.menu_arm != story.protect_arm || local->menu_mode != ballot->mode
            || !(local->menu_mask & bit_for(ballot->id)))) {
        cancel(campaign, "Mission selection changed. Choose the mission again.");
        return false;
    }
    if (click == ballot->id && campaign->mission_view)
        story.proposed_here = ballot->ticket;
    remember_early_selection(campaign, ballot, story.review.clicked ? 0 : click);
    if (!mission_row_ready(campaign, ballot)) {
        if (ballot->stage == PLAN_READY)
            stage(campaign, PLAN_PROPOSED);
        return false;
    }

    /* An explicit choice from this visit counts even on a story branch.
       The guest can browse elsewhere while waiting for the host to agree. */
    bool peer_lists_row = match && recent(campaign->now, story.rx, MENU_MS)
                          && (peer->menu_mask & bit_for(ballot->id));
    bool peer_proposal_open =
        peer_lists_row && peer->menu_mode == ballot->mode
        && (peer_ballot->stage == PLAN_PROPOSED || peer_ballot->stage == PLAN_READY);
    bool explicit_choice =
        choice_matches(campaign, ballot) && (campaign->host || peer_proposal_open);

    /* Only ordinary missions also accept a press recorded before the
       peer's list arrived or a direct press on the proposed row. */
    bool ordinary_row = !branch(ballot->id, ballot->mode);
    bool early_press = ordinary_row && story.selected_arm && peer_lists_row
                       && campaign->mission_view && story.menu_at == campaign->now;
    bool direct_press = ordinary_row && click == ballot->id && !story.review.clicked;

    if (ballot->vote != VOTE_YES && (consent || explicit_choice || early_press || direct_press)) {
        if (early_press)
            trace(campaign, "story.selection", ballot->id, ballot->ticket, 2);
        story.selected_arm = 0;
        ballot->vote = VOTE_YES;
    }
    if (ballot->vote == VOTE_YES && explicit_choice && !story.choice.ticket) {
        story.choice.ticket = ballot->ticket;
        trace(campaign, "story.selection", ballot->id, ballot->ticket, 6);
    }
    if (ballot->vote != VOTE_YES) {
        if (story.selected_arm)
            say("Mission selected. Waiting for your wingmate's mission list.");
        else if (!ordinary_row)
            say("Story decision. Both pilots must select the same mission.");
        else
            say("Confirm this mission in AC6.");
        return false;
    }
    if (!story.sortie_journal.cycle)
        pin_sortie();
    /* A generic ready command is not consent to fly unprotected.
       The panel answer passed the live decision check *and* must
       still own this precise no-backup prompt after re-evaluation. */
    bool opt_out = consent && answer && answer->kind == ASK_SORTIE
                   && answer->option == CARD_NO_BACKUP && answer->ticket == story.review.prompt;
    return sortie_backup(campaign, ballot, peer_ballot, match, click, opt_out);
}
