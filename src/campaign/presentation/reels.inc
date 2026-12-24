#ifndef TANDEM_STORY_REEL_TICK_H
#define TANDEM_STORY_REEL_TICK_H

/* A briefing belongs to the accepted mission / variant / ballot. The
   return movie belongs to the previous pair of lives, including across
   a brief map-less transition. The stamp correlates, it never grants a
   request or admits a different contract/role. */
static uint32_t reel_stamp(const HallWire *h) {
    uint64_t fields[] = {h->ticket, h->host, h->wing, h->id, h->mode, h->source};
    uint32_t value = UINT32_C(2166136261);
    for (unsigned i = 0; i < sizeof fields / sizeof *fields; i++)
        for (unsigned j = 0; j < 8; j++)
            value = (value ^ (uint8_t)(fields[i] >> (j * 8))) * UINT32_C(16777619);
    return value ? value : 1;
}

static void reel_finish(const Campaign *campaign, unsigned why) {
    ReelWatch *w = &story.projection;
    ReelWire *a = &story.me.reel;
    reel_disarm();
    if (w->closed)
        return;
    if (a->phase) {
        a->phase = why ? REEL_PASS : REEL_BOTH;
        trace(campaign, "reel.exit", w->owner.id, reel_id(a->code), why);
        story.urgent = true;
    }
    w->closed = campaign->now;
}

static void reel_assign(const Campaign *campaign, HallWire h) {
    ReelWatch *w = &story.projection;
    if (hall_equal(&w->owner, &h))
        return;
    reel_disarm();
    if (story.me.reel.phase)
        story.urgent = true;
    story.me.reel = (ReelWire){0};
    story.me.show.reel = 0;
    *w = (ReelWatch){.owner = h};
    if (!hall_valid(&h) || (h.source != HALL_BRIEF && h.source != HALL_AFTER))
        return;
    uint8_t code = reel_number(h.id, h.source == HALL_AFTER);
    if (!code)
        return;
    uint32_t sequence = serial();
    if (!(uint8_t)sequence)
        sequence = serial();
    w->token = ((uint64_t)sequence << 8) | code;
    w->armed = campaign->now;
    trace(campaign, "reel.armed", h.id, reel_id(code), h.source);
    /* Arm before activating the *local* selected row: its very first
       decoder callback can precede the next story heartbeat. */
    atomic_store(&control.reel.expires, callback_now() + 1050);
    atomic_store(&control.reel.active, w->token);
}

static void reel_tick(const Campaign *campaign, bool fresh) {
    StoryFrame *local = &story.me;
    ReelWatch *w = &story.projection;
    ReelBridge *b = &control.reel;
    ReelWire *a = &local->reel, *p = &story.peer.reel;
    if (story_personal(campaign->mission)) {
        if (w->token && !w->closed)
            reel_finish(campaign, 1);
        return;
    }
    if (local->live && story.result.source == HALL_AFTER && local->live == story.result.id
        && local->duo.ticket == story.result.ticket && story.result.mode == MODE_STORY)
        reel_assign(campaign, story.result);
    if (!w->token)
        return;
    uint64_t token = w->token, now = campaign->now, clock = callback_now();
    if (w->closed) {
        /* Repeat a positive end receipt long enough to survive lost
           packets and skewed transitions into the next menu. */
        if (a->phase && !recent(now, w->closed, 4000)) {
            *a = (ReelWire){0};
            local->show.reel = 0;
            story.urgent = true;
        }
        return;
    }
    const HallWire *h = &w->owner;
    bool first = h->source == HALL_BRIEF;
    bool ready = atomic_load(&b->ready) == token;
    bool started = atomic_load(&b->played) == token;
    bool done = atomic_load(&b->done) == token;
    /* Authorization itself is not a completion receipt. A successful
       callback may already have exposed the next garage screen. */
    if (a->phase == REEL_OUT && done && atomic_load(&b->left) == token) {
        trace(campaign, "reel.handoff", reel_id(a->code), a->stamp,
              tc_slip(atomic_load(&b->left_at), w->return_due));
        trace(campaign, "reel.paired", h->id, reel_id(a->code), now - w->finishing);
        reel_finish(campaign, 0);
        return;
    }
    bool gone = first ? (!story.post || order_key(&local->order) != story.post
                         || local->order.ticket != h->ticket || local->order.id != h->id
                         || local->order.mode != h->mode || local->order.stage != ORDER_REVIEW
                         || (!ready
                             && (atomic_load(&bridge.prepare_view) == story.post
                                 || !recent(now, w->armed, 20000))))
                      : (story.post || local->menu_mode
                         || (local->live
                             && (local->live != h->id || local->duo.ticket != h->ticket
                                 || local->epoch != (campaign->host ? h->host : h->wing)))
                         || (!local->live && campaign->mission > 0
                             && campaign->mission != AC6_GARAGE_MISSION));
    if (!first && !local->live && !w->away)
        w->away = now;
    if (gone || (w->away && !ready && !recent(now, w->away, 120000))) {
        reel_finish(campaign, 1);
        return;
    }
    if (!fresh || !campaign->state || campaign->state->gate != GATE_INACTIVE
        || campaign->action == CAMPAIGN_LEAVE || campaign->action == CAMPAIGN_DECLINE
        || end_wait(campaign, reel_wait())
        || (!first && local->live && story.departure.interrupted)) {
        if (ready || a->phase)
            reel_finish(campaign, 2);
        else
            reel_disarm();
        return;
    }
    if (atomic_load(&b->abandon) == token || (ready && atomic_load(&b->active) != token)) {
        reel_finish(campaign, 3);
        return;
    }
    atomic_store(&b->expires, clock + 1050);
    atomic_store(&b->active, token);
    if (!ready)
        return;
    ReelWire old = *a;
    uint8_t code = (uint8_t)token;
    if (!a->phase) {
        *a = (ReelWire){reel_stamp(h), code, (uint8_t)(token >> 8), 0, REEL_READY};
        local->show.reel = !campaign->host && tc_time_ok(campaign->showtime, now);
        w->waiting = now;
        trace(campaign, "reel.ready", h->id, reel_id(code), h->source);
    }
    bool other = p->stamp == a->stamp && p->code == code && p->seq;
    if (other && !a->echo && (!p->echo || p->echo == a->seq) && p->phase != REEL_PASS)
        a->echo = p->seq;
    bool matched = other && p->seq == a->echo && a->seq == p->echo;
    if ((other && p->phase == REEL_PASS) || (a->phase >= REEL_GO && !matched)) {
        reel_finish(campaign, 4);
        return;
    }
    if (!started) {
        if (!recent(now, w->waiting, REEL_START_MS - 350)
            || !recent(clock, atomic_load(&b->observed), 1050)) {
            reel_finish(campaign, 5);
            return;
        }
        if (matched && a->phase == REEL_READY
            && (campaign->host || !local->show.reel || p->phase != REEL_READY)) {
            a->phase = REEL_GO;
            if (campaign->host && story.peer.show.reel == 1)
                local->show.reel = tc_presentation(campaign->showtime, now);
            uint16_t at = campaign->host ? local->show.reel : story.peer.show.reel;
            unsigned delay = tc_remaining(campaign->showtime, now, at);
            w->scheduled = tc_due(campaign->showtime, now, at, clock);
            if (at > 1)
                trace(campaign, "reel.align", h->id, reel_id(code), delay);
            atomic_store(&b->go_at, clock + delay);
            atomic_store(&b->go, token);
        } else if (!matched && !recent(now, w->waiting, 700)) {
            say(first ? "Waiting to watch the briefing together."
                      : "Waiting for your wingmate's story video.");
        }
    } else {
        if (!w->playing) {
            w->playing = now;
            trace(campaign, "reel.release", reel_id(code), a->stamp,
                  tc_slip(atomic_load(&b->actual), w->scheduled));
            trace(campaign, "reel.play", h->id, reel_id(code), now - w->waiting);
        }
        if (!done)
            a->phase = REEL_PLAY;
        if (done) {
            if (!w->finishing) {
                w->finishing = now;
                a->phase = REEL_DONE;
                if (!campaign->host)
                    local->show.reel = tc_time_ok(campaign->showtime, now) ? 1 : 0;
                trace(campaign, "reel.end", h->id, reel_id(code), now - w->playing);
            }
            if (!recent(now, w->finishing, REEL_END_MS - 350)
                || !recent(clock, atomic_load(&b->observed), 1050)) {
                reel_finish(campaign, 6);
                return;
            }
            if (a->phase == REEL_DONE && matched
                && (p->phase == REEL_OUT || p->phase == REEL_BOTH
                    || (campaign->host && p->phase == REEL_DONE))) {
                /* Both decoders have been disposed. Schedule the same
                   native request-release step without blocking a thread. */
                if (campaign->host)
                    local->show.reel = p->phase == REEL_DONE && story.peer.show.reel == 1
                                           ? tc_presentation(campaign->showtime, now)
                                           : 0;
                uint16_t at = campaign->host         ? local->show.reel
                              : p->phase == REEL_OUT ? story.peer.show.reel
                                                     : 0;
                unsigned delay = tc_remaining(campaign->showtime, now, at);
                w->return_due = tc_due(campaign->showtime, now, at, clock);
                atomic_store(&b->leave_at, clock + delay);
                atomic_store(&b->complete, token);
                a->phase = REEL_OUT;
                trace(campaign, "reel.tail-go", reel_id(code), now - w->finishing, delay);
            }
            if (a->phase == REEL_DONE && !recent(now, w->finishing, 500)) {
                say("Your wingmate is watching. You'll continue together.");
                if (!w->notified) {
                    note(campaign, "Waiting for your wingmate's video.");
                    w->notified = true;
                }
            }
        } else if (!recent(now, w->playing, 360000)) {
            reel_finish(campaign, 7);
            return;
        } else if (!recent(now, w->probe, 200)) {
            w->probe = now;
            if (reel_present(campaign->read, campaign->image, atomic_load(&b->owner), code))
                w->lost = 0;
            else if (!w->lost)
                w->lost = now;
            else if (!recent(now, w->lost, 600)) {
                reel_finish(campaign, 8);
                return;
            }
        }
    }
    if (memcmp(a, &old, sizeof(old)))
        story.urgent = true;
}
#endif
