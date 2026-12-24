/* A camera loan alone leaves streaming centered on the wreck. Keep the
   hidden, disabled primary in the survivor's part of the same physical
   map. This has no AP, checkpoint, control or script authority. */
enum {
    STREAM_DELAY_MS = 320,
    STREAM_SAMPLE_MS = 185,
    STREAM_COOLDOWN_MS = 1800,
    STREAM_READBACK_MS = 600,
    STREAM_RANGE_MM = 140000,
    BOARD_RANGE_MM = 48000
};

static void stream_result(const Campaign *c, int reason, unsigned distance) {
    StreamAnchor *s = &arrival.stream;
    if (!c->report
        || (reason < 0 && s->reported && c->now >= s->reported && c->now - s->reported < 3800))
        return;
    s->reported = c->now;
    c->report("pilot.stream", c->mission, reason, distance);
}

/* Only use a visited spot or the near side of a clear patch. A new
   anchor must not scout ahead of the surviving pilot. */
static bool behind_survivor(const Campaign *c, const int32_t spot[3]) {
    double advance = 0;
    for (unsigned i = 0; i < 3; ++i) {
        double live = c->state->candidate_xyz[i];
        advance += (live - c->state->xyz1000[i]) * (spot[i] - live);
    }
    return advance <= 0;
}

void player_spectator(const Campaign *c) {
    StreamAnchor *s = &arrival.stream;
    /* recovery_landing observes both actors this frame, before any
       world update. Do not use a previous tick's lease or a rescue. */
    if (!c || !c->down || !arrival.knockout || arrival.spent || arrival.recovery.marker
        || arrival.seen != c->now || !eligible(c) || !same_world(c) || !story_watch_live(c)) {
        s->far = 0;
        return;
    }
    uint64_t now = c->now;
    const int32_t *here = c->state->xyz1000, *live = c->state->candidate_xyz;
    double gap = fmin(tracking_gap2(here, live), tracking_gap2(here, c->peer_xyz));
    unsigned meters = (unsigned)(sqrt(gap) * .001);
    if (s->pending.when) {
        /* A deferred move is not a failed move on the next frame. If
           it never arrives, don't keep issuing it to the same body. */
        if (tracking_gap2(s->pending.at, here) < 3000. * 3000.
            && current(c, c->self->actor, c->self->physics, here)) {
            s->pending = (Footprint){0};
            stream_result(c, 2, meters);
        } else if (now >= s->pending.when && now - s->pending.when > STREAM_READBACK_MS) {
            s->pending = (Footprint){0};
            s->failed = true;
            stream_result(c, -10, meters);
        }
        return;
    }
    bool boarding = story_waiting_for_passenger(c);
    double range = boarding ? BOARD_RANGE_MM : STREAM_RANGE_MM;
    if (s->failed || gap < range * range || now < s->cooldown) {
        s->far = 0;
        return;
    }
    if (!s->far || now < s->far)
        s->far = now;
    if (now - s->far < STREAM_DELAY_MS
        || (s->checked && now >= s->checked && now - s->checked < STREAM_SAMPLE_MS))
        return;
    s->checked = now;
    if (recovery_watching(c) != arrival.knockout) {
        stream_result(c, -8, meters);
        return;
    }
    /* Marker zero precludes contact-only fallback: require the current
       map's floor, headroom, edges, lateral path and occupancy checks. */
    const Footprint *site = landing(c, &s->search, 0);
    if (!site) {
        stream_result(c, -(int)s->search.miss, meters);
        return;
    }
    GuestABI api;
    _Alignas(16) float spot[4];
    if ((s->search.source != 1 && !behind_survivor(c, site->at))
        || !prepare_move(c, site, &api, spot) || !story_watch_live(c)
        || recovery_watching(c) != arrival.knockout) {
        stream_result(c, -9, meters);
        return;
    }
    s->pending = *site;
    s->pending.when = now;
    s->cooldown = now + STREAM_COOLDOWN_MS;
    s->far = 0;
    api.position_guest(c->self->actor, spot);
    stream_result(c, boarding ? 3 : 1, meters);
}
