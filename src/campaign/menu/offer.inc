#ifndef TANDEM_STORY_OFFER_H
#define TANDEM_STORY_OFFER_H

/* Publish the precise invitation a direct AC6 click can answer. This
   is not consent. Only the game's real row builder can consume it.
   An expired display flag alone cannot mint a new invitation. */
static void offer_input(const Campaign *campaign, bool fresh) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const Ballot *ballot = &local->plan, *peer_ballot = &peer->plan;
    if (!fresh || campaign->host || !story.menu_arm || !campaign->linked || !campaign->room
        || ballot->kind != PLAN_SORTIE || ballot->stage != PLAN_PROPOSED
        || ballot->vote != VOTE_PENDING || !same_plan(ballot, peer_ballot)
        || (peer_ballot->stage != PLAN_PROPOSED && peer_ballot->stage != PLAN_READY)
        || campaign->epoch != story.attempt || campaign->peer_epoch != story.attempt_peer
        || local->live || peer->live || local->film || local->pending || story.post
        || story.menu.mode != ballot->mode || !(story.menu.mask & bit_for(ballot->id))
        || branch(ballot->id, ballot->mode) || cross_route(ballot) || waiting_result()
        || pending_other(ballot)) {
        atomic_store(&bridge.invitation, 0);
        return;
    }
    uint64_t key = ((uint64_t)ballot->ticket << 24) | ((uint32_t)ballot->mode << 16) | ballot->id;
    if (campaign->mission_view && local->menu_mode == ballot->mode
        && story.menu_at == campaign->now) {
        story.invitation_journal = (Journal){.available = local->available,
                                             .cleared = local->cleared,
                                             .locked = local->locked,
                                             .chapter = local->chapter,
                                             .cycle = local->cycle};
        atomic_store(&bridge.invitation, key);
    } else if (atomic_load(&bridge.invitation) != key
               || !same_journal(&story.invitation_journal, local))
        atomic_store(&bridge.invitation, 0);
}

/* A highlighted row, a vote to deploy and AC6's launch confirmation
   are separate states. UI data lives only on this machine. */
static void fill_offer(const Campaign *campaign, bool fresh) {
    StoryOffer *card = &story.offer;
    *card = (StoryOffer){0};
    const StoryFrame *local = &story.me, *p = &story.peer;
    const Ballot *ballot = &local->plan, *peer_ballot = &p->plan;
    if (!fresh || local->film || (local->focus && story_approved(campaign))
        || field_action(ballot->kind) || ballot->stage == PLAN_CANCELED || !campaign->room)
        return;
    bool proposal = ballot->kind == PLAN_SORTIE && ballot->stage >= PLAN_PROPOSED
                    && ballot->stage < PLAN_APPLIED;
    bool accepted = story.post && local->consent == (uint16_t)story.post;
    bool list = local->menu_mode && local->highlight;
    if (!proposal && !accepted && !list)
        return;
    bool picked = !proposal && !accepted && list && local_choice_live(campaign);
    uint16_t id = proposal   ? ballot->id
                  : accepted ? local->consent
                  : picked   ? story.choice.id
                             : local->highlight;
    if (!contract(id))
        return;
    TitleCache *cache = &story.title;
    if (cache->id != id || !recent(campaign->now, cache->observed, cache->found ? 5000 : 600)) {
        bool switched = cache->id != id;
        char title[TITLE_BYTES];
        if (mission_title(campaign->read, campaign->image, id, title)) {
            if (switched || !cache->found)
                trace(campaign, "story.title", id, 1, 0);
            memcpy(cache->title, title, sizeof title);
            cache->found = true;
        } else if (switched) {
            trace(campaign, "story.title", id, 0, 0);
            snprintf(cache->title, sizeof cache->title, "%s",
                     contract(id)->alt ? "Alternate mission" : "Campaign mission");
            cache->found = false;
        }
        cache->id = id;
        cache->observed = campaign->now;
    }
    card->mission = id;
    memcpy(card->name, cache->title, sizeof card->name);
    const char *mine, *peer;
    if (proposal) {
        card->stage = CARD_PROPOSED;
        card->in_list = story.menu_arm && story.menu.mode == ballot->mode && !local->pending;
        card->route = row_kind(ballot->id, ballot->mode) == ROW_ALTERNATIVES;
        card->prompt = story.review.prompt;
        card->cancelable = ballot->stage < PLAN_RELEASED;
        card->ticket = ballot->ticket;
        card->replay = ballot->mode == MODE_REPLAY;
        card->ready = ballot->vote == VOTE_YES;
        card->partner_ready = same_plan(ballot, peer_ballot) && peer_ballot->vote == VOTE_YES
                              && peer_ballot->stage != PLAN_CANCELED;
        if (ballot->stage == PLAN_READY && card->partner_ready && ballot->protection)
            card->save = ballot->protection == SAVE_SKIP  ? CARD_SKIP_SENT
                         : ballot->protection == SAVE_ASK ? CARD_NO_BACKUP
                                                          : CARD_SAVING;
        mine = card->ready ? "READY"
               : (story.selected_arm
                  || (local_choice_live(campaign) && story.choice.id == id
                      && story.choice.mode == ballot->mode))
                   ? "SELECTED"
               : !card->in_list ? "IN GARAGE"
                                : "CONFIRM";
        peer = card->partner_ready ? "READY" : !p->menu_mode ? "IN GARAGE" : "CHOOSING";
    } else if (accepted) {
        card->ticket = (uint32_t)(story.post >> 24);
        card->replay = story.consent_mode == MODE_REPLAY;
        card->ready = local->launch == card->ticket;
        card->partner_ready = p->launch == card->ticket && p->consent == id;
        card->cancelable = local->order.stage < ORDER_COMMIT;
        card->stage = card->ready || card->partner_ready ? CARD_LAUNCH : CARD_ACCEPTED;
        mine = card->ready ? "SORTIE" : "PREPARING";
        peer = card->partner_ready ? "SORTIE" : "PREPARING";
    } else {
        card->stage = CARD_LIST;
        card->replay = local->menu_mode == MODE_REPLAY;
        card->cancelable = picked;
        card->in_list = true;
        mine = picked ? "SELECTED" : "BROWSING";
        peer = p->menu_mode ? "BROWSING" : "IN GARAGE";
        if (picked && !campaign->host) {
            if (cache->found)
                snprintf(card->suggestion, sizeof card->suggestion,
                         "Selected: %s. Waiting for host. Back cancels.", card->name);
            else
                snprintf(card->suggestion, sizeof card->suggestion,
                         "Mission selected. Waiting for host. Back cancels.");
        }
    }
    snprintf(card->mine, sizeof card->mine, "%s", mine);
    snprintf(card->peer, sizeof card->peer, "%s", peer);
}

bool story_offer(StoryOffer *out) {
    if (!out || (!story.offer.stage && !story.offer.suggestion[0]) || !story.me.room)
        return false;
    *out = story.offer;
    return true;
}
#endif
