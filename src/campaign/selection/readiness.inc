/* A matching list, progress and unexpired plan are required before readiness. */
static bool mission_row_ready(const Campaign *campaign, const Ballot *ballot) {
    const StoryFrame *local = &story.me;
    uint64_t bit = bit_for(ballot->id);
    if (!local->book || !story.peer.book || !local->cycle || !story.peer.cycle) {
        say("Waiting for both AC6 campaign records.");
        return false;
    }
    if (local->cycle != story.peer.cycle) {
        story.cue = CUE_DIFFER_CYCLE;
        say("Different campaign cycles. Check Load Earlier Save before selecting a mission.");
        return false;
    }
    if (cross_route(ballot)) {
        story.cue = CUE_DIFFER_LIST;
        say(local->available != story.peer.available
                ? "Different missions unlocked. Check both co-op mission lists before choosing."
                : "Campaign records differ or mission unavailable. Check both mission lists.");
        return false;
    }
    if (waiting_result() || pending_other(ballot)) {
        story.cue = CUE_UNSETTLED_RESULT;
        say("Previous result not confirmed. Check both mission lists and Load Earlier Save.");
        return false;
    }
    if (story.manual_launched)
        return true;
    if (!local->menu_mode) {
        say(campaign->host ? "Reopen Sortie > %s to finish selecting."
                           : "Host selected a mission. Open Sortie > %s.",
            ballot->mode == MODE_REPLAY ? "Replay Mission" : "Missions");
        return false;
    }
    if (local->menu_mode != ballot->mode) {
        say("Open %s on both screens.",
            ballot->mode == MODE_REPLAY ? "Replay Mission" : "Missions");
        return false;
    }
    if (!(local->menu_mask & bit)) {
        story.cue = CUE_DIFFER_LIST;
        say("Not on your list. Choose a mission available to both pilots.");
        return false;
    }
    if (local->highlight != ballot->id) {
        if (ballot->vote == VOTE_YES || choice_matches(campaign, ballot)) {
            /* Do not fight the cursor or churn READY on observer ticks.
               Only apply_action needs to focus the row, at dispatch. */
            return true;
        }
        if (local_choice_live(campaign))
            return false; /* two different explicit choices */
        if (campaign->host) {
            say("Select another mission to replace this one, or use Cancel selection.");
            return false;
        }
        if (campaign->mission_view && !story.nav_at) {
            const Contract *offer = contract(ballot->id);
            Menu actual;
            if (offer && read_menu(campaign->read, campaign->image, campaign->mission_view, &actual)
                && actual.mode == ballot->mode && (actual.mask & bit)) {
                unsigned index = actual.index[offer - contracts];
                story.nav_at = campaign->now;
                bool moved = move_row(campaign->image, campaign->mission_view, index);
                trace(campaign, "story.focus", ballot->id, index, moved);
            }
        }
        say("Highlight the mission above in AC6, then confirm it.");
        return false;
    }
    return true;
}
