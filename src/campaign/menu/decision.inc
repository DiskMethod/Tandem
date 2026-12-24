#ifndef TANDEM_STORY_DECISION_H
#define TANDEM_STORY_DECISION_H

/* Describe one actual local question. Never infer authority from a
   localized sentence or transfer the last click to a later question.
   Slots, titles, timers and connection metrics are not identities. */
StoryDecision story_decision(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const Ballot *ballot = &local->plan;
    if (!campaign || story.exit.active || !peer_fresh(campaign) || story_wait_ticket())
        return (StoryDecision){0};
    if (story_personal(campaign->mission)
        || (!local->live && story_personal(campaign->peer_mission)))
        return (StoryDecision){0};
    StoryDecision decision = {.room = campaign->room,
                              .local = campaign->epoch,
                              .peer = campaign->peer_epoch,
                              .mission = local->live,
                              .mode = local->mode};
    bool current = same_attempt(campaign);
    bool active_vote =
        ballot->kind && ballot->stage >= PLAN_PROPOSED && ballot->stage < PLAN_RELEASED;
    if (active_vote) {
        decision.ticket = ballot->ticket;
        decision.mission = ballot->id;
        decision.mode = ballot->mode;
        decision.marker = ballot->marker;
        decision.actions = ASK_NO;
        if (ballot->kind == PLAN_SORTIE) {
            if (local->film)
                return (StoryDecision){0};
            decision.kind = ASK_SORTIE;
            decision.highlight = local->highlight;
            decision.detail = local->menu_mode;
            /* A different native row is not an implied replacement
               selection. A direct local click may still start a new vote. */
            bool same = story.manual_launched
                            ? local->pending == ballot->id
                            : local->highlight == ballot->id && ballot->mode == local->menu_mode
                                  && (local->menu_mask & bit_for(ballot->id));
            if (ballot->protection == SAVE_ASK && backup_reviewing(campaign)) {
                decision.ticket = story.review.prompt;
                decision.option = CARD_NO_BACKUP;
                decision.actions |= ASK_YES;
            } else if (ballot->vote == VOTE_YES)
                decision.actions |= ASK_RECORDED;
            else if ((same && story.selected_arm)
                     || (local_choice_live(campaign) && story.choice.id == ballot->id
                         && story.choice.mode == ballot->mode))
                decision.actions |= ASK_SELECTED;
            else if (same)
                decision.actions |= ASK_YES;
        } else {
            if (!current || !local->focus || local->film || ballot->id != local->live
                || story.attempt != campaign->epoch || story.attempt_peer != campaign->peer_epoch)
                return (StoryDecision){0};
            decision.kind = ballot->kind == PLAN_RETRY && ballot->marker ? ASK_RETRY : ASK_RESTART;
            decision.detail = ballot->kind; /* explicit restart and no checkpoint are distinct */
            decision.cell = ballot->kind == PLAN_RETRY ? local->cp_cell : 0;
            if (ballot->kind == PLAN_RETRY
                && (!common_checkpoint() || ballot->marker != local->marker
                    || local->cp_cell != story.attempt_cell))
                return (StoryDecision){0};
            if (ballot->vote == VOTE_YES)
                decision.actions |= ASK_RECORDED;
            else
                decision.actions |= ASK_YES;
        }
        return decision;
    }
    if (story.post && !local->focus && !local->film && local->consent == (uint16_t)story.post
        && order_key(&local->order) == story.post && local->order.stage < ORDER_COMMIT) {
        decision.kind = ASK_PREP;
        decision.ticket = story.post;
        decision.mission = local->consent;
        decision.mode = story.consent_mode;
        decision.actions = ASK_NO;
        return decision;
    }
    if (!ballot->kind && !story.post && !local->film && local->menu_mode
        && contract(local->highlight)) {
        if (!campaign->host) {
            if (!local_choice_live(campaign))
                return (StoryDecision){0};
            decision.kind = ASK_LIST;
            decision.ticket = story.choice.visit;
            decision.mode = story.choice.mode;
            decision.mission = story.choice.id;
            decision.actions = ASK_NO | ASK_SELECTED;
            return decision;
        }
        decision.kind = ASK_LIST;
        decision.ticket = story.menu_arm;
        decision.highlight = decision.mission = local->highlight;
        decision.mode = local->menu_mode;
        if (decision.ticket && (local->menu_mask & bit_for(decision.mission)))
            decision.actions = ASK_YES;
        return decision;
    }
    if (local->skip && peer->skip != local->clip && local->clip && local->scene == peer->scene
        && local->skip == peer->clip) {
        decision.kind = ASK_SKIP;
        decision.ticket = ((uint64_t)local->clip << 32) | peer->clip;
        decision.cell = local->scene;
        decision.actions = ASK_NO;
        return decision;
    }
    if (!current || !local->focus || !peer->focus || local->film || peer->film
        || field_action(ballot->kind) || field_action(peer->plan.kind))
        return (StoryDecision){0};
    if (branch(local->live, campaign->host ? local->mode : peer->mode)
        && (local->route_veto || peer->route_veto || local->consent != local->live
            || peer->consent != peer->live)) {
        decision.kind = ASK_ROUTE;
        decision.ticket = local->duo.ticket;
        decision.actions = local->route_veto
                               ? ASK_YES
                               : ASK_NO | (local->consent == local->live ? ASK_RECORDED : ASK_YES);
        return decision;
    }
    if ((local->dialog || peer->dialog) && !local->veto && !peer->veto && !local->agreed
        && !peer->agreed && !local->released && story.input.token) {
        bool missing = !local->dialog || !peer->dialog || local->dialog == PROMPT_REQUEST
                       || peer->dialog == PROMPT_REQUEST;
        bool conflict = local->answer && peer->answer && local->answer != peer->answer;
        if (!missing && !conflict)
            return (StoryDecision){0};
        decision.kind = missing ? ASK_MISSING : ASK_CHOICE;
        decision.ticket = story.input.token;
        decision.option = campaign->host ? local->answer : peer->answer;
        decision.detail = (uint16_t)((local->dialog << 12) | (peer->dialog << 8)
                                     | (local->answer << 4) | peer->answer);
        decision.actions = ASK_NO;
        if (!missing && !campaign->host && story.input.conflict == peer->answer)
            decision.actions |= ASK_YES;
        return decision;
    }
    return (StoryDecision){0};
}
#endif
