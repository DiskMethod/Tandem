#ifndef TANDEM_STORY_RETIRE_H
#define TANDEM_STORY_RETIRE_H

/* End the *attempt*, not the friendship. Never infer an intentional
   quit from absence, a title/garage load, a loss, or a network goodbye.
   In-flight receipts are repeated in the unused presentation owner;
   they cannot mint authority for a new world or a later retry. */
static bool retire_evidence(const RetireTrack *x, const StoryFrame *frame) {
    return x->token && !x->solo && hall_retiring(&frame->hall) && frame->hall.host == x->pair.host
           && frame->hall.wing == x->pair.wing && frame->hall.ticket == x->pair.ticket
           && frame->hall.id == x->pair.id && frame->hall.mode == x->pair.mode;
}

enum { EXIT_RESULTS = ESD_CLEAR | ESD_RESULTS | ESD_OTHER | ESD_FOLLOW | ESD_CYCLE };

static bool retiring_result(const RetireTrack *x) {
    const StoryFrame *local = &story.me;
    uint64_t raw = atomic_load(&bridge.outcome);
    bool changed = story.outcome.token && (raw >> 8) == story.outcome.token && (raw & EXIT_RESULTS);
    return changed || local->handoff || local->due
           || (local->outcome.id == x->pair.id && (local->outcome.edges & EXIT_RESULTS))
           || (x->pair.mode == MODE_STORY && local->credit == x->pair.id);
}

static void retire_clear(void) {
    retire_disarm();
    if (hall_retiring(&story.me.hall)) {
        story.me.hall = (HallWire){0};
        story.urgent = true;
    }
    story.exit = (RetireTrack){0};
}

static bool retire_current(const Campaign *campaign, const RetireTrack *x) {
    return campaign->epoch == x->local && campaign->mission == x->pair.id && campaign->state
           && campaign->state->mission == campaign->mission
           && campaign->state->gate == GATE_INACTIVE && campaign->state->replay >= 0
           && campaign->state->replay + 1 == x->pair.mode;
}

static void retire_begin(const Campaign *campaign, RetireTrack *x, bool native, bool remote) {
    StoryFrame *local = &story.me;
    x->active = true;
    x->started = campaign->now;
    trace(campaign, "exit.begin", x->pair.id, native ? 1 : remote ? 2 : 3, x->leave);
    if (local->plan.kind)
        forget_plan();
    local->retry = local->defeat = local->launch = 0;
    local->order = (OrderWire){0};
    story.post = 0;
    order_cancel();
    atomic_store(&bridge.prepared, 0);
    atomic_store(&bridge.prompt, 0);
    atomic_store(&bridge.armed, 0);
    atomic_store(&bridge.garage, 0);
    atomic_store(&bridge.pressed, 0);
    speech_drop();
    cancel_controls(campaign);
    reset_inputs();
    cinema_clear();
    reel_assign(campaign, (HallWire){0});
    story.result = local->hall = (HallWire){0};
    story.offer = (StoryOffer){0};
    story.urgent = true;
}

bool story_unpair(void) {
    return story.exit.unpair;
}

bool story_retire_pending(void) {
    return atomic_load(&control.request) != 0;
}

unsigned story_exit_state(const Campaign *campaign) {
    if (!campaign || !contract(campaign->mission) || !campaign->world || !campaign->state
        || campaign->state->gate != GATE_INACTIVE)
        return EXIT_NONE;
    const RetireTrack *x = &story.exit;
    if (x->active && x->local == campaign->epoch) {
        if (x->failed || !recent(campaign->now, x->started, 5000))
            return EXIT_STALLED;
        return x->issued || x->accepted ? EXIT_ISSUED : EXIT_WAIT;
    }
    if (!campaign->linked || !campaign->room)
        return EXIT_GAP;
    const DuoDeparture *departure = &story.departure;
    if (departure->hold && story.me.duo.state == DUO_RECOVER && !departure->anchor.ticket
        && (!peer_fresh(campaign) || !story.peer.live))
        return EXIT_GAP;
    if (!departure->anchor.ticket || departure->local != campaign->epoch)
        return EXIT_NONE;
    if (!peer_fresh(campaign) || duo_silence(departure, campaign->now) >= DUO_HICCUP)
        return EXIT_GAP;
    /* An empty map during a witnessed reload is not a network outage.
       The independent departure hold still prevents solo progression. */
    if (!story.peer.live && departure->hold && !between_worlds(&story.peer)
        && !retry_predecessor(&story.peer, &story.me))
        return EXIT_GAP;
    return EXIT_NONE;
}

/* Called after observing both the local world and the journal, before
   handling movies, departure ballots, shared pause or other actions.
   A confirmed original callback may arrive *between* game samples and
   outlive the entire actor. Its generation is captured in advance. */
static bool retire_tick(const Campaign *campaign, bool fresh) {
    RetireTrack *x = &story.exit;
    StoryFrame *m = &story.me, *peer = &story.peer;
    DuoDeparture *departure = &story.departure;
    bool button = campaign_turn_back(campaign->action);
    bool local = campaign->state && campaign->state->gate == GATE_INACTIVE;
    bool here = local && campaign->world && campaign->epoch && contract(campaign->mission)
                && campaign->mission == campaign->state->mission
                && (campaign->state->replay == 0 || campaign->state->replay == 1);
    bool native = x->token && x->token == atomic_load(&control.retired);
    if (x->token
        && ((contract(campaign->mission)
             && (x->local != campaign->epoch || campaign->mission != x->pair.id))
            || (here && !retire_current(campaign, x)) || story_personal(campaign->mission) ||
            /* A newly interactive garage is NOT a veto of an already
               accepted withdrawal. The pilot may open Missions before a
               delayed peer has seen the first receipt. Still veto an
               unissued command during selection in the originating world. */
            (campaign->state && campaign->state->gate > GATE_INACTIVE && !x->accepted && !native)
            || (!x->accepted && !native && (!contract(campaign->mission) || retiring_result(x))))) {
        retire_clear();
        native = false;
    }
    if (!x->token && here) {
        const DuoArrival *arrival = &departure->anchor;
        bool admitted =
            arrival->ticket && (campaign->host ? arrival->host : arrival->wing) == campaign->epoch
            && departure->mission == campaign->mission && departure->local == campaign->epoch
            && !departure->exited && departure->mode == campaign->state->replay + 1
            && m->duo.ticket == arrival->ticket;
        /* Explicit local withdrawal is still possible in a detached
           game. There is no pair proof to send or accept in that case. */
        if (admitted || button) {
            x->pair = (HallWire){arrival->host,
                                 arrival->wing,
                                 arrival->ticket,
                                 (uint16_t)campaign->mission,
                                 (uint8_t)(campaign->state->replay + 1),
                                 HALL_RETIRE,
                                 0};
            x->local = campaign->epoch;
            x->solo = !admitted;
            x->token = ((uint64_t)serial() << 32) | (uint32_t)campaign->epoch;
        }
    }
    if (!x->token) {
        if (button)
            note(campaign, "The mission changed. Review the current AC6 menu.");
        return false;
    }
    if (!x->accepted && !native && !x->active
        && (retiring_result(x) || m->pending || departure->pending)) {
        retire_clear();
        if (button)
            note(campaign, "AC6 is already changing missions. Wait for the transition.");
        return false;
    }
    if (here && !x->accepted) {
        atomic_store(&control.retire_until, callback_now() + 1150);
        atomic_store(&control.retire, x->token);
    }
    /* The peer can already have transitioned to the garage. Require
       this exact attempt on both sides, not equality of the two new
       map fields. A new live copy, stale room or vote never qualifies. */
    bool remote =
        fresh && peer->epoch == campaign->peer_epoch && retire_evidence(x, peer)
        && (!peer->live || campaign->peer_epoch == (campaign->host ? x->pair.wing : x->pair.host))
        && !(peer->outcome.edges & EXIT_RESULTS) && !peer->due && !peer->handoff;
    if (button && !x->active && !native && !remote
        && (!here || movie_active(campaign) || !can_return(campaign))) {
        note(campaign, "AC6 cannot quit this mission right now. Use the normal game menu.");
        if (x->solo)
            retire_clear();
        return false;
    }
    if (campaign->action == CAMPAIGN_DISBAND || (remote && peer->hall.source == HALL_UNPAIR))
        x->leave = true;
    if (!x->active && (native || remote || button))
        retire_begin(campaign, x, native, remote);
    if (!x->active)
        return false;
    if (native && !x->accepted) {
        x->accepted = true;
        x->failed = false;
        trace(campaign, "exit.accept", x->pair.id, 1, x->local);
    }
    if (x->accepted) {
        retire_disarm();
        if (!x->solo) {
            x->pair.source = x->leave ? HALL_UNPAIR : HALL_RETIRE;
            if (!hall_equal(&x->pair, &m->hall)) {
                m->hall = x->pair;
                story.urgent = true;
            }
        }
    } else if (!x->issued && here && !retiring_result(x)) {
        atomic_store(&control.request, x->token);
    }
    /* Only the positive garage observation ends a successful return.
       A communication gap never starts the return process. Dropping
       the session after arrival requires a separate explicit leave. */
    bool home = campaign->mission == AC6_GARAGE_MISSION && !m->live && !m->pending;
    if (x->accepted && home) {
        if (!x->arrived) {
            x->arrived = campaign->now;
            trace(campaign, "exit.home", x->pair.id, x->leave, x->solo);
        }
        bool landed = fresh && !peer->live && !peer->pending && peer->epoch == campaign->peer_epoch
                      && (campaign->peer_mission == AC6_GARAGE_MISSION || interactive_garage(peer));
        if (x->solo || !campaign->linked || (landed && !recent(campaign->now, x->arrived, 1300))) {
            bool leave = x->leave;
            trace(campaign, "exit.done", x->pair.id, landed, leave);
            retire_clear();
            story.exit.unpair = leave;
            return false;
        }
    }
    story.status[0] = 0;
    story.quiet = false;
    if (home)
        say("In the garage. Waiting for your wingmate to return.");
    else if (x->failed || !recent(campaign->now, x->started, 5000))
        say("Waiting for AC6. Close any open prompt or use AC6's own Quit Mission.");
    else if (x->reason == 2)
        say("Waiting for AC6 to finish saving.");
    else if (x->reason == 1)
        say("Close the open AC6 dialog to return to the garage.");
    else
        say(x->leave ? "Returning to the garage and leaving the session..."
                     : "Returning to the garage...");
    return true;
}

static bool retire_menu_clear(const Campaign *campaign, uintptr_t root) {
    TandemRead read = campaign->read;
    uintptr_t manager;
    if (!GET(campaign->image, STORY_DIALOG, manager) || !story_ptr(read, manager, 0x18, root)
        || !story_ptr(read, root, 8, manager))
        return false;
    if (menu_empty(read, manager, root))
        return true;
    return owned.root == root && (owned.owned || owned.barrier || owned.manual)
           && pause_uncovered(read, campaign->image, manager, root, &owned);
}

/* This is the sole new point of local invocation. Only the verified
   menu owner may enter under the runtime lock. Recheck the exact live
   pilot and two read-only destination observations. Never acknowledge
   another dialog, write a profile, or retry a destructive call. */
void story_retire_menu(const Campaign *campaign, uintptr_t root) {
    RetireTrack *x = &story.exit;
    if (!x->active || x->issued || x->accepted || !x->token || !campaign->engine
        || !atomic_load(&installed) || campaign->now < x->next || !retire_current(campaign, x)
        || !campaign->world || x->token != atomic_load(&control.request)
        || x->token != atomic_load(&control.retire) || x->token == atomic_load(&control.retired)
        || callback_now() >= atomic_load(&control.retire_until) || retiring_result(x))
        return;
    RetryTarget first, last;
    unsigned reason = !retire_menu_clear(campaign, root)                           ? 1
                      : writer_state(campaign) != WRITER_IDLE                      ? 2
                      : !retire_target(campaign, x->pair.id, x->pair.mode, &first) ? 3
                      : !retire_target(campaign, x->pair.id, x->pair.mode, &last)
                              || !same_retry_target(&first, &last)
                              || !retire_menu_clear(campaign, root)
                              || writer_state(campaign) != WRITER_IDLE || retiring_result(x)
                          ? 4
                          : 0;
    if (reason != x->reason) {
        x->reason = (uint8_t)reason;
        trace(campaign, "exit.block", x->pair.id, reason, x->local);
    }
    if (reason) {
        x->next = campaign->now + 200;
        return;
    }
    if (x->token != atomic_exchange(&control.request, 0))
        return;
    x->issued = true;
    bool ok = retire_here(campaign->image);
    unsigned queued = retry_queue(campaign, &last, AC6_GARAGE_MISSION);
    x->accepted = ok && queued != 2;
    x->failed = !x->accepted;
    trace(campaign, "exit.queue", x->pair.id, ok, queued);
    if (x->accepted) {
        trace(campaign, "exit.accept", x->pair.id, 2, x->local);
        story.urgent = true;
    }
}
#endif
