#ifndef TANDEM_SORTIE_BACKUP_H
#define TANDEM_SORTIE_BACKUP_H

/* A ballot is reversible, calling the game's row is not. Keep the same
   ballot and list open during the paired commit. No extra timer in the
   normal path: only the recovery relay can prove both histories. A slow
   or unavailable backup can offer a SECOND, independent choice, never
   permission to start the level or to ignore an unsafe journal. */
static bool backup_veto(const Campaign *campaign) {
    return campaign->points && point_blocks_sortie(campaign->points->code);
}

static bool backup_reviewing(const Campaign *campaign) {
    const Ballot *ballot = &story.me.plan, *peer_ballot = &story.peer.plan;
    return story.review.prompt && story.review.ticket == ballot->ticket
           && ballot->kind == PLAN_SORTIE && ballot->vote == VOTE_YES && ballot->stage == PLAN_READY
           && ballot->protection == SAVE_ASK && same_plan(ballot, peer_ballot)
           && peer_ballot->vote == VOTE_YES && peer_ballot->stage == PLAN_READY
           && campaign->room == story.me.room && campaign->linked
           && campaign->epoch == story.attempt && campaign->peer_epoch == story.attempt_peer
           && story.review.arm == story.menu_arm && campaign->mission == AC6_GARAGE_MISSION
           && (story.manual_launched
               || (story.menu_arm && story.me.menu_mode == ballot->mode
                   && story.me.highlight == ballot->id
                   && (story.me.menu_mask & bit_for(ballot->id))))
           && !story.exit.active && !story.me.film && !story.peer.film && peer_fresh(campaign)
           && !backup_veto(campaign) && !cross_route(ballot) && !waiting_result()
           && !pending_other(ballot) && same_journal(&story.sortie_journal, &story.me);
}

static void protect_stage(const Campaign *campaign, Ballot *ballot, unsigned value) {
    if (ballot->protection == value)
        return;
    close_review();
    ballot->protection = (uint16_t)value;
    story.urgent = true;
    trace(campaign, "story.backup", ballot->id, ballot->ticket, value ? value - SAVE_WAIT + 1 : 0);
}

static void offer_without_point(const Campaign *campaign, Ballot *ballot, uint16_t click,
                                bool consent) {
    if (ballot->protection == SAVE_SKIP)
        return;
    /* Only the backup exception needs a second, notice-bound press.
       The explicit panel action is also bound to the exact
       prompt, not just to the mission or the previous route decision. */
    if (backup_reviewing(campaign) && recent(campaign->now, story.rx, MENU_MS)
        && ((story.review.clicked && click == ballot->id && campaign->mission_view
             && story.menu_at == campaign->now)
            || consent)) {
        protect_stage(campaign, ballot, SAVE_SKIP);
        return;
    }
    protect_stage(campaign, ballot, SAVE_ASK);
    if (!story.review.prompt) {
        story.review.arm = story.menu_arm;
        story.review.ticket = ballot->ticket;
        story.review.prompt =
            ((uint64_t)serial() << 24) | ((uint32_t)ballot->mode << 16) | ballot->id;
        if (!backup_reviewing(campaign)) {
            close_review();
            return;
        }
        atomic_store(&bridge.review, story.review.prompt);
    }
}

static bool sortie_backup(const Campaign *campaign, Ballot *ballot, const Ballot *peer_ballot,
                          bool match, uint16_t click, bool consent) {
    if (!campaign->point_ready)
        return true; /* no recovery service in a standalone story fixture */
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (campaign->epoch != story.attempt || campaign->peer_epoch != story.attempt_peer
        || (story.protect_arm && story.protect_arm != story.menu_arm && !story.manual_launched)) {
        cancel(campaign, "Mission list changed. Choose the mission again.");
        return false;
    }
    if (backup_veto(campaign)) {
        cancel(campaign, "Check Load Earlier Save in CO-OP before selecting a mission.");
        return false;
    }
    if (!match || peer_ballot->vote != VOTE_YES || peer_ballot->stage == PLAN_PROPOSED) {
        /* A previous exception cannot follow a partner's withdrawn vote. */
        if (ballot->protection)
            protect_stage(campaign, ballot, SAVE_NONE);
        story.protecting = story.protect_arm = 0;
        return true;
    }
    if (!campaign->host && peer_ballot->stage == PLAN_RELEASED) {
        /* The host stops advertising the garage when it releases. Do
           not require that old sample again, or create a new vote here. */
        if (ballot->stage != PLAN_READY
            || (peer_ballot->protection == SAVE_SKIP && ballot->protection != SAVE_SKIP)
            || writer_state(campaign) != WRITER_IDLE) {
            cancel(campaign, "Save or selection changed. Choose this mission again.");
            return false;
        }
        protect_stage(campaign, ballot, peer_ballot->protection);
        return true;
    }
    if (peer_ballot->stage != PLAN_READY)
        return false;
    if (!story.protecting) {
        story.protecting = campaign->now;
        story.protect_arm = story.manual_launched ? 0 : story.menu_arm;
    }
    if (local->film || peer->film || !peer_fresh(campaign) || !recent(campaign->now, story.rx, 750)
        || writer_state(campaign) != WRITER_IDLE) {
        stage(campaign, PLAN_PROPOSED);
        say("Waiting for AC6 to finish saving.");
        return false;
    }
    stage(campaign, PLAN_READY);
    PointBook book = {local->cleared, local->locked, local->available, local->chapter,
                      local->cycle};
    if (campaign->host && campaign->point_ready(campaign, &book, ballot->mode == MODE_STORY)) {
        protect_stage(campaign, ballot, SAVE_NONE);
        return true;
    }
    /* Only the host initiates an exception. A guest cannot shorten
       the timeout or express consent on behalf of the other pilot.
       A genuine save may still finish during review. */
    bool failure =
        campaign->points
        && (campaign->points->code == P_LOCAL_QUIET || campaign->points->code == P_PEER_QUIET
            || campaign->points->code == P_UNAVAILABLE || campaign->points->code == P_NO_FILE);
    bool ask = campaign->host
                   ? (ballot->protection == SAVE_ASK || ballot->protection == SAVE_SKIP
                      || !recent(campaign->now, story.protecting, failure ? 2500 : 12000))
                   : (peer_ballot->protection == SAVE_ASK || peer_ballot->protection == SAVE_SKIP);
    if (ask)
        offer_without_point(campaign, ballot, click, consent);
    else
        protect_stage(campaign, ballot, SAVE_WAIT);
    if (ballot->protection == SAVE_SKIP && peer_ballot->protection == SAVE_SKIP) {
        if (campaign->host)
            trace(campaign, "story.unsaved", ballot->id, ballot->ticket, ballot->mode);
        return true;
    }
    say(ballot->protection == SAVE_ASK
            ? "No shared backup yet. Select again to continue without one, or cancel."
        : ballot->protection == SAVE_SKIP
            ? "Waiting for wingman to agree to continue without a new backup."
            : "Saving shared progress. Your mission is selected.");
    return false;
}
#endif
