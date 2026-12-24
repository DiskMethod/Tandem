#ifndef TANDEM_STORY_WAVE_TICK_H
#define TANDEM_STORY_WAVE_TICK_H

/* Never wait for a wave or claim a kill. Independently witnessed original
   orders get a short lease. The other side must see *this* pilot's call,
   then independently see a matching, living body. One retry at most, on
   the same local incarnation, after two distinct peer receipts. */
enum { WAVE_TTL = 5200, WAVE_CONFIRM = 340, WAVE_POLL = 85, WAVE_BUDGET = 4 };

static void wave_detail(const Campaign *campaign, const char *tag, const WaveRule *r,
                        const WaveArm *arm, unsigned why) {
    int64_t site = ((int64_t)r->event << 16) | (r->slot << 8) | r->pc;
    trace(campaign, tag, story.me.live, site,
          ((int64_t)r->verb << 32) | ((int64_t)arm->placement << 8) | why);
}

static void wave_clear(WaveWire *w, unsigned j, uint64_t mask) {
    w->called[j] &= ~mask;
    w->observed[j] &= ~mask;
    w->echo[j] &= ~mask;
}

static void wave_suspend(void) {
    const WaveSpan *s = wave_span(story_map(story.input.mission));
    if (s)
        for (unsigned i = 0; i < s->length; i++) {
            story.input.waves.row[i].echo = 0;
            story.input.waves.row[i].first = 0;
        }
    WaveOverflow *extra = &story.input.waves.extra;
    memset(extra->local, 0, sizeof(extra->local));
    extra->received = 0; /* keep the high-water marks through suspension */
    story.me.waves = (WaveWire){0};
}

static bool wave_candidate(const WaveCheck *t, const WaveWire *other, uint32_t seq, unsigned i,
                           uint64_t now) {
    return !t->closed && !t->matched && !t->attempt && t->first && t->echo && seq != t->echo
           && (other->echo[i / 64] & (UINT64_C(1) << (i % 64)))
           && !recent(now, t->first, WAVE_CONFIRM) && !recent(now, t->last, WAVE_POLL);
}

static void wave_tick(const Campaign *campaign, const Area *area) {
    const WaveSpan *s = wave_span(area);
    if (!s || !s->length)
        return;
    StoryFrame *local = &story.me, *peer = &story.peer;
    /* A short receive gap revokes the remote half of the decision, not
       the observations we continue to make on our own engine thread.
       No incoming evidence or outgoing echo can authorize a repair
       while quiet. Resumption needs two new, distinct sequences. */
    bool fresh = recent(campaign->now, story.rx, WAVE_FRESH_MS);
    WaveWork *in = &story.input.waves;
    WaveOverflow *extra = &in->extra;
    bool wider = fresh && extra->received && recent(campaign->now, extra->received, WAVE_FRESH_MS);
    WaveReader *reader = &bridge.waves;
    uint64_t token = story.input.token, now = callback_now();
    bool ready = campaign->engine && campaign->world && campaign->synced && campaign->guest
                 && local->focus && peer->focus && !local->film && !peer->film && !local->pause
                 && !peer->pause && !local->retry && !peer->retry && !(local->down && peer->down)
                 && recent(campaign->now, story.rx, DUO_HICCUP)
                 && campaign->action != CAMPAIGN_DECLINE && !field_action(local->plan.kind)
                 && !field_action(peer->plan.kind);
    if (!ready || atomic_load(&bridge.active) != token) {
        wave_suspend();
        return;
    }
    if (!fresh)
        memset(local->waves.echo, 0, sizeof(local->waves.echo));
    if (!wider) {
        extra->received = 0;
        for (unsigned q = 0; q < wave_tail(s); q++)
            memset(extra->local[q].echo, 0, sizeof(extra->local[q].echo));
    }
    if (atomic_load(&reader->writers)) {
        wave_suspend();
        return;
    }
    uint64_t refused = atomic_load(&reader->refused);
    if (refused >> 24 == token && refused != in->blocked) {
        in->blocked = refused;
        const WaveRule *r = &wave_rules[(uint16_t)refused - 1];
        trace(campaign, "story.wave-veto", local->live, (r->event << 16) | (r->slot << 8) | r->pc,
              (refused >> 16) & 255);
    }
    /* Four probes share one native request. A single round robin can
       repeatedly give the request to the first of the same four rows,
       deferring its siblings for another whole circuit. Give one due
       candidate the first probe, rotate that choice independently,
       and keep at least three probes for ordinary sampling. This is an
       ordering hint only; ownership, time and receipts are checked below. */
    unsigned work = 0, start = in->cursor, preferred = s->length;
    for (unsigned scan = 0; scan < s->length; scan++) {
        unsigned i = (in->dispatch + scan) % s->length;
        WavePeer seen = wave_remote(peer, extra, i / WAVE_PAGE, fresh, wider);
        if (wave_candidate(in->row + i, seen.wire, seen.seq, i % WAVE_PAGE, now)) {
            preferred = i;
            in->dispatch = (i + 1) % s->length;
            break;
        }
    }
    bool wrote = false;
    for (unsigned step = 0; step <= s->length; step++) {
        unsigned i = step ? (start + step - 1) % s->length : preferred;
        if (i >= s->length || (step && i == preferred))
            continue;
        unsigned page = i / WAVE_PAGE, j = (i % WAVE_PAGE) / 64;
        WaveWire *w = page ? &extra->local[page - 1] : &local->waves;
        WavePeer seen = wave_remote(peer, extra, page, fresh, wider);
        const WaveWire *other = seen.wire;
        uint64_t mask = UINT64_C(1) << (i % 64);
        const WaveArm *arm = &wave_arms[s->base + i];
        const WaveRule *r = wave_rules + arm->rule;
        WaveCheck *t = in->row + i;
        const _Atomic(uint64_t) *last = &reader->newest[arm->target][wave_field(r->verb)];
        uint64_t serial = wave_stamp(token, i);
        if (t->closed || atomic_load(last) != serial) {
            /* A fresh host order may precede its local counterpart.
               Only nominate its compiled placement for discovery.
               Without a real local call there is no order permit. */
            if (!campaign->host && !t->closed && !atomic_load(last) && campaign->interest
                && (other->called[j] & mask) && !recent(now, t->requested, 240)) {
                campaign->interest(campaign, r->subject, arm->placement, WORLD_PREPARE);
                t->requested = now;
            }
            wave_clear(w, j, mask);
            continue;
        }
        uint64_t since = atomic_load(&reader->at[arm->rule - s->first]);
        if (t->matched && (other->observed[j] & mask))
            t->met = 1;
        if (!recent(now, since, WAVE_TTL)) {
            if (t->last && !t->met) {
                wave_detail(campaign, "story.wave-gap", r, arm, t->matched ? 0 : t->why);
                ++in->expired;
            }
            t->closed = 1;
            wave_clear(w, j, mask);
            continue;
        }
        /* Both have already reported success. Neither is now eligible
           for repair. Keep historical evidence on the heartbeats until
           expiry, even after a packet gap. Only the live echo can authorize
           a retry; a historical observation by itself never can. */
        if (t->settled) {
            w->called[j] |= mask;
            w->observed[j] |= mask;
            if (!recent(now, t->settled, 330))
                w->echo[j] &= ~mask;
            continue;
        }
        if (t->met && (w->echo[j] & other->echo[j] & mask)) {
            t->settled = now;
            continue;
        }
        w->called[j] |= mask;
        /* Do not leave an old healthy receipt asserted through a long
           budget stall, a cinematic, or a fade. Echo only on fresh read. */
        if (!recent(now, t->last, 330)) {
            w->observed[j] &= ~mask;
            w->echo[j] &= ~mask;
        }
        if (!(other->called[j] & mask))
            w->echo[j] &= ~mask;
        if (!(other->echo[j] & mask))
            t->echo = 0;
        else if (t->first && !t->echo)
            t->echo = seen.seq;
        if (work >= WAVE_BUDGET || recent(now, t->last, WAVE_POLL))
            continue;
        ++work;
        if (step)
            in->cursor = (i + 1) % s->length;
        bool retry = !wrote && wave_candidate(t, other, seen.seq, i % WAVE_PAGE, now);
        if (retry && !sc_wave_retry(campaign, r, arm, i))
            retry = false;
        t->last = now;
        WOrder order = {arm->placement, r->subject, r->verb, r->value, r->duration};
        WOrderPermit permit = {&bridge.active, last, &reader->writers, token, serial};
        bool echo = (other->echo[j] & mask) != 0;
        if (echo && !t->echo)
            t->echo = seen.seq;
        enum WOrderStatus state = world_order(campaign, &order, &t->owner, retry ? &permit : NULL);
        if (state == WO_SENT) {
            t->attempt = now;
            wrote = true;
            ++in->issued;
            wave_detail(campaign, "story.wave-request", r, arm, state);
        }
        if (!order_current(&permit)) {
            wave_clear(w, j, mask);
            continue;
        }
        t->why = (uint8_t)state;
        if (campaign->interest
            && (state == WO_WAIT || state == WO_ABSENT || state == WO_LOADING
                || state == WO_UNBOUND)
            && !recent(now, t->requested, 170)) {
            campaign->interest(campaign, r->subject, arm->placement,
                               (other->observed[j] & mask) ? WORLD_RECONCILE : WORLD_ACTIVATION);
            t->requested = now;
        }
        if (state == WO_MATCH) {
            /* Both sides have already observed a match once met is set.
               A scan-budget gap can drop a live echo, but can never make a
               previously matched member eligible for another correction. */
            if (!t->met && (other->called[j] & mask) && !(other->observed[j] & mask))
                sc_wave_match(campaign, r, arm, i);
            if (!t->matched) {
                if (campaign->attention
                    && ((r->verb == WO_AI && r->value) || (r->verb == WO_SHOW && r->value)
                        || r->verb == WO_PATROL || r->verb == WO_POINT))
                    campaign->attention(campaign, r->subject, arm->placement);
                if (t->attempt) {
                    ++in->confirmed;
                    wave_detail(campaign, "story.wave-confirm", r, arm, state);
                } else
                    ++in->native;
                t->matched = 1;
            }
            w->observed[j] |= mask;
            if (other->called[j] & mask)
                w->echo[j] |= mask;
            if (other->observed[j] & mask)
                t->met = 1;
            continue;
        }
        w->observed[j] &= ~mask;
        w->echo[j] &= ~mask;
        if (state == WO_RETIRED || state == WO_DENIED || t->matched) {
            /* Once a correct body departs it is never reset to its old
               order. A successful call is not a standing objective. */
            t->closed = 1;
            w->called[j] &= ~mask;
            continue;
        }
        if (state == WO_DIFFERENT) {
            if (!t->first)
                t->first = now;
        } else {
            t->first = 0;
            t->echo = 0;
        }
    }
    uint64_t report = ((uint64_t)in->native << 48) | ((uint64_t)in->issued << 32)
                      | ((uint64_t)in->confirmed << 16) | in->expired;
    if (in->report != report) {
        in->report = report;
        trace(campaign, "story.waves", local->live, in->native, report & UINT64_C(0xffffffffffff));
    }
}
#endif
