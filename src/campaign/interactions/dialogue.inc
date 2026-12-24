/* Match answers to the same in-mission question; a mission-list vote is never an answer. */
static unsigned choice_phase(const StoryFrame *local) {
    return local->dialog == PROMPT_REQUEST ? 6
           : local->dialog == PROMPT_TAKEN ? 5
           : local->released               ? 4
           : local->agreed                 ? 3
           : local->answer                 ? 2
           : local->dialog                 ? 1
                                           : 0;
}

static bool choice_tick(const Campaign *campaign, const Area *area, const StoryDecision *pressed) {
    if (!area->choice)
        return false;
    StoryFrame *local = &story.me, *peer = &story.peer;
    Inputs *inputs = &story.input;
    uint64_t token = inputs->token;
    uint64_t q = atomic_load(&bridge.answer);
    if (!local->dialog && atomic_load(&bridge.question) == token) {
        local->dialog = PROMPT_REQUEST;
        story.urgent = true;
        trace(campaign, "story.choice-request", local->live, 0, 0);
    }
    if (answer_unknown(token, q) && local->dialog != PROMPT_REQUEST) {
        local->dialog = PROMPT_REQUEST;
        story.urgent = true;
        trace(campaign, "story.choice-unread", local->live, 0, 0);
    } else if (!answer_unknown(token, q) && (!local->dialog || local->dialog == PROMPT_REQUEST)
               && atomic_load(&bridge.dialog) == token) {
        local->dialog = PROMPT_OPEN;
        story.urgent = true;
        trace(campaign, "story.choice-open", local->live, 0, 0);
    }
    if (local->released && local->dialog != PROMPT_TAKEN && atomic_load(&bridge.taken) == token) {
        local->dialog = PROMPT_TAKEN;
        story.urgent = true;
        trace(campaign, "story.choice-taken", local->live, local->released, 0);
    }
    if (local->dialog == PROMPT_OPEN && !local->answer && (q >> 2) == token && (q & 3) > 0
        && (q & 3) <= 2) {
        local->answer = (uint8_t)(q & 3);
        trace(campaign, "story.answer", local->live, local->answer, 0);
        story.urgent = true;
    }
    /* F2's field actions remain usable even when this screen never got
       the dialog. In particular don't swallow the other pilot's ballot. */
    if (field_action(local->plan.kind) || field_action(peer->plan.kind)
        || campaign->action == CAMPAIGN_RETRY || campaign->action == CAMPAIGN_RESTART
        || campaign->action == CAMPAIGN_RETURN)
        return false;
    if (!local->dialog && !peer->dialog && !local->veto && !peer->veto)
        return false;
    /* The callback may have delivered a fresh native response since
       observe_story. A decline of a missing prompt is not a veto of
       a newly visible, different question. */
    unsigned action = campaign->action;
    if (pressed) {
        StoryDecision current = story_decision(campaign);
        if (!story_same_decision(pressed, &current)) {
            trace(campaign, "panel.changed", pressed->kind, current.kind, action);
            note(campaign, "The decision changed. Check AC6's prompt first.");
            action = 0;
        }
    }
    bool missing = !local->dialog || !peer->dialog || local->dialog == PROMPT_REQUEST
                   || peer->dialog == PROMPT_REQUEST;
    if (action == CAMPAIGN_DECLINE && !local->veto && !local->agreed && !peer->agreed
        && (missing || (local->answer && peer->answer && local->answer != peer->answer))) {
        local->veto = 1;
        story.urgent = true;
        trace(campaign, "story.choice-veto", local->live, choice_phase(local), choice_phase(peer));
    }
    if (local->veto || peer->veto) {
        story.issue = ISSUE_CHOICE_VETO;
        say("Choice declined. Retry together. Tandem will not pick an answer.");
        return true;
    }
    /* Don't confuse a late pilot or someone reading the actual prompt
       with a missing prompt. Never guess an answer to clear a timeout. */
    bool taken = local->dialog == PROMPT_TAKEN && peer->dialog == PROMPT_TAKEN;
    if ((missing || (local->released && !taken)) && !local->film && !peer->film
        && !reel_busy(&local->reel) && !reel_busy(&peer->reel) && !local->pause && !peer->pause) {
        if (!inputs->choice_at)
            inputs->choice_at = campaign->now;
        if (!recent(campaign->now, inputs->choice_at, 12000)) {
            story.issue = missing ? ISSUE_CHOICE_MISSING : ISSUE_CHOICE_WAIT;
            const char *text =
                missing ? "Missing a choice prompt? Retry together, or wait for AC6."
                        : "Choice not confirmed by both games. If stuck, retry together.";
            if (!inputs->choice_warned) {
                trace(campaign, "story.choice-gap", local->live, choice_phase(local),
                      choice_phase(peer));
                note(campaign, text);
                inputs->choice_warned = true;
            }
            say("%s", text);
        }
    } else {
        inputs->choice_at = 0;
        inputs->choice_warned = false;
    }
    if (local->released)
        return false;
    if (!local->answer) {
        if (local->dialog == PROMPT_REQUEST)
            say("Waiting for AC6 to display your decision.");
        else if (!local->dialog)
            say("Your wingmate has a decision. Wait for AC6's prompt on this screen.");
        else if (peer->answer)
            say("Your wingmate has chosen. Answer AC6's prompt on this screen.");
        return false;
    }
    if (!peer->answer) {
        say(peer->dialog == PROMPT_OPEN
                ? "Waiting for your wingmate to choose in AC6."
                : "Waiting for AC6 to show your wingmate the same decision.");
        return true;
    }
    if (local->answer != peer->answer) {
        if (!campaign->host && story.input.conflict == peer->answer && action == CAMPAIGN_CONFIRM) {
            /* The number was displayed in the previous tick. Only a
               fresh local affirmative press can replace a local vote. */
            local->answer = peer->answer;
            trace(campaign, "story.revote", local->live, local->answer, 0);
            story.urgent = true;
        } else {
            story.input.conflict = peer->answer;
            if (campaign->host)
                say("Different choices. Waiting on option %u. Decline to retry instead.",
                    local->answer);
            else
                say("Different choices. Accept the host's option %u or decline.", peer->answer);
            return true;
        }
    }
    if (local->agreed != local->answer) {
        local->agreed = local->answer;
        story.urgent = true;
    }
    if (peer->agreed == local->agreed) {
        local->released = local->agreed;
        atomic_store(&bridge.release, (token << 2) | local->released);
        trace(campaign, "story.agree", local->live, local->released, 0);
        story.urgent = true;
    } else
        say("Both chose option %u. Synchronizing...", local->answer);
    return true;
}
