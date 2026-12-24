/* Consent and a valid restart destination are separate. Never acknowledge a
   restart while the local save writer or result screen owns the transition. */
static inline bool restart_consent_ready(const Campaign *campaign, bool match, bool consent) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    if (!same_attempt(campaign) || campaign->epoch != story.attempt
        || campaign->peer_epoch != story.attempt_peer
        || (ballot->kind == PLAN_RETRY
            && (!common_checkpoint() || local->marker != ballot->marker
                || local->cp_cell != story.attempt_cell))
        || local->live != ballot->id || ballot->mode != (campaign->host ? local->mode : peer->mode)
        || local->pending || !local->focus || local->film) {
        cancel(campaign, "Restart canceled: the mission or checkpoint changed.");
        return false;
    }
    if ((ballot->kind == PLAN_RETRY && ballot->marker
         && (local->retry == PLAN_RETRY || campaign->action == CAMPAIGN_RETRY))
        || (ballot->kind == PLAN_RESTART
            && (local->retry == PLAN_RESTART || campaign->action == CAMPAIGN_RESTART)))
        ballot->vote = VOTE_YES;
    if (consent)
        ballot->vote = VOTE_YES;
    if (ballot->vote != VOTE_YES) {
        if (ballot->kind == PLAN_RESTART)
            say("Restart the mission? You will lose checkpoint progress.");
        else if (ballot->marker)
            say("Retry from the shared checkpoint?");
        else
            say("No checkpoint. Restart the mission?");
        return false;
    }
    if (!match || peer_ballot->vote != VOTE_YES) {
        say("Waiting for your wingmate to confirm the restart.");
        return false;
    }
    if (local->pause)
        set_pause_state(campaign, false);
    if (!campaign->engine || atomic_load(&control.opened) || atomic_load(&control.waiting)) {
        if (ballot->stage == PLAN_READY)
            stage(campaign, PLAN_PROPOSED);
        say("Resume the mission on both screens to retry.");
        return false;
    }
    {
        /* Do not tell the other game READY and then discover our
           own mission row, driver or checkpoint can't be used. */
        RetryTarget target;
        enum RetryCheck reason = retry_precheck(campaign, ballot, false, &target);
        if (reason) {
            if (ballot->stage == PLAN_READY)
                stage(campaign, PLAN_PROPOSED);
            if (!story.retry_blocked)
                story.retry_blocked = campaign->now;
            if (story.retry_reason != reason) {
                story.retry_reason = (uint8_t)reason;
                trace(campaign, "duo.retry-block", ballot->id, ballot->marker, reason);
            }
            if (reason == RETRY_TARGET_CHANGED || peer_ballot->stage == PLAN_RELEASED
                || !recent(campaign->now, story.retry_blocked,
                           reason == RETRY_WRITER_BUSY ? 7500 : 2600)) {
                if (reason == RETRY_PROGRESS_CHANGED)
                    cancel(campaign,
                           "Campaign records differ. Check both mission results before retrying.");
                else if (reason == RETRY_WRITER_BUSY)
                    cancel(campaign,
                           "AC6 is still saving. Let it finish, then choose a restart together.");
                else
                    cancel(campaign,
                           "Restart unavailable. Choose the same restart in both AC6 menus.");
            } else if (reason == RETRY_WRITER_BUSY)
                say("Waiting for AC6 to finish saving before restarting.");
            else if (reason == RETRY_PROGRESS_CHANGED)
                say("Checking both co-op campaign records before restarting.");
            else
                say("Checking AC6's restart destination on both screens...");
            return false;
        }
        story.retry_target = target;
        story.retry_blocked = 0;
        story.retry_reason = 0;
    }
    return true;
}
