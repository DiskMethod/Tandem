#ifndef TANDEM_CINEMA_H
#define TANDEM_CINEMA_H

static bool same_progress(const StoryFrame *, const StoryFrame *);

#include "content/tables/campaign/scene_order.inc"

static void cinema_clear(void) {
    if (story.me.cue.phase)
        story.urgent = true;
    story.me.cue = (CineWire){0};
    story.me.show.scene = 0;
    story.cinema = (CineWatch){0};
    cine_disarm();
}

static bool matching_cue(const CineWire *a, const CineWire *b) {
    return a->id && a->id == b->id && a->echo == b->seq && b->echo == a->seq;
}

/* One game can still have a lead-in at the front of its queue while
   the other game is already waiting for the common clip. Never infer
   order from clip numbers, arrival time or which pilot is hosting. */
static bool scene_precedes(uint16_t mission, uint32_t before, uint32_t after) {
    const Area *area = story_map(mission);
    if (!area || !before || !after || before == after)
        return false;
    for (size_t i = 0; i < sizeof scene_order / sizeof *scene_order; ++i)
        if (scene_order[i].area == area->mst && scene_order[i].before == before
            && scene_order[i].after == after)
            return true;
    return false;
}

/* Only act on a reply to a snapshot that advertised this local wait.
   A delayed head from a previous showing must not let a movie through.
   This proof is independent of the clock on the other computer. */
static bool scene_reply(const Campaign *campaign) {
    const DuoDeparture *d = &story.departure;
    return story.peer.duo.echo && story.peer.duo.echo == d->echoed
           && d->confirmed >= story.cinema.waiting && story_approved(campaign);
}

/* A disabled AC is still a participant in a shared film. Require the
   survivor's acknowledgement of this particular KO; no camera pose
   is expected while the loading screen owns the view. */
static bool cinema_pilots(void) {
    const StoryFrame *a = &story.me, *b = &story.peer;
    if (!a->down && !b->down)
        return true;
    const StoryFrame *watching = a->down ? a : b, *playing = a->down ? b : a;
    return !playing->down && watching->knockout && playing->witness == watching->knockout;
}

/* The previous receipt remains on the wire until the next Play_Init.
   It is not a pending start, nor evidence that a new clip is loaded. */
static bool cinema_between(const StoryFrame *frame) {
    return !frame->film
           && (!frame->cue.phase || frame->cue.phase == CINE_DONE || frame->cue.phase == CINE_PASS);
}

/* A pilot who used AC6's own skip can reach FINISH even before the
   partner has received the start. Keep the original show time until
   both tails exist. The host can then reuse it for the return deadline.
   No heartbeat can enter this phase without a fresh local step 4. */
static void cinema_tail(const Campaign *campaign, bool paired, uint64_t now, uint64_t clock) {
    CineWatch *w = &story.cinema;
    CineWire *a = &story.me.cue, *b = &story.peer.cue;
    CineExit *t = &control.tail;
    if (!w->seen)
        return;
    if (a->phase == CINE_PLAY && w->started && atomic_load(&t->reached) == w->seen) {
        w->tail_at = now;
        w->tail_due = 0;
        w->observed = 0;
        a->phase = CINE_TAIL;
        if (!campaign->host)
            story.me.show.scene = tc_time_ok(campaign->showtime, now) ? 1 : 0;
        trace(campaign, "cine.tail", story.me.live, a->id, a->seq);
    }
    if (!cine_handoff(a))
        return;
    unsigned reason =
        !paired || b->phase == CINE_PASS                                             ? 1
        : campaign->action == CAMPAIGN_DECLINE || end_wait(campaign, handoff_wait()) ? 2
        : (atomic_load(&t->abandon) == w->seen || atomic_load(&t->armed) != w->seen) ? 3
        : (!recent(now, w->tail_at, CINE_END_MS - 350)
           || !recent(clock, atomic_load(&t->observed), 1050))
            ? 4
            : 0;
    if (atomic_load(&t->passed) == w->seen) {
        uint32_t key = campaign->host ? ((uint32_t)a->seq << 16) | a->echo
                                      : ((uint32_t)a->echo << 16) | a->seq;
        trace(campaign, "cine.handoff", a->id, key, tc_slip(atomic_load(&t->actual), w->tail_due));
        trace(campaign, "cine.end", story.me.live, a->id, a->seq);
        a->phase = CINE_DONE;
        w->ending = 0;
        atomic_store(&t->armed, 0);
    } else if (reason) {
        trace(campaign, "cine.tail-pass", story.me.live, a->id, reason);
        atomic_store(&t->armed, 0);
        a->phase = CINE_PASS;
    } else if (a->phase == CINE_TAIL && duo_silence(&story.departure, now) < DUO_HICCUP
               && (b->phase == CINE_DONE || b->phase == CINE_OUT
                   || (campaign->host && b->phase == CINE_TAIL))) {
        a->phase = CINE_OUT;
        if (campaign->host)
            story.me.show.scene = b->phase == CINE_TAIL && story.peer.show.scene == 1
                                      ? tc_presentation(campaign->showtime, now)
                                      : 0;
        uint16_t at = campaign->host         ? story.me.show.scene
                      : b->phase == CINE_OUT ? story.peer.show.scene
                                             : 0;
        w->tail_due = tc_due(campaign->showtime, now, at, clock);
        unsigned delay = tc_remaining(campaign->showtime, now, at);
        atomic_store(&t->due, clock + delay);
        atomic_store(&t->release, w->seen);
        trace(campaign, "cine.tail-go", a->id, now - w->tail_at, delay);
    } else if (a->phase == CINE_TAIL && !recent(now, w->tail_at, 600)) {
        say("Your wingmate is still watching.");
        if (!w->tail_notified) {
            note(campaign, "Waiting for your wingmate's cutscene.");
            w->tail_notified = true;
        }
    }
}

static HallWire hall_context(const Campaign *campaign) {
    const StoryFrame *local = &story.me;
    const DuoDeparture *departure = &story.departure;
    if (local->live) {
        bool same = story.result.id == local->live && story.result.ticket == local->duo.ticket
                    && (campaign->host ? story.result.host : story.result.wing) == campaign->epoch;
        if (!same)
            story.result = (HallWire){0};
        if (departure->eligible && departure->anchor.ticket == local->duo.ticket
            && story_approved(campaign)) {
            story.result = (HallWire){departure->anchor.host,
                                      departure->anchor.wing,
                                      departure->anchor.ticket,
                                      local->live,
                                      local->mode,
                                      HALL_AFTER,
                                      0};
            story.result_at = campaign->now;
        }
        return (HallWire){0};
    }
    if (local->menu_mode || story.post
        || (campaign->mission > 0 && campaign->mission != AC6_GARAGE_MISSION)
        || !recent(campaign->now, story.result_at, 180000)
        || (!local->film
            && (story_lobby() != LOBBY_UNKNOWN
                || (campaign->mission == AC6_GARAGE_MISSION && !local->pending
                    && !reel_busy(&local->reel) && hangar_ready()))))
        story.result = (HallWire){0};
    if (local->menu_mode || (campaign->mission > 0 && campaign->mission != AC6_GARAGE_MISSION))
        return (HallWire){0};
    if (story.post && order_key(&local->order) == story.post
        && local->order.stage != ORDER_WITHDRAW) {
        const OrderWire *o = &local->order;
        if (local->pending && local->pending != o->id)
            return (HallWire){0};
        /* Repeat Briefing, the shop and AC Data are personal. Once the
           preparation list is visible, re-arm only for a real launch. */
        bool launch = o->stage >= ORDER_REQUEST;
        if (!launch && atomic_load(&bridge.prepare_view) == story.post)
            return (HallWire){0};
        return (HallWire){0, 0, o->ticket, o->id, o->mode, launch ? HALL_LAUNCH : HALL_BRIEF, 0};
    }
    if (!local->pending && (campaign->mission == AC6_GARAGE_MISSION || campaign->mission < 0))
        return story.result;
    return (HallWire){0};
}

/* Loaded maps and paired admission can precede the end of loading. Check for a loading screen only
 * when the peer is already waiting for a scene in this attempt. */
static unsigned loading_layer(const Campaign *campaign) {
    static const char *const layer[] = {"02_904_NowLoading3", "02_903_NowLoading2",
                                        "02_NowLoading_Sortie"};
    TandemRead read = campaign->read;
    uintptr_t manager, root;
    if (!read || !GET(campaign->image, STORY_DIALOG, manager) || !GET(manager, 0x18, root)
        || !story_ptr(read, root, 8, manager) || !control_local(read, campaign->image))
        return 0;
    for (unsigned i = 0; i < sizeof layer / sizeof *layer; i++)
        if (reading_layer(read, manager, layer[i])
            && story_ptr(read, campaign->image, STORY_DIALOG, manager)
            && story_ptr(read, manager, 0x18, root))
            return i + 1;
    return 0;
}

static void cinema_load(const Campaign *campaign, bool attempt) {
    StoryFrame *local = &story.me;
    const StoryFrame *peer = &story.peer;
    CineWatch *w = &story.cinema;
    unsigned old = w->load_owner;
    if (!attempt || !local->focus || local->pending || local->pause || peer->pause
        || peer->cue.phase != CINE_WAIT || !cinema_between(local) || !cinema_pilots()
        || ((local->down || peer->down) && !story_approved(campaign)) || local->handoff
        || peer->handoff) {
        w->load_owner = 0;
        w->load_checked = 0;
    } else if (!recent(campaign->now, w->load_checked, 210)) {
        w->load_checked = campaign->now;
        w->load_owner = loading_layer(campaign);
    }
    if (w->load_owner)
        local->duo.activity = DUO_LOAD_VIEW;
    if (w->load_owner != old) {
        trace(campaign, "cine.loading", local->live, w->load_owner, peer->cue.id);
        story.urgent = true;
    }
}

static void cinema_tick(const Campaign *campaign, bool fresh) {
    StoryFrame *local = &story.me, *peer = &story.peer;
    CineWire *a = &local->cue, *b = &peer->cue;
    CineWatch *w = &story.cinema;
    const DuoDeparture *departure = &story.departure;
    HallWire here = hall_context(campaign);
    if (!hall_equal(&here, &local->hall)) {
        cinema_clear();
        local->hall = here;
        story.urgent = true;
        trace(campaign, "cine.scope", here.id, here.source, here.mode);
    }
    bool hall = here.source && hall_equal(&here, &peer->hall);
    bool attempt = local->duo.ticket && local->duo.ticket == peer->duo.ticket
                   && local->duo.state != DUO_RECOVER && peer->duo.state != DUO_RECOVER
                   && same_attempt(campaign)
                   && (!duo_retry_load(local->duo.ticket)
                       || (duo_spawn_equal(&local->duo.arrival, &peer->duo.arrival)
                           && (departure->eligible || same_progress(local, peer))));
    bool title = !story.left_title && !campaign->world && campaign->mission <= 0
                 && campaign->peer_mission <= 0 && !here.source && !peer->hall.source
                 && !local->live && !peer->live && local->duo.armed && peer->duo.armed;
    bool compatible = attempt || title || hall;
    bool loading = local->duo.state == DUO_LOADING && local->duo.ticket && !departure->interrupted;
    /* Fresh packets can keep arriving while the reciprocal echo is
       briefly missing. Don't throw away the previously paired showing
       and wake the early skipper. No new start or handoff is granted
       on a delayed echo. A true loss still gives AC6 its native step. */
    uint64_t silence = duo_silence(departure, campaign->now);
    bool healthy = silence < DUO_HICCUP;
    bool carrying = compatible && silence < FRESH && w->started
                    && (a->phase == CINE_PLAY || cine_handoff(a)) && matching_cue(a, b)
                    && b->phase != CINE_PASS && w->seen
                    && atomic_load(&control.cue_passed) == w->seen;
    /* Keep a witnessed load or prelude through a short interruption,
       just like an already-playing film. This preserves only the local
       queue, never grants a start and never renews the allowance. */
    bool holding =
        attempt && silence < FRESH && w->seen && !departure->pending
        && local->duo.state == DUO_FLYING && peer->duo.state == DUO_FLYING
        && ((a->phase == CINE_WAIT && recent(campaign->now, w->other_loading, CINE_TRANSITION_MS))
            || (w->lead_in && a->phase == CINE_PASS && b->phase == CINE_WAIT));
    bool admitted = fresh && !story_personal(campaign->mission) && campaign->state
                    && campaign->state->gate == GATE_INACTIVE && !local->menu_mode
                    && (!local->pending || here.source) && !(local->down && peer->down)
                    && (!departure->interrupted || here.source) && (healthy || carrying || holding)
                    && (attempt || title || loading || here.source);
    if (!admitted) {
        if (w->scope || a->phase)
            cinema_clear();
        return;
    }
    uint64_t now = campaign->now, clock = callback_now();
    if (!w->scope)
        w->scope = serial();
    atomic_store(&control.cue_scope, w->scope);
    atomic_store(&control.cue_until, clock + 1050);
    CineWire prev = *a;
    uint64_t offer = atomic_load(&control.cue_pending);
    if (offer && offer != w->seen && recent(clock, atomic_load(&control.cue_seen), 600)) {
        tail_disarm();
        w->other_loading = 0;
        atomic_store(&control.cue_loading, 0);
        w->tail_at = w->tail_due = w->scheduled = 0;
        w->observed = 0;
        w->tail_notified = false;
        w->seen = offer;
        w->waiting = now;
        w->quiet = w->ending = w->lag_since = 0;
        w->held = w->started = w->lead_in = false;
        *a = (CineWire){(uint32_t)offer, (uint16_t)(offer >> 32), 0, CINE_WAIT};
        local->show.scene = !campaign->host && tc_time_ok(campaign->showtime, now);
        trace(campaign, "cine.ready", local->live, a->id, a->seq);
    }
    cinema_load(campaign, attempt && healthy);
    /* No packet can choose a movie or create a new local request.  A
       reciprocal echo associates repeated showings of the same ID even
       when the two machines number the appearances differently. */
    if (healthy && compatible && !w->lead_in && a->phase && b->phase && a->id == b->id
        && (!b->echo || b->echo == a->seq) && !a->echo
        && (b->phase == CINE_WAIT || b->echo == a->seq))
        a->echo = b->seq;
    bool paired = compatible && matching_cue(a, b);
    if (a->phase == CINE_WAIT) {
        /* A loading layer or an earlier clip in this sequence can
           extend this local Play_Init wait. Leave a little time for
           the handoff. A heartbeat or an unrelated clip cannot renew
           it. Timeout passes control back to AC6, never a skip. */
        bool scope = attempt && local->focus && peer->focus && cinema_pilots() && !local->pause
                     && !peer->pause && !local->handoff && !peer->handoff && !local->pending
                     && !peer->pending;
        /* Fresh evidence can renew the window. An already-earned
           window does not vanish on the first late packet. */
        bool current = scope && healthy && recent(now, story.rx, 450);
        bool ordered = scope && !a->echo && !b->echo && b->id && a->id != b->id;
        bool reply = current && ordered && scene_reply(campaign);
        bool lead = reply && b->phase == CINE_WAIT && scene_precedes(local->live, a->id, b->id);
        bool earlier = ordered && (b->phase == CINE_WAIT || (b->phase == CINE_PASS && peer->film))
                       && scene_precedes(local->live, b->id, a->id);
        bool between = cinema_between(peer);
        if ((reply && earlier) || (current && between && peer->duo.activity == DUO_LOAD_VIEW))
            w->other_loading = now;
        bool covered = scope && (between || earlier || b->id == a->id)
                       && recent(now, w->other_loading, CINE_TRANSITION_MS);
        bool extended = covered && !recent(now, w->waiting, CINE_START_MS - 2500);
        if (extended && atomic_load(&control.cue_loading) != w->seen)
            trace(campaign, "cine.load-wait", local->live, a->id, now - w->waiting);
        atomic_store(&control.cue_loading, extended ? w->seen : 0);
        bool consent = healthy && paired
                       && (b->phase == CINE_WAIT || b->phase == CINE_PLAY || b->phase == CINE_DONE
                           || b->phase == CINE_TAIL);
        /* With a fresh clock estimate, wait for the host's committed
           time instead of launching one network hop apart. Clockless
           pairs retain the reciprocal barrier. */
        if (!campaign->host && local->show.scene && b->phase == CINE_WAIT)
            consent = false;
        bool escape = campaign->action == CAMPAIGN_DECLINE || end_wait(campaign, scene_wait(false))
                      || !recent(now, w->waiting, (extended ? CINE_LOAD_MS : CINE_START_MS) - 350)
                      || (paired && b->phase == CINE_PASS)
                      || !recent(clock, atomic_load(&control.cue_seen), 1100);
        if (escape)
            consent = false;
        if (lead && !escape) {
            /* Let AC6 run just its own queued prelude. No vote, skip,
               shared tail or echo. A subsequent common clip must still
               arrive locally and earn both echoes in the ordinary way. */
            w->lead_in = true;
            trace(campaign, "cine.lead-in", local->live, a->id, b->id);
        }
        if (consent || escape || w->lead_in) {
            a->phase = consent ? CINE_PLAY : CINE_PASS;
            unsigned delay = 0;
            if (consent) {
                if (campaign->host && peer->show.scene == 1)
                    local->show.scene = tc_presentation(campaign->showtime, now);
                uint16_t at = campaign->host ? local->show.scene : peer->show.scene;
                delay = tc_remaining(campaign->showtime, now, at);
                w->scheduled = tc_due(campaign->showtime, now, at, clock);
                if (at > 1)
                    trace(campaign, "cine.align", local->live, a->id, delay);
            }
            atomic_store(&control.cue_at, clock + delay);
            atomic_store(&control.tail.armed, consent ? w->seen : 0);
            atomic_store(&control.cue_release, w->seen);
            if (!w->lead_in)
                trace(campaign, consent ? "cine.start" : "cine.bypass", local->live, a->id,
                      now - w->waiting);
        } else
            say("Waiting for your wingmate's cutscene.");
    }
    if (a->phase == CINE_PLAY && atomic_load(&control.cue_passed) == w->seen) {
        if (!w->started) {
            uint32_t key = campaign->host ? ((uint32_t)a->seq << 16) | a->echo
                                          : ((uint32_t)a->echo << 16) | a->seq;
            trace(campaign, "cine.release", a->id, key,
                  tc_slip(atomic_load(&control.cue_actual), w->scheduled));
            trace(campaign, "cine.play", local->live, a->id, now - w->waiting);
            w->started = true;
        }
        if (local->film || atomic_load(&control.tail.reached) == w->seen)
            w->quiet = 0;
        else {
            if (!w->quiet)
                w->quiet = now;
            /* Stay out of the next cutscene in a chained transition.
               A single missing movie observation is not its end. */
            if (!recent(now, w->quiet, 150)) {
                a->phase = CINE_DONE;
                w->ending = now;
                atomic_store(&control.tail.armed, 0);
                trace(campaign, "cine.end", local->live, a->id, a->seq);
            }
        }
    }
    cinema_tail(campaign, paired, now, clock);
    if (a->phase == CINE_DONE && local->focus && peer->focus && b->phase == CINE_DONE && paired)
        w->ending = 0;
    bool wait = paired && w->ending && a->phase == CINE_DONE && !local->film && local->focus
                && (b->phase == CINE_PLAY || b->phase == CINE_WAIT
                    || (b->phase == CINE_DONE && !peer->focus));
    /* Backstop for an already-playing or non-gated native movie.
       Observe the SAME two clip identities before holding the finisher;
       seeing a movie on just the other screen never blocks an approach. */
    if (compatible && !w->tail_at && local->film && peer->film && local->scene
        && local->scene == peer->scene && local->clip && peer->clip) {
        w->observed = local->scene;
        w->other = peer->clip;
        w->observed_at = now;
    }
    if (w->observed && (!peer->film || peer->clip != w->other || peer->scene != w->observed))
        w->observed = 0;
    bool fallback = w->observed && !local->film && local->focus;
    if ((wait || fallback)
        && (campaign->action == CAMPAIGN_DECLINE || end_wait(campaign, scene_wait(true))
            || !recent(now, wait ? w->ending : w->observed_at, CINE_END_MS))) {
        if (wait)
            a->phase = CINE_PASS;
        wait = fallback = false;
        w->observed = 0;
    }
    wait = wait || fallback;
    /* Ordinary end-of-clip sampling and network skew do not merit
       opening a pause for a single frame. A real early skip still
       acquires the lease independently of the slower engine. */
    if (!wait)
        w->lag_since = 0;
    else if (!w->lag_since)
        w->lag_since = now;
    wait = wait && !recent(now, w->lag_since, 180);
    if (wait != w->held) {
        trace(campaign, "cine.hold", local->live, a->id ? a->id : w->observed, wait);
        w->held = wait;
    }
    if (wait)
        say("Your wingmate is still watching. You'll resume together.");
    else if (compatible && !local->film && !a->phase && b->phase == CINE_WAIT)
        say("Your wingmate has reached a cutscene. Join them to watch together.");
    if (memcmp(a, &prev, sizeof(prev)))
        story.urgent = true;
}
#endif
