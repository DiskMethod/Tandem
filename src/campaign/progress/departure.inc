#ifndef TANDEM_STORY_DEPARTURE_H
#define TANDEM_STORY_DEPARTURE_H
#include <math.h>

/* The Steam friendship, the live connection and a launched sortie are
   three different things. The last one needs matching *local* loads. */
static unsigned activity_now(const StoryFrame *local) {
    if (local->film)
        return DUO_FILM;
    if (local->menu_mode)
        return DUO_SELECT;
    if (local->pending)
        return DUO_BRIEFING;
    if (local->focus)
        return DUO_FLIGHT;
    switch (story_lobby()) {
        case LOBBY_GARAGE:
            return DUO_GARAGE;
        case LOBBY_DESIGN:
            return DUO_DESIGN;
        case LOBBY_STORE:
            return DUO_STORE;
        case LOBBY_SORTIE:
            return DUO_SELECT;
        /* Passive menu evidence is enough for activity and the result
           comparison, never for driving navigation or selecting a contract. */
        default:
            if (!local->live) {
                enum HangarPhase phase = hangar_phase();
                if (phase == HANGAR_PRESENT)
                    return DUO_GARAGE;
                if (phase == HANGAR_BETWEEN)
                    return DUO_GARAGE_GAP;
            }
            return local->credit ? DUO_RESULTS : DUO_IDLE;
    }
}

/* Personal inventory, COAM, paint, ranks and loadouts are irrelevant.
   Only compare story progress on admission, never during a normal result
   transition while one writer is naturally ahead of the other. */
static bool same_progress(const StoryFrame *local, const StoryFrame *peer) {
    if (!local->book || !peer->book) {
        if (local->book || peer->book)
            return false;
        const DuoDeparture *departure = &story.departure;
        unsigned kind = local->duo.ticket & 255;
        /* An unopened journal on both screens can survive an opener
           retry. Never extend that exception to a new contract. */
        return TD_INITIAL_CONTRACT && local->live == TD_INITIAL_CONTRACT
               && peer->live == local->live && local->mode == MODE_STORY && peer->mode == MODE_STORY
               && (kind == DUO_INITIAL
                   || (departure->blank && departure->anchor.ticket
                       && (kind == DUO_NATIVE || kind == DUO_RESTART || kind == DUO_CHECKPOINT)));
    }
    return matching_books(local, peer);
}

/* This is neither late join nor an implicit request to restart. The two
   unmodified AC6 menus already did the loading. Prove it was a retry of
   *our* previous sortie using the prior ticket, both prior generations,
   a positive local teardown, mode, journal, and matching fresh spawns. */
static void native_start(const Campaign *campaign, DuoDeparture *departure, StoryFrame *local) {
    if (departure->exited || departure->mission != local->live || departure->mode != local->mode) {
        departure->anchor = (DuoArrival){0};
        departure->blank = false;
    }
    if (!departure->pending && departure->torn && departure->anchor.ticket
        && departure->local != campaign->epoch
        && (campaign->host ? departure->anchor.host : departure->anchor.wing) != campaign->epoch) {
        uint32_t round = (uint32_t)departure->anchor.host;
        duo_expect(departure, departure->local, local->live, round ? round : 1, DUO_NATIVE);
    }
    duo_load(departure, &local->duo, campaign->epoch, local->live, campaign->now);
    departure->mode = local->mode;
}

/* A mission can report a perfectly valid player in the old coordinate
   frame for a few render ticks. Treat a large discontinuity as stale until the position settles.
   Take two settled, cell-relative samples at spawn, not a later location
   that a pilot might reach while walking. */
static void native_position(const Campaign *campaign, StoryFrame *local, DuoDeparture *departure) {
    DuoWire *w = &local->duo;
    if (!departure->check_spawn || departure->spawn.cell)
        return;
    if (local->film && local->cue.phase != CINE_WAIT) {
        /* A local movie can begin between the two measurements, before
           the encounter is controllable. Its duration is not movement
           or a bad spawn. Discard the partial sample; never reopen an
           expired window or overwrite an already observed destination. */
        if (recent(campaign->now, departure->observe_at, 1500)) {
            departure->observe_at = departure->trial_at = 0;
            departure->trial = (DuoArrival){0};
        }
        return;
    }
    if (!local->focus || campaign->epoch != departure->local || !campaign->scene
        || campaign->scene == UINT32_MAX || !campaign->state || !campaign->state->positioned)
        return;
    if (!departure->observe_at)
        departure->observe_at = campaign->now;
    if (recent(campaign->now, departure->observe_at, 85))
        return;
    if (!recent(campaign->now, departure->observe_at, 1500)) {
        departure->check_spawn = false;
        trace(campaign, "duo.unsettled", local->live, campaign->epoch, campaign->scene);
        return;
    }
    DuoArrival arrival = w->arrival;
    arrival.cell = campaign->scene;
    double distance = 0;
    for (unsigned j = 0; j < 3; j++) {
        double x = (double)campaign->state->xyz1000[j] - 1000. * campaign->center[j];
        if (!(fabs(x) <= 100000000.))
            return;
        arrival.point[j] = (int32_t)lround(x);
        double delta = x - departure->trial.point[j];
        distance += delta * delta;
    }
    if (!departure->trial_at || arrival.cell != departure->trial.cell || distance > 6000. * 6000.) {
        departure->trial = arrival;
        departure->trial_at = campaign->now;
        return;
    }
    if (recent(campaign->now, departure->trial_at, 45))
        return;
    departure->spawn = arrival;
    w->arrival = arrival;
    story.urgent = true;
    trace(campaign, "duo.arrival", local->live, campaign->epoch, arrival.cell);
}

/* One engine may have accepted the vote while its partner needed the
   native pause menu. Reconcile only after BOTH show matching teardown
   receipts against the same prior attempt. Never order another reload. */
static void native_catchup(const Campaign *campaign, DuoDeparture *departure, DuoWire *w,
                           const DuoWire *p) {
    unsigned kind = w->ticket & 255;
    if (!duo_vote_load(w->ticket) || (w->state != DUO_LOADING && w->state != DUO_READY)
        || (p->ticket & 255) != DUO_NATIVE || !departure->check_spawn || !departure->native_retry
        || !departure->spawn.cell)
        return;
    /* The two menus have different ballot tickets. Both still have to
       prove a real teardown of the exact same previously admitted pair. */
    DuoArrival prior = departure->spawn;
    prior.ticket = departure->anchor.ticket;
    prior.host = departure->anchor.host;
    prior.wing = departure->anchor.wing;
    uint64_t ticket = duo_native_ticket(departure->anchor.host);
    if (ticket != p->ticket || !duo_spawn_equal(&prior, &p->arrival))
        return;
    departure->other = 0;
    w->state = DUO_LOADING;
    w->ticket = ticket;
    w->arrival = prior;
    story.urgent = true;
    trace(campaign, "duo.catchup", departure->mission, campaign->epoch, kind);
}

/* AC6 can tear down the map, clear the selected ID and publish a new
   generation BEFORE publishing the next mission. Either copy can be
   in that gap. Keep the old pair as evidence, not as permission to fly.
   Only the previous, actually admitted story contract can name a next
   mission. A fresh map ID or a late command by itself cannot arm a load. */
static bool chain_source(const Campaign *campaign, const DuoDeparture *departure, const DuoWire *w,
                         const Contract *prev) {
    return prev && prev->follow && w->state == DUO_FLYING && departure->mode == MODE_STORY
           && departure->settled && !departure->interrupted && !departure->exited
           && !departure->pending && duo_silence(departure, campaign->now) < DUO_GRACE && w->ticket
           && w->ticket == departure->anchor.ticket
           && departure->anchor.host == (campaign->host ? departure->local : departure->other)
           && departure->anchor.wing == (campaign->host ? departure->other : departure->local);
}

static bool chain_wait(const Campaign *campaign, const DuoDeparture *departure,
                       const Contract *prev, const StoryFrame *local, const StoryFrame *peer) {
    if (local->menu_mode
        || (local->pending && local->pending != prev->follow && local->pending != prev->id)
        || (local->live && local->live != prev->id && local->live != prev->follow)
        || (local->mode && local->mode != MODE_STORY))
        return false;
    if (local->pending == prev->follow || local->live == prev->follow)
        return true;
    if (campaign->peer_epoch != departure->other && peer->epoch != campaign->peer_epoch)
        return campaign->peer_mission < 0 || campaign->peer_mission == prev->follow;
    if (peer->menu_mode || (peer->mode && peer->mode != MODE_STORY)
        || (peer->pending && peer->pending != prev->follow && peer->pending != prev->id))
        return false;
    return peer->live == prev->follow || peer->pending == prev->follow
           || (!peer->live && !peer->focus && peer->duo.state == DUO_FLYING
               && peer->duo.ticket == departure->anchor.ticket && campaign->peer_mission < 0);
}

static void departure_tick(const Campaign *campaign, bool fresh) {
    DuoDeparture *departure = &story.departure;
    StoryFrame *local = &story.me, *peer = &story.peer;
    DuoWire *w = &local->duo;
    unsigned previous = w->state;
    bool flying = departure->eligible;
    w->activity = (uint8_t)activity_now(local);
    w->kits = campaign->kits <= 100 ? (uint8_t)campaign->kits : 0;
    bool lobby = local->menu_mode || (!local->focus && story_lobby() != LOBBY_UNKNOWN);
    /* First-flight opening is a privilege of the title, not every
       non-campaign moment when the lobby reader has no menu. Garage
       callbacks can disappear during Assembly or a loading gap. */
    if (lobby || campaign->mission > 0 || local->live)
        story.left_title = true;
    if (!local->live && story.left_title && departure->pending == DUO_INITIAL) {
        departure->pending = 0;
        story.urgent = true;
    }
    if (!local->live && campaign->mission < 0 && !campaign->world && departure->local
        && departure->anchor.ticket && !departure->exited && campaign->epoch == departure->local)
        departure->torn = true;
    if (lobby && !local->focus) {
        if (departure->local)
            departure->exited = true;
        departure->torn = false;
        departure->anchor = (DuoArrival){0};
        w->arrival = (DuoArrival){0};
        w->state = DUO_LOBBY;
        w->ticket = 0;
        departure->interrupted = false;
        if (departure->pending == DUO_INITIAL)
            departure->pending = 0;
    }
    if (!story.left_title && !campaign->world && campaign->peer_mission <= 0 && !departure->local
        && !departure->pending && !lobby && fresh && !local->live && !peer->live && !local->pending
        && !peer->pending && !peer->menu_mode && w->state == DUO_LOBBY
        && peer->duo.state == DUO_LOBBY && departure->confirmed
        && duo_silence(departure, campaign->now) < DUO_HICCUP) {
        duo_expect(departure, campaign->epoch, 0, 0, DUO_INITIAL);
        trace(campaign, "duo.armed", campaign->epoch, 0, 0);
        story.urgent = true;
    }
    w->armed = (uint8_t)(departure->pending == DUO_INITIAL && w->state == DUO_LOBBY);
    const Contract *prev = contract(departure->mission);
    bool forward = chain_source(campaign, departure, w, prev)
                   && chain_wait(campaign, departure, prev, local, peer);
    if (forward && local->focus && local->mode == MODE_STORY && prev->follow == local->live
        && campaign->epoch && campaign->epoch != departure->local) {
        /* AC6 itself issues this successor. Never turn a map match,
           replay or alternate mission into a second sortie. */
        duo_expect(departure, departure->local, prev->follow, prev->id, DUO_CHAIN);
    }
    if (local->focus && local->live && local->mode && campaign->epoch
        && !(forward && prev->follow == local->live && campaign->epoch == departure->local)
        && (campaign->epoch != departure->local || departure->mission != local->live
            || departure->exited)) {
        native_start(campaign, departure, local);
        trace(campaign, "duo.load", local->live, campaign->epoch, w->ticket);
    }
    /* A positive return from AC6's retry request is not a load. If
       nothing actually changes, give the native menus back to both
       pilots. No new request is made and a slow real load can rejoin. */
    if (departure->accepted_at && departure->pending && departure->before == campaign->epoch
        && !departure->torn && local->focus && !local->film
        && !recent(campaign->now, departure->accepted_at, 7800)) {
        trace(campaign, "duo.retry-timeout", local->live, campaign->epoch,
              departure->pending & 255);
        if (local->plan.ticket && local->plan.ticket == departure->pending >> 8)
            forget_plan();
        departure->pending = 0;
        departure->target = 0;
        departure->accepted_at = 0;
        departure->interrupted = true;
        w->state = DUO_RECOVER;
        story.urgent = true;
        note(campaign, "Retry did not load. Choose the same restart from both AC6 menus.");
    }
    native_position(campaign, local, departure);
    bool same = fresh && same_attempt(campaign);
    if (same)
        native_catchup(campaign, departure, w, &peer->duo);
    bool begun = w->state == DUO_FLYING && peer->duo.state == DUO_FLYING;
    bool compatible = begun || same_progress(local, peer);
    /* Pre-play means the local player exists but no frame has been
       shown. The faster copy otherwise waits for the other's movie as
       that copy is paused waiting for the first one's movie to end.
       duo_exchange still requires both load tickets, teardown, journal
       and matching local spawn evidence for an AC6 menu restart. */
    bool clear = begun
                 || (local->focus && peer->focus
                     && (!local->film || local->cue.phase == CINE_WAIT
                         || local->cue.phase == CINE_PLAY || cine_handoff(&local->cue))
                     && (!peer->film || peer->cue.phase == CINE_WAIT || peer->cue.phase == CINE_PLAY
                         || cine_handoff(&peer->cue)));
    /* The faster game can already be in Escape. Don't count that as an
       unexpected retry in the slower copy of Reach the Coral Convergence. */
    uint64_t other = (forward && prev->id == departure->mission) ? 0 : campaign->peer_epoch;
    departure->eligible =
        duo_exchange(departure, w, &peer->duo, other, same, compatible, clear, campaign->now);
    unsigned conflict = !departure->eligible && same ? duo_spawn_conflict(w, &peer->duo) : 0;
    if (conflict && departure->mismatch != conflict)
        trace(campaign, "duo.retry-mismatch", local->live, w->ticket & 255, conflict);
    departure->mismatch = (uint8_t)conflict;
    if (departure->eligible && local->focus && story_approved(campaign)) {
        if (!flying || !departure->anchor.ticket)
            trace(campaign, "duo.admission", local->live,
                  campaign->host ? campaign->epoch : campaign->peer_epoch,
                  campaign->host ? campaign->peer_epoch : campaign->epoch);
        if (!departure->anchor.ticket)
            departure->blank = !local->book && !peer->book;
        if (local->book || peer->book)
            departure->blank = false;
        departure->check_spawn = false;
        departure->anchor =
            (DuoArrival){.host = campaign->host ? campaign->epoch : campaign->peer_epoch,
                         .wing = campaign->host ? campaign->peer_epoch : campaign->epoch,
                         .ticket = w->ticket};
        if (!flying && (w->ticket & 255) == DUO_NATIVE)
            trace(campaign, "duo.rejoined", local->live, campaign->epoch, campaign->peer_epoch);
    }
    if (previous != w->state || flying != departure->eligible) {
        trace(campaign, "duo.state", w->state, local->live, departure->eligible);
        story.urgent = true;
    }
    if (!local->focus || local->film || local->pending || field_action(local->plan.kind))
        return;
    if ((w->state == DUO_RECOVER || w->state == DUO_LOADING) && departure->hold
        && atomic_load(&control.wait_failed) == departure->hold) {
        story.issue = ISSUE_NO_PAUSE;
        say("Local pause unavailable. Wait here; choose Mission to regroup.");
        return;
    }
    if (!fresh || duo_silence(departure, campaign->now) >= DUO_HICCUP) {
        say("Contact lost. Waiting for your wingmate. Return to garage from CO-OP.");
    } else if (!departure->eligible && retry_predecessor(peer, local)) {
        say("Waiting for your wingmate to reload.");
    } else if (!departure->eligible && retry_predecessor(local, peer)) {
        say("Your wingmate restarted. Choose the same restart in AC6.");
    } else if (!departure->eligible && between_worlds(peer)) {
        say("Waiting for your wingmate to load.");
    } else if (!departure->eligible && same
               && (duo_retry_load(w->ticket) || duo_retry_load(peer->duo.ticket))
               && w->state != DUO_RECOVER) {
        if (!duo_retry_load(w->ticket))
            say("Your wingmate restarted. Choose the same restart in AC6.");
        else if (!duo_retry_load(peer->duo.ticket))
            say("Waiting for your wingmate to restart in AC6.");
        else if (conflict == RETRY_CELL || conflict == RETRY_LOCATION) {
            story.cue = CUE_SPLIT_RESTART;
            story.issue = ISSUE_STARTS;
            say("Different starting points. Restart the mission together or return to garage.");
        } else if (conflict == RETRY_ORIGIN || w->ticket != peer->duo.ticket) {
            say("Waiting for both games to confirm the same restart.");
        } else if (!w->arrival.cell && !departure->check_spawn)
            say("Spawn not confirmed. Choose the same restart on both AC6 menus.");
        else if (!compatible)
            say("Different campaign progress. Check both mission results.");
        else
            say("Matching your restart with your wingmate...");
    } else if (same && w->state == DUO_RECOVER) {
        story.issue = ISSUE_REGROUP;
        if (common_checkpoint() && local->cp == CP_SAVED && !story_checkpoint_split(campaign))
            say("Regroup: choose Retry checkpoint in Mission. Both pilots must agree.");
        else
            say("Regroup: choose Restart mission in Mission. Both pilots must agree.");
    } else if (same && !compatible) {
        story.issue = ISSUE_ROUTE;
        say("Different co-op campaign progress. Check both saves and mission results.");
    } else if (same && !departure->eligible && !forward && !peer->film)
        say("Waiting for both pilots to load the selected mission.");
    else if (!peer->focus && !forward && !departure->settled && w->state == DUO_LOADING
             && !story.outcome.chain_warned)
        say("Mission loaded. Waiting for your wingmate to arrive.");
}

/* Across the 53 campaign script sets, 154 negative settlement
   commands 221(-1,0,1) have a following 225(1,...) result request.
   Neither alone is a loss. Use only an exact joint admission stamp.
   Allow a short synchronous failure skew before holding the survivor.
   Once confirmed, the OTHER pilot loading first must not release this
   local mission. Local teardown clears it; never select a retry here. */
static bool failure_hold(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const DuoArrival *arrival = &story.departure.anchor;
    if (!local->live || local->epoch != campaign->epoch || !contract(local->live)
        || local->live != local->outcome.id || local->mode != local->outcome.mode
        || !local->outcome.stamp || (local->outcome.edges & RESOLUTION_WIN)
        || failure_edges(local->outcome.edges) || local->handoff || story.exit.active
        || loss_presenting(campaign)) {
        if (story.split_stamp)
            trace(campaign, "duo.split-end", local->live, local->outcome.edges, story.split_held);
        story.split_stamp = 0;
        story.split_since = 0;
        story.split_held = false;
        return false;
    }
    if (story.split_stamp != local->outcome.stamp) {
        story.split_stamp = 0;
        story.split_since = 0;
        story.split_held = false;
        if (!same_attempt(campaign) || !same_outcome(&local->outcome, &peer->outcome)
            || !arrival->ticket || arrival->ticket != local->duo.ticket
            || arrival->ticket != peer->duo.ticket
            || arrival->host != (campaign->host ? campaign->epoch : campaign->peer_epoch)
            || arrival->wing != (campaign->host ? campaign->peer_epoch : campaign->epoch)
            || outcome_stamp(campaign->room, arrival) != local->outcome.stamp
            || !failure_edges(peer->outcome.edges))
            return false;
        story.split_stamp = local->outcome.stamp;
        story.split_since = campaign->now;
        trace(campaign, "duo.split-result", local->live, local->marker, peer->marker);
    }
    unsigned grace =
        terminal_echo(peer) && local->down && local->knockout == peer->defeat && !story.settlement
            ? DUO_HICCUP
            : 350;
    if (!story.split_held && recent(campaign->now, story.split_since, grace))
        return false;
    bool checkpoint = common_checkpoint() && local->cp == CP_SAVED;
    const char *text = checkpoint ? "Wingmate failed. Both choose Restart from Checkpoint in AC6."
                       : divergent_slots(local, peer)
                           ? split_hint
                           : "Wingmate failed. Choose the same restart in both AC6 menus.";
    if (!story.split_held) {
        story.split_held = true;
        trace(campaign, "duo.split-hold", local->live, local->marker, peer->marker);
        note(campaign, text);
    }
    if (!field_action(local->plan.kind)) {
        story.issue = checkpoint                     ? ISSUE_CHECKPOINT
                      : divergent_slots(local, peer) ? ISSUE_STARTS
                                                     : ISSUE_ONE_FAILED;
        say("%s", text);
    }
    return true;
}

/* Never require an engine tick to release the pause. The worker can see
   both votes and renew/release the lease even while the game is paused.
   Only a local, verified AC6 menu update can act on that lease. */
static void departure_hold(const Campaign *campaign) {
    DuoDeparture *departure = &story.departure;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    bool voted = field_action(local->plan.kind) && same_plan(&local->plan, &peer->plan)
                 && (local->plan.stage < PLAN_APPLIED || peer->plan.stage < PLAN_APPLIED)
                 && local->plan.vote == VOTE_YES && peer->plan.vote == VOTE_YES
                 && peer_fresh(campaign) && duo_silence(departure, campaign->now) < DUO_HICCUP;
    bool blocked = !departure->eligible
                   && (!departure->settled || local->duo.state == DUO_RECOVER || !campaign->linked
                       || duo_silence(departure, campaign->now) >= DUO_HICCUP
                       || peer->duo.state == DUO_RECOVER);
    /* The leading copy may already have torn down the mission and
       be waiting to play a garage movie. Leave the trailing copy a
       short transition window for AC6 to finish the same handoff;
       an unmatched lobby or a lost peer cannot open this window. */
    bool result_seen = !!((local->outcome.edges | peer->outcome.edges)
                          & (ESD_CLEAR | ESD_RESULTS | ESD_OTHER | ESD_FOLLOW | ESD_CYCLE));
    bool presenting = result_seen || peer->film || peer->cue.phase || reel_busy(&peer->reel);
    bool finishing = (presenting || recent(campaign->now, story.result_at, DUO_HICCUP))
                     && duo_silence(departure, campaign->now) < DUO_HICCUP && local->focus
                     && !peer->live && peer->hall.source == HALL_AFTER
                     && hall_equal(&story.result, &peer->hall) && peer_fresh(campaign)
                     && (recent(campaign->now, story.result_at, 12000)
                         || (local->mode == MODE_STORY && local->credit == local->live
                             && peer->credit == local->live));
    /* No progress while the other pilot is gone. A bare map exit,
       including a lost quit receipt, cannot grant 12 s of solo combat. */
    bool away = departure->anchor.ticket && !peer->live && peer_fresh(campaign) && !finishing
                && !result_seen;
    bool split = failure_hold(campaign);
    /* Do not put the pause menu over a local win after a crossed retry.
       Simulation is already disarmed; the native result must drain. */
    bool completing =
        story.interrupted_retry && live_receipt() && (local->outcome.edges & RESOLUTION_WIN);
    /* Never cover a local native defeat/menu with a generated pause
       while the other pilot is entering the menu or loading first. */
    bool result_ui = (live_receipt() && failure_edges(own_edges())) || loss_presenting(campaign);
    bool wait = !result_ui && !completing
                && (split || story_check_motion() || ((blocked || away) && !finishing)
                    || story.cinema.held || story.exit.active)
                && local->focus && !local->menu_mode && !local->pending && !local->film
                && campaign->self && campaign->self->actor && campaign->state
                && campaign->state->gate == GATE_INACTIVE && !voted && !local->pause
                && !recent(campaign->now, departure->about, 550)
                && !(departure->pending && departure->before == campaign->epoch);
    if (wait) {
        if (!departure->hold) {
            departure->hold = ((uint64_t)serial() << 32) | local->live;
            trace(campaign, "duo.wait", local->live, local->duo.state, 1);
        }
        atomic_store(&control.wait_actor, campaign->self->actor);
        atomic_store(&control.wait_until, callback_now() + 1100);
    } else if (departure->hold) {
        trace(campaign, "duo.wait", local->live, local->duo.state, 0);
        departure->hold = 0;
    }
    atomic_store(&control.wait, departure->hold);
}

/* If the other player exits or a pilot enters before pairing, never
   pretend that's a fresh joint load. The normal menu remains available
   to go back to the title. Only start the lease in a verified campaign
   world, never in the title, other modes, or an official game session. */
static void departure_detached(const Campaign *campaign) {
    DuoDeparture *departure = &story.departure;
    bool here = campaign->world && campaign->self && campaign->self->actor
                && contract(campaign->mission) && campaign->state
                && campaign->state->gate == GATE_INACTIVE && campaign->state->selection <= 0
                && atomic_load(&installed) && !movie_active(campaign);
    story.status[0] = 0;
    if (here) {
        if (!departure->hold || departure->local != campaign->epoch) {
            departure->local = campaign->epoch;
            departure->hold = ((uint64_t)serial() << 32) | (unsigned)campaign->mission;
            trace(campaign, "duo.unpaired", campaign->mission, 0, 0);
        }
        atomic_store(&control.wait_actor, campaign->self->actor);
        atomic_store(&control.wait_until, callback_now() + 1100);
        say("Pair with your wingmate first. Restart together from Mission.");
    } else {
        departure->hold = 0;
    }
    atomic_store(&control.wait, departure->hold);
}
#endif
