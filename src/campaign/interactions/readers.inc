#ifndef TANDEM_READING_H
#define TANDEM_READING_H

/* Both players may read as long as they like. Each owns their own UI.
   The host can announce a brief common release only after both readers
   have dismissed their own panels. Travel, training, ordinary pauses
   and the link-loss/retry UI have separate owners. */
static bool open_page(uint16_t page) {
    return page >= READ_HELP && page <= READ_BOTH;
}

unsigned story_archive_window(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const ReadingWork *w = &story.input.reader;
    if (!campaign || !campaign->world || !campaign->linked || campaign->down || campaign->peer_down
        || local->down || peer->down || !local->focus || !peer->focus || local->pause || peer->pause
        || local->film || peer->film || local->pending || peer->pending || w->covered
        || !story.input.token || story.input.local != campaign->epoch
        || story.input.peer != campaign->peer_epoch || !recent(campaign->now, story.rx, 480)
        || story.departure.hold || atomic_load(&control.waiting) || field_action(local->plan.kind)
        || field_action(peer->plan.kind) || !story_simulation(campaign))
        return 0;
    uint16_t there = read_kind(peer->reading.page);
    if ((w->local && w->local != READ_ARCHIVE) || (open_page(there) && there != READ_ARCHIVE))
        return 0;
    return (w->local == READ_ARCHIVE ? ARCHIVE_HERE : 0u)
           | (there == READ_ARCHIVE ? ARCHIVE_THERE : 0u);
}

static uint16_t read_go(uint8_t tag, uint16_t at) {
    /* Round down across low-bit rollover as well. Rounding up by
       even 8 ms could push a long-RTT cue past the 700 ms horizon. */
    unsigned tick = (at >> 3) & READ_DUE;
    return (uint16_t)(READ_RESUME | ((unsigned)tag << 9) | (at ? (tick ? tick : READ_DUE) : 0));
}

static unsigned read_delay(TcMoment m, uint64_t now, uint16_t word) {
    if (!(word & READ_RESUME) || !(word & READ_DUE) || !tc_time_ok(m, now))
        return 0;
    unsigned target = (word & READ_DUE) * 8;
    unsigned wait = (target - (unsigned)(now + (uint64_t)m.shift)) & 4095u;
    return wait <= SYNC_HORIZON ? wait : 0;
}

static void reading_reset(void) {
    reading_disarm();
    if (story.me.reading.page)
        story.urgent = true;
    story.me.reading = (ReadingWire){0};
    story.input.reader = (ReadingWork){.tag = story.input.reader.tag};
}

/* Elapsed simulation microseconds per wall millisecond, not render FPS.
   A paired zero-AP read is not proof that either screen slowed down.
   Log only the edges and bounded samples of a sustained low ratio. */
static void pace_tick(const Campaign *campaign, StepPace *p, uint64_t now, uint64_t batch,
                      bool running) {
    unsigned n = (unsigned)(batch >> 48);
    if (!running || n > 16 || !p->first || now < p->last || now - p->last > 95) {
        *p = (StepPace){0};
        if (running && n && n <= 16)
            p->first = p->last = now;
        return;
    }
    if (!n)
        return;
    p->last = now;
    p->steps += n;
    p->map += (unsigned)(batch >> 24) & 0xffffffu;
    p->pilot += (unsigned)batch & 0xffffffu;
    uint64_t span = now - p->first;
    if (span < 180)
        return;
    if (p->steps >= 5 && span < 300) {
        unsigned map = (unsigned)(p->map / span), pilot = (unsigned)(p->pilot / span);
        if (map < 1800 && pilot < 1800) {
            unsigned bound = p->slow ? 900 : 750;
            bool slow = map < bound || pilot < bound;
            if (slow != p->slow || (slow && now - p->reported >= 600)) {
                trace(campaign, "story.step-pace", campaign->mission, map, pilot);
                p->reported = now;
            }
            p->slow = slow;
        }
    }
    p->first = now;
    p->steps = p->map = p->pilot = 0;
}

static void reading_tick(const Campaign *campaign, const Area *area) {
    ReadingBox *b = &control.pages;
    ReadingWork *w = &story.input.reader;
    const StoryFrame *m = &story.me, *peer = &story.peer;
    ReadingWire *mine = &story.me.reading;
    const ReadingWire *other = &peer->reading;
    uint64_t t = story.input.token, now = campaign->now, clock = callback_now();
    bool fresh = recent(now, story.rx, 650);
    if (!t || !campaign->world || !campaign->self || !campaign->state
        || campaign->state->gate != GATE_INACTIVE || !m->focus || !peer->focus || m->film
        || peer->film || (m->down && peer->down) || field_action(m->plan.kind)
        || field_action(peer->plan.kind)) {
        reading_reset();
        return;
    }
    if (!fresh) {
        /* Retire the reader on its normal deadline. A manual pause
           already held on this map has a separate lifetime: do not
           leak live steps after Back, before the disconnect hold takes
           over. Do not start a pause or read a page from stale data. */
        if (m->pause && story.pause_token && atomic_load(&b->armed) == t
            && atomic_load(&b->hold) == t && atomic_load(&b->world) == campaign->self->world
            && atomic_load(&b->pilot) == campaign->self->actor
            && recent(now, story.rx, DUO_HICCUP)) {
            if (mine->page)
                story.urgent = true;
            *mine = (ReadingWire){0};
            *w = (ReadingWork){.tag = w->tag};
            atomic_store(&b->deadline, clock + 390);
            atomic_store(&b->until, clock + 330);
        } else
            reading_reset();
        return;
    }
    atomic_store(&b->world, campaign->self->world);
    atomic_store(&b->pilot, campaign->self->actor);
    atomic_store(&b->deadline, clock + 390);
    atomic_store(&b->armed, t);
    uint64_t at = atomic_load(&b->sampled_at), obs = atomic_load(&b->sample);
    bool observed = (obs >> READ_SAMPLE_BITS) == t && recent(clock, at, 310);
    uint16_t local = observed ? (uint16_t)(obs & 3) : 0;
    /* A manual menu can temporarily cover the named layer. Its ticket
       does not own the reading visit. Never drop the independent map
       hold or re-run the 90 ms arrival window when Esc/Start changes.
       Keep a previously observed local panel through the overlap; only
       a new sample after uncovering can dismiss it normally. Limit stale
       samples to the same age as the ordinary reader. No new visit can
       be inferred from a pause ticket, an input, or a remote reader. */
    /* A native menu can win the race against either pause packet. */
    bool menu = m->pause || peer->pause || atomic_load(&control.held) == STORY_CAMPAIGN
                || (observed && !local && (obs & READ_SAMPLE_STOP));
    if (menu && (w->local || local)) {
        if (!w->covered)
            trace(campaign, "story.read-cover", m->live, 1, w->local ? w->local : local);
        w->covered = true;
        w->uncovered = 0;
    } else if (w->covered) {
        if (!w->uncovered)
            w->uncovered = clock;
        if ((observed && at > w->uncovered) || !recent(clock, w->uncovered, 310)) {
            trace(campaign, "story.read-cover", m->live, observed && at > w->uncovered ? 2 : 3,
                  local);
            w->covered = false;
            w->uncovered = 0;
        }
    }
    if (w->covered && !local)
        local = w->local;
    uint16_t state = read_kind(other->page);
    bool remote = open_page(state);
    bool peer_ready = state == READ_CLOCK || state == READ_DONE;
    uint8_t theirs = read_tag(other->page);
    unsigned mine_at = campaign->host ? 0 : 3, peer_at = 3 - mine_at;
    unsigned own = (w->tag >> mine_at) & 7u, known = (w->tag >> peer_at) & 7u;
    unsigned reported = (theirs >> peer_at) & 7u;
    /* A 2-frame dialog can disappear between two reports. A fresh
       closed visit also needs a receipt; don't wait for an opener we
       can no longer receive. The transport already orders peer.seq. */
    bool new_close = peer_ready && reported && reported != known;
    if (local && !w->local)
        own = own % 7u + 1;
    if ((remote || new_close) && reported)
        known = reported;
    w->tag = (uint8_t)((own << mine_at) | (known << peer_at));
    uint16_t previous = mine->page, page = 0;
    /* Positive, local, bounded time observations only. A missing or
       respawned timer owner isn't zero. No time is copied into the game. */
    mine->left = 0;
    const MomentSpan *span = moment_span(area);
    if (span->limit) {
        uintptr_t owner;
        float left;
        if (countdown_value(campaign, span, &owner, &left) && left > 0.f && left <= 601.f)
            mine->left = (uint16_t)(1 + lroundf(left * 100.f));
    }
    if (local != w->local) {
        trace(campaign, "story.reader", m->live, local, mine->left);
        w->local = (uint8_t)local;
    }
    if (!remote)
        w->remote = 0;
    else if (!w->remote)
        w->remote = now;
    if (local || remote || new_close) {
        if (!w->began)
            w->began = now;
        if (local)
            w->saw = true;
        w->ends = w->after = w->release = 0;
        w->contact = now;
    }
    bool active = w->began != 0;
    bool paired_clock = tc_time_ok(campaign->showtime, now);
    uint16_t ready = paired_clock ? READ_CLOCK : READ_DONE;
    if (active) {
        page = (uint16_t)((w->tag << 3) | (local ? local : ready));
        bool matched = theirs == w->tag && w->tag;
        if (!local && !remote && !w->ends) {
            uint16_t exit = 0;
            if (campaign->host && peer_ready && matched) {
                uint16_t at = state == READ_CLOCK ? tc_presentation(campaign->showtime, now) : 0;
                exit = read_go(w->tag, at);
            } else if (!campaign->host && state == READ_RESUME && matched)
                exit = other->page;
            /* No reply to a very short panel? Never deadlock a closed
               page. This timeout does not apply to an active reader. */
            if (exit || !recent(now, w->contact, 1100)) {
                unsigned lag = read_delay(campaign->showtime, now, exit);
                int delta =
                    mine->left && other->left ? ((int)other->left - (int)mine->left) * 10 : 0;
                /* Only the clock which actually ran ahead needs a
                   slightly longer pause. No unlimited catch-up or
                   extrapolation across a timer restart. */
                unsigned trim = exit && delta > 24 && delta <= 320 ? (unsigned)delta : 0;
                w->ends = now + lag + trim;
                w->release = campaign->host ? exit : 0;
                trace(campaign, "story.read-exit", m->live, delta, lag + trim);
                story.urgent = true;
            }
        }
        if (w->ends && now >= w->ends) {
            active = false;
            page = 0;
            w->after = now;
            w->began = w->contact = w->ends = 0;
            w->saw = false;
            story.urgent = true;
        }
    }
    if (campaign->host && w->release && (active || recent(now, w->after, 990)))
        page = w->release;
    if (previous != page) {
        mine->page = page;
        story.urgent = true;
    }
    /* Allow the same replicated pickup to open the second native page
       first. If only one copy actually has a panel, also stop the other
       copy. A closed reader never has to reopen or send a manual vote. */
    bool hold = active && (w->saw || !remote || !recent(now, w->remote, 90));
    w->waiting = hold;
    pace_tick(campaign, &w->pace, clock, atomic_exchange(&b->step_time, 0),
              observed && !active && !menu && !w->covered && !m->down && !peer->down
                  && !story.departure.hold && campaign->engine && campaign->synced);
    uint64_t span_ms = 330;
    /* Stop the simulation on receipt, even if AC6 is still showing a
       different UI and can't open the partner's menu. Two independent
       owners: neither ending the read nor closing Esc cancels the other. */
    bool pause = m->pause && story.pause_token;
    if (!pause && w->ends && w->ends > now && w->ends - now < span_ms)
        span_ms = w->ends - now;
    atomic_store(&b->until, (hold || pause) ? clock + span_ms : 0);
    atomic_store(&b->hold, (hold || pause) ? t : 0);
    if (hold && !local && remote && !recent(now, w->began, 200))
        say("Waiting for your wingmate to finish reading.");
    if (span->limit && mine->left && other->left && !recent(now, w->logged, 2500)) {
        trace(campaign, "story.timer", m->live, mine->left, other->left);
        w->logged = now;
    }
    if (!recent(now, w->diag, 2600)) {
        uint32_t calls = atomic_exchange(&b->calls, 0), native = atomic_exchange(&b->native, 0);
        uint32_t loans = atomic_exchange(&b->loans, 0), stopped = atomic_exchange(&b->stopped, 0);
        uint32_t missed = atomic_exchange(&b->bypassed, 0);
        if (active || calls || native)
            trace(campaign, "story.reading", calls, native, observed);
        if (loans || missed)
            trace(campaign, "story.read-hold", loans, stopped, missed);
        w->diag = now;
    }
}
#endif
