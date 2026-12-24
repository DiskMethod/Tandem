/* Human-facing lobby and in-mission waiting reasons. */
static void idle_status(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (story_personal(campaign->mission)) {
        say("Playing solo. You are still paired. Return to the garage for campaign missions.");
        return;
    }
    if (!local->live && story_personal(campaign->peer_mission)) {
        say("Your wingmate is playing solo. Choose a mission together when both are back.");
        return;
    }
    const Contract *mine = contract(local->live), *other = contract(peer->live);
    if (mine && other && local->mode == MODE_STORY && peer->mode == MODE_STORY
        && ((mine->follow && (mine->follow == peer->live || mine->follow == local->pending))
            || (other->follow
                && (other->follow == local->live || other->follow == peer->pending)))) {
        say("AC6 is continuing directly into the next mission. Waiting for both pilots.");
        return;
    }
    if (local->menu_mode && !local->plan.kind) {
        if (waiting_result())
            say("AC6 has not reported the previous clear on both screens.");
        else if (!campaign->host)
            say(local_choice_live(campaign)
                    ? "Mission selected. Waiting for the host. Back cancels."
                    : "Select a mission to propose it. Your selection counts when the host "
                      "agrees.");
        else if (!peer->menu_mode)
            say("Select a mission in AC6. Your partner can finish in the garage.");
        else if (!(peer->menu_mask & bit_for(local->highlight)))
            say("Your wingmate doesn't have this mission available.");
        else if (row_kind(local->highlight, local->menu_mode) == ROW_ALTERNATIVES)
            say("Story decision. Both pilots select the same route once.");
        else
            say("Confirm this mission in AC6.");
    } else if (local->retry && !local->plan.kind)
        say(local->retry == PLAN_RESTART ? "Requesting a full restart..."
                                         : "Requesting a team retry...");
    else if (local->focus && peer->focus && local->live && peer->live && local->live != peer->live)
        say("Different missions. Choose the same contract and variant on both screens.");
    else if (local->focus && peer->focus && local->mode && peer->mode && local->mode != peer->mode)
        say("One pilot is replaying. Both must use Missions or both use Replay Mission.");
    else if (!local->focus && !local->pending && !local->menu_mode && !local->plan.kind) {
        if (local->credit && needs_result(local, peer))
            say("AC6 credited your mission. Waiting for your wingmate's result.");
        else if (!local->live && retry_predecessor(local, peer))
            say("Reloading the mission together.");
        else if (between_worlds(local))
            return;
        else if (peer->focus && !local->live)
            say("Your partner is already deployed. Continue the selected sortie here.");
        else if (!local->live && !peer->live) {
            /* Joining a loaded campaign happens in the background. No
               action is required until someone actually picks a mission. */
            if (campaign->library && campaign->mission == AC6_GARAGE_MISSION)
                return;
            if (local->duo.armed && peer->duo.armed) {
                if (!campaign->library && !story.status[0] && !story.cue && !story.issue)
                    story.cue = CUE_PAIRED;
                say(campaign->library
                        ? "Campaign verified. Preparing both pilots."
                        : "Paired. Both choose New Game, or Continue your co-op campaign.");
            } else if (story_lobby() != LOBBY_UNKNOWN)
                say(campaign->host ? "Open Sortie > Missions to choose your next contract."
                                   : "Open Sortie > Missions to join the host.");
            else if (story.departure.local)
                return;
            else
                say("Checking both games before starting...");
        }
    }
}
