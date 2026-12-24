#ifndef TANDEM_SUGGESTION_TICK_H
#define TANDEM_SUGGESTION_TICK_H

/* This message is only a notification. The guest's own LocalChoice
   holds the press even if this packet or its reply is delayed. */
static bool nomination_open(const Ballot *ballot) {
    return !ballot->kind
           || (ballot->kind == PLAN_SORTIE
               && (ballot->stage == PLAN_PROPOSED || ballot->stage == PLAN_READY));
}

static bool suggestion_pair(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return campaign && campaign->mission == AC6_GARAGE_MISSION
           && campaign->peer_mission == AC6_GARAGE_MISSION
           && (!campaign->library
               || (campaign->crew_present && !point_empty(campaign->campaign_id)))
           && campaign->linked && campaign->room && campaign->epoch && campaign->peer_epoch
           && !story.post && nomination_open(&local->plan) && nomination_open(&peer->plan)
           && !local->focus && !peer->focus && !local->pending && !peer->pending && !local->live
           && !peer->live && !local->film && !peer->film && !story.me.retry && !story.peer.retry
           && local->epoch == campaign->epoch && peer->epoch == campaign->peer_epoch
           && local->saw_epoch == campaign->peer_epoch && peer->saw_epoch == campaign->epoch
           && peer_fresh(campaign) && matching_books(local, peer) && !waiting_result()
           && !story_check_motion();
}

static bool suggestion_eligible(const NominationWire *message) {
    const StoryFrame *local = &story.me;
    uint64_t bit = bit_for(message->id);
    return bit && message->cycle == local->cycle && message->chapter == local->chapter
           && message->locked == local->locked && message->available == local->available
           && message->cleared == local->cleared
           && ((message->mode == MODE_STORY && (local->available & bit))
               || (message->mode == MODE_REPLAY && (local->cleared & bit)));
}

static void suggestion_clear(Nomination *suggestion) {
    uint32_t floor = suggestion->newest;
    *suggestion = (Nomination){.newest = floor};
}

static void suggestion_choose(const Campaign *campaign, uint16_t id, uint8_t mode) {
    const StoryFrame *local = &story.me;
    if (!suggestion_pair(campaign) || campaign->host || !(local->menu_mask & bit_for(id)))
        return;
    Nomination *suggestion = &story.suggestion;
    if (suggestion->message.id == id && suggestion->message.mode == mode
        && suggestion->message.visit == story.menu_arm && suggestion->list == local->menu_mask)
        return;
    NominationWire message = {.room = campaign->room,
                              .from = campaign->epoch,
                              .to = campaign->peer_epoch,
                              .id = id,
                              .mode = mode,
                              .visit = story.menu_arm,
                              .cleared = local->cleared,
                              .locked = local->locked,
                              .available = local->available,
                              .cycle = local->cycle,
                              .chapter = local->chapter,
                              .seq = serial()};
    if (!suggestion_eligible(&message))
        return;
    *suggestion =
        (Nomination){.message = message, .created = campaign->now, .list = local->menu_mask};
    trace(campaign, "sortie.suggest", id, mode, message.seq);
}

static bool suggestion_receive(const Campaign *campaign, const void *data, size_t size) {
    if (!campaign || !data || size != sizeof(NominationWire))
        return false;
    NominationWire message;
    memcpy(&message, data, sizeof message);
    if (!message.seq || !message.visit || message.reply > 1 || message.reply != !campaign->host
        || (message.mode != MODE_STORY && message.mode != MODE_REPLAY)
        || (message.visit & 255) != message.mode || (message.id && !contract(message.id)))
        return false;
    if (message.room != campaign->room || message.from != campaign->peer_epoch
        || message.to != campaign->epoch)
        return true;
    Nomination *suggestion = &story.suggestion;
    if (message.reply) {
        NominationWire expected = suggestion->message;
        expected.reply = 1;
        expected.from = campaign->peer_epoch;
        expected.to = campaign->epoch;
        if (message.id && !memcmp(&expected, &message, sizeof message))
            suggestion->ack = true;
        return true;
    }
    if (suggestion->newest && (int32_t)(message.seq - suggestion->newest) <= 0) {
        if (suggestion->message.id && !memcmp(&suggestion->message, &message, sizeof message))
            suggestion->reply = true;
        return true;
    }
    if (!message.id) {
        *suggestion = (Nomination){.newest = message.seq};
        return true;
    }
    if (!suggestion_pair(campaign) || !suggestion_eligible(&message))
        return true;
    *suggestion = (Nomination){
        .message = message, .created = campaign->now, .newest = message.seq, .reply = true};
    trace(campaign, "sortie.suggested", message.id, message.mode, message.seq);
    return true;
}

static void suggestion_tick(const Campaign *campaign, bool fresh) {
    Nomination *suggestion = &story.suggestion;
    NominationWire *message = &suggestion->message;
    if (fresh && !campaign->host && !message->seq && local_choice_live(campaign)
        && !story.choice.ticket
        && (story.peer.plan.id != story.choice.id || story.peer.plan.mode != story.choice.mode)
        && campaign->mission_view && story.menu_at == campaign->now)
        suggestion_choose(campaign, story.choice.id, story.choice.mode);
    if (!message->seq)
        return;
    if (!fresh || !suggestion_pair(campaign) || !campaign->send || message->room != campaign->room
        || message->from != (campaign->host ? campaign->peer_epoch : campaign->epoch)
        || message->to != (campaign->host ? campaign->epoch : campaign->peer_epoch)) {
        suggestion_clear(suggestion);
        return;
    }
    const StoryFrame *local = &story.me;
    bool here = story.menu_arm && local->menu_mode == message->mode
                && (local->menu_mask & bit_for(message->id));
    if (!campaign->host
        && (!local_choice_live(campaign) || story.choice.id != message->id
            || story.menu_arm != message->visit || suggestion->list != story.menu.mask
            || !suggestion_eligible(message))) {
        if (!suggestion->withdraw) {
            suggestion->withdraw = true;
            message->id = 0;
            message->seq = serial();
            suggestion->tx = 0;
            suggestion->ack = false;
        }
    }
    if (campaign->host) {
        if (!suggestion_eligible(message)) {
            suggestion_clear(suggestion);
            return;
        }
        if (here && suggestion->host_visit != story.menu_arm) {
            suggestion->host_visit = story.menu_arm;
            suggestion->shown = 0;
            suggestion->list = local->menu_mask;
        }
        if (suggestion->reply) {
            NominationWire answer = *message;
            answer.reply = 1;
            answer.from = campaign->epoch;
            answer.to = campaign->peer_epoch;
            if (campaign->send(NOMINATE, &answer, sizeof answer, true))
                suggestion->reply = false;
        }
    } else if (!suggestion->ack && !recent(campaign->now, suggestion->tx, 800)) {
        if (campaign->send(NOMINATE, message, sizeof *message, true)) {
            if (suggestion->withdraw) {
                suggestion_clear(suggestion);
                return;
            }
            suggestion->tx = campaign->now;
        }
    }
    if (suggestion->withdraw || !message->id || story.offer.stage > CARD_PROPOSED
        || story.offer.save
        || (!here
            && (!campaign->host || local->menu_mode
                || (!hangar_ready() && !story_can_recap(campaign)))))
        return;
    if (local->plan.kind && local->plan.id == message->id && local->plan.mode == message->mode)
        return;
    if (!suggestion->shown
        || (!suggestion->title[0] && !recent(campaign->now, suggestion->shown, 600))) {
        suggestion->shown = campaign->now;
        if (!mission_title(campaign->read, campaign->image, message->id, suggestion->title))
            suggestion->title[0] = 0;
    }
    char *line = story.offer.suggestion;
    size_t limit = sizeof story.offer.suggestion;
    if (campaign->host) {
        const char *where = message->mode == MODE_REPLAY ? "Replay Mission" : "Missions";
        if (suggestion->title[0]) {
            if (here)
                snprintf(line, limit, "Wingman suggests: %s. Select to agree.", suggestion->title);
            else
                snprintf(line, limit, "Wingman suggests: %s. Open %s in Sortie.", suggestion->title,
                         where);
        } else if (here && contract(message->id)) {
            unsigned row = 1u + story.menu.index[contract(message->id) - contracts];
            snprintf(line, limit, "Wingman suggests row %u on your list. Select it to agree.", row);
        } else if (!here)
            snprintf(line, limit, "Wingman chose a mission. Open %s in Sortie.", where);
    } else if (local->plan.kind && local->plan.mode == message->mode) {
        snprintf(line, limit, "Different choices. Host: %s. Select to agree.", story.offer.name);
    }
}
#endif
