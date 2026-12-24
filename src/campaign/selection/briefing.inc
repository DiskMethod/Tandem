#ifndef TANDEM_STORY_PREPARATION_H
#define TANDEM_STORY_PREPARATION_H

static void order_stage(const Campaign *campaign, unsigned stage) {
    OrderWire *o = &story.me.order;
    if (o->stage == stage)
        return;
    o->stage = (uint8_t)stage;
    story.urgent = true;
    trace(campaign, "story.sortie", o->id, o->ticket, stage);
}

static void order_back(const Campaign *campaign, unsigned reason) {
    StoryFrame *local = &story.me;
    OrderWire *o = &local->order;
    if (!story.post || !o->ticket || o->stage == ORDER_WITHDRAW)
        return;
    /* A local physical Back is already at the parent. A matching peer
       withdrawal (or the explicit F2 cancellation) also owes this pilot
       a return. Timeouts, journal disputes and mere link loss never
       counterfeit a Back. */
    bool return_here = (reason == 2 || reason == 3) && campaign->epoch == story.post_epoch
                       && !story_personal(campaign->mission)
                       && !story_personal(campaign->peer_mission) && story.post == order_key(o)
                       && atomic_load(&bridge.order) == story.post
                       && atomic_load(&bridge.issued) != story.post
                       && atomic_load(&bridge.confirmed) != story.post;
    back_disarm();
    story.back_order = return_here ? story.post : 0;
    story.back_start = campaign->now;
    story.back_reported = false;
    order_cancel();
    order_stage(campaign, ORDER_WITHDRAW);
    trace(campaign, "story.back", o->id, reason, o->ticket);
    if ((story.departure.pending >> 8) == o->ticket
        && (story.departure.pending & 255) == DUO_SORTIE) {
        story.departure.pending = 0;
        story.departure.target = 0;
    }
    if (local->plan.kind == PLAN_SORTIE && local->plan.ticket == o->ticket)
        forget_plan();
    story.post = 0;
    local->launch = local->consent = 0;
    if (local->hall.source) {
        local->hall = (HallWire){0};
        cinema_clear();
    }
    story.returned = reason == 1 || (local->menu_mode && campaign->mission_view);
    story.manual = o->id;
    atomic_store(&bridge.prepared, 0);
    atomic_store(&bridge.prompt, 0);
    atomic_store(&bridge.natural, 0);
    if (reason == 1)
        note(campaign, "Sortie canceled.");
    else {
        const char *where = o->mode == MODE_REPLAY ? "Replay Mission" : "Missions";
        char line[112];
        snprintf(line, sizeof line,
                 return_here   ? "Sortie canceled. Returning to %s."
                 : reason == 6 ? "Campaign record changed. Return to %s and confirm together."
                 : reason == 2 ? "Wingman backed out. Return to %s and choose together."
                               : "Sortie canceled. Return to %s and choose together.",
                 where);
        note(campaign, line);
    }
}

/* Only positive evidence that the pilot came back to the list counts
   as backing out. In particular a hidden preparation view is normal
   while a pilot is in Assembly or AC Data. */
static bool back_at_parent(const Campaign *campaign) {
    unsigned room = story_lobby();
    if (room != LOBBY_UNKNOWN)
        return room == LOBBY_GARAGE || room == LOBBY_SORTIE;
    return campaign->mission == AC6_GARAGE_MISSION && hangar_ready();
}

static bool left_briefing(const Campaign *campaign, uint64_t key) {
    const StoryFrame *local = &story.me;
    if (local->focus || local->film || local->launch || campaign->epoch != story.post_epoch)
        return false;
    bool returned = local->menu_mode && campaign->mission_view
                    && ((!recent(campaign->now, story.accepted_at, 750)
                         && story.menu_arm != story.accepted_menu)
                        || atomic_load(&bridge.prepare_view) == key);
    bool garage = !recent(campaign->now, story.accepted_at, 1100) && back_at_parent(campaign);
    bool refused = local->menu_mode && campaign->mission_view && !local->pending
                   && !recent(campaign->now, story.accepted_at, 3800);
    return returned || garage || refused;
}

static void return_to_list(const Campaign *campaign, OrderWire *o, uint64_t now) {
    StoryFrame *local = &story.me;
    bool waiting = o->stage == ORDER_WITHDRAW;
    uint64_t key = story.back_order;
    if (waiting
        && ((local->menu_mode && campaign->mission_view)
            || (!recent(campaign->now, story.accepted_at, 1100) && back_at_parent(campaign))))
        story.returned = true;
    if (key && key == atomic_load(&bridge.back_outcome) && !story.back_reported) {
        trace(campaign, "story.unwind", o->id, 2, o->ticket);
        story.back_reported = true;
    }
    if (!key || !waiting || key != order_key(o) || story.returned
        || campaign->epoch != story.post_epoch || !campaign->linked || !campaign->room
        || local->live || local->focus || story_personal(campaign->mission)
        || atomic_load(&bridge.order) != key || atomic_load(&bridge.issued) == key
        || atomic_load(&bridge.confirmed) == key || (local->pending && local->pending != o->id)) {
        if (key && story.returned)
            trace(campaign, "story.unwind", o->id, 3, o->ticket);
        back_disarm();
        story.back_order = 0;
    } else if (local->film || local->menu_mode
               || (local->plan.kind && local->plan.stage != PLAN_CANCELED)) {
        back_disarm(); /* parent status and child view can overlap */
    } else if (atomic_load(&bridge.back_issued) != key) {
        /* Only a fresh coordinator tick can arm the game callback.
           No synthetic keyboard input, editor closure or prompt response. */
        atomic_store(&bridge.back_until, now + 340);
        atomic_store(&bridge.back_task, key);
    }
    if (waiting && !story.returned && !local->menu_mode && !local->focus && !local->film
        && (!local->plan.kind || local->plan.stage == PLAN_CANCELED)
        && atomic_load(&bridge.prepare_view) == order_key(o)) {
        const char *where = o->mode == MODE_REPLAY ? "Replay Mission" : "Missions";
        if (key && recent(campaign->now, story.back_start, 2400))
            say("Sortie canceled. Returning to %s.", where);
        else
            say("Sortie canceled. Finish any open edits, then go back to %s.", where);
    }
}

static void preparation_tick(const Campaign *campaign) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    OrderWire *o = &local->order;
    uint64_t key = story.post, now = callback_now();
    if (!key) {
        return_to_list(campaign, o, now);
        return;
    }
    uint16_t id = (uint16_t)key;
    uint32_t ticket = (uint32_t)(key >> 24);
    if (id != local->consent || order_key(o) != key
        || (local->live == id && same_attempt(campaign) && peer->focus && local->focus
            && campaign->epoch != story.post_epoch)) {
        story.post = 0;
        local->launch = 0;
        local->order = (OrderWire){0};
        atomic_store(&bridge.order, 0);
        atomic_store(&bridge.permit_order, 0);
        atomic_store(&bridge.prepared, 0);
        atomic_store(&bridge.prompt, 0);
        story.urgent = true;
        return;
    }
    bool same = key == order_key(&peer->order);
    bool queued = atomic_load(&bridge.queued) == key;
    bool issued = atomic_load(&bridge.issued) == key;
    bool launched = atomic_load(&bridge.confirmed) == key
                    || (campaign->epoch != story.post_epoch && local->live == id && local->focus);
    if (!issued && !launched && o->stage <= ORDER_GO) {
        unsigned cancel = 0;
        if (o->stage < ORDER_COMMIT
            && (story_personal(campaign->mission) || story_personal(campaign->peer_mission)))
            cancel = 2;
        else if (atomic_load(&bridge.withdraw) == key)
            cancel = 4;
        else if ((same && peer->order.stage == ORDER_WITHDRAW)
                 || (peer->plan.ticket == ticket && peer->plan.stage == PLAN_CANCELED))
            cancel = 2;
        else if (!queued && left_briefing(campaign, key))
            cancel = 1;
        else if (campaign->action == CAMPAIGN_DECLINE && o->stage < ORDER_COMMIT)
            cancel = 3;
        else if (queued
                 && (!recent(now, atomic_load(&bridge.order_seen), 2500)
                     || (story.requested_at && !recent(campaign->now, story.requested_at, 120000))))
            cancel = 5;
        if (cancel) {
            order_back(campaign, cancel);
            return;
        }
    }
    atomic_store(&bridge.prepared, key);
    atomic_store(&bridge.order_until, now + 1600);
    if (!local->launch && (queued || issued || launched)) {
        story.requested_at = campaign->now;
        local->launch = ticket;
        order_stage(campaign, ORDER_REQUEST);
    }
    if ((issued || launched) && o->stage != ORDER_ISSUED) {
        if (!issued)
            trace(campaign, "story.unqueued", id, ticket, o->stage);
        order_stage(campaign, ORDER_ISSUED);
    }
    if (launched && !story.terminal) {
        story.terminal = true;
        trace(campaign, "story.depart", id, o->mode, ticket);
    }
    /* The two native actions may be minutes apart. Exchange the
       request, evidence of both requests and reciprocal commitment
       before either copy may advance its first queued action. */
    bool partner = same && peer->order.stage >= ORDER_REQUEST && peer->order.stage <= ORDER_ISSUED
                   && peer->launch == ticket && peer->consent == id;
    if (queued && partner && recent(campaign->now, story.rx, 550)
        && duo_silence(&story.departure, campaign->now) < DUO_HICCUP) {
        if (o->stage == ORDER_REQUEST)
            order_stage(campaign, ORDER_BOTH);
        else if (o->stage == ORDER_BOTH
                 && peer->order.stage >= (campaign->host ? ORDER_BOTH : ORDER_COMMIT)) {
            /* A long briefing can outlive the original journal sample.
               Before committing either held action, compare this pilot's
               live record and both reports with the approved contract.
               Do not revoke after release on evidence from a loading PC. */
            Journal current = {0};
            if (!same_journal(&story.sortie_journal, local)
                || !same_journal(&story.sortie_journal, peer) || !read_journal(campaign, &current)
                || !same_journal(&current, local)) {
                if (!story.sortie_blocked)
                    story.sortie_blocked = campaign->now;
                if (!recent(campaign->now, story.sortie_blocked, 2700))
                    order_back(campaign, 6);
                else
                    say("Checking both campaign records before sortie.");
                return;
            }
            story.sortie_blocked = 0;
            order_stage(campaign, ORDER_COMMIT);
        } else if (o->stage == ORDER_COMMIT
                   && peer->order.stage >= (campaign->host ? ORDER_COMMIT : ORDER_GO))
            order_stage(campaign, ORDER_GO);
    }
    if (o->stage == ORDER_GO)
        atomic_store(&bridge.permit_order, key);
    bool ready = !campaign->host && !local->launch && partner && !local->pending && !local->focus
                 && !local->menu_mode && !local->film;
    if (ready) {
        if (atomic_load(&bridge.prompt) != key) {
            atomic_store(&bridge.prompt_after, now + 900);
            atomic_store(&bridge.prompt, key);
        }
        atomic_store(&bridge.can_prompt, now + MENU_MS);
    } else
        atomic_store(&bridge.prompt, 0);
    if (!local->focus && !local->film && !local->menu_mode && !field_action(local->plan.kind)) {
        if (local->launch && !partner)
            say("You chose Sortie. Waiting for your partner.");
        else if (local->launch)
            say("Both pilots confirmed Sortie. Loading together.");
        else if (partner)
            say("Your partner is ready. Choose Sortie when your AC is ready.");
        else if (atomic_load(&bridge.prepare_view) == key
                 && recent(now, atomic_load(&bridge.preparing_at), MENU_MS))
            say("Prepare your AC, then choose Sortie on both screens.");
        else
            say("Mission accepted. Finish the briefing, then choose Sortie on both screens.");
    }
}
#endif
