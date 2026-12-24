#ifndef TANDEM_WORLD_VIEWER_H
#define TANDEM_WORLD_VIEWER_H

/* Explain a player's observation without sampling any extra game memory.
   Count existing decisions only. One observation isn't one rendered frame;
   "guided" means the local physics consumer was recently confirmed. */
enum { WM_WINDOW = 2000, WM_FOCUS = 8, WM_DRIVERS = 4 };

_Static_assert(WORLD_MARK_LIMIT == 5 * WM_FOCUS + 8 * WM_DRIVERS + WORLD_BIND_MARKS
                   && W_MAX < 65532,
               "viewer mark bounds");

static unsigned wm_clip(uint64_t n, unsigned high) {
    return n > high ? high : (unsigned)n;
}

static uint32_t wm_life(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_cached(i);
    if (track->terminal || track->inert || !track->life)
        return 0;
    if (campaign->host)
        return track->sent && (track->phase & W_ACTIVE) ? track->life : 0;
    const WFrame *frame = &w_received(i)->latest;
    return track->bound_to == frame->lifetime && (frame->flags & W_ACTIVE) ? track->bound_to : 0;
}

static void wm_select(const Campaign *campaign, unsigned i) {
    WTrack *track = w_track(i);
    uint32_t life = wm_life(campaign, i);
    track->pace.meter = 0;
    if (!life)
        return;
    WFrontLog *pick = ws.front;
    for (unsigned j = 0; j < W_COUNT(ws.front); j++) {
        WFrontLog *q = ws.front + j;
        if (q->index == i && q->life == life && q->local == track->life) {
            pick = q;
            break;
        }
        if (q->at < pick->at)
            pick = q;
    }
    if (pick->index != i || pick->life != life || pick->local != track->life
        || !w_recent(campaign->now, pick->at, 500))
        *pick = (WFrontLog){.index = i, .life = life, .local = track->life};
    if (!w_recent(campaign->now, pick->current.start, WM_WINDOW - 1)) {
        pick->prior = pick->current;
        pick->current = (WFrontSpan){.start = campaign->now};
    }
    pick->at = campaign->now;
    const int32_t *me = campaign->state->xyz1000, *peer = campaign->peer_xyz;
    pick->host_sq = (float)w_distance(track->pace.position, campaign->host ? me : peer);
    pick->wing_sq = (float)w_distance(track->pace.position, campaign->host ? peer : me);
    track->pace.meter = (uint8_t)(1 + (pick - ws.front));
    WFrontSpan *v = &pick->current;
    v->sense |= track->play.interest;
    if (track->play.level) {
        v->level = track->play.level;
        v->limited |= !ws.audience.room;
    }
    if (campaign->host)
        return;
    /* One latest-step witness per observed update, not a frame counter
       or an assumption that an offered goal actually ran. */
    uint64_t used = atomic_load(&steering.used_at[i]);
    if (!w_recent(campaign->now, used, 90) || used < track->bound || used == pick->read_at
        || atomic_load(&steering.observed[i])
               != (((uint64_t)atomic_load(&w_revision) << 32) | atomic_load(&steering.version[i])))
        return;
    unsigned word = atomic_load(&steering.timing[i]);
    if (atomic_load(&steering.used_at[i]) != used || v->steps == UINT16_MAX)
        return;
    pick->read_at = used;
    unsigned lag = word >> 24, dry = word & 255, measured = (word >> 8) & 255,
             aligned = (word >> 16) & 1;
    ++v->steps;
    v->joined += !!measured;
    v->aligned += aligned;
    v->dry += dry > measured;
    if (lag > v->phase_ms)
        v->phase_ms = (uint8_t)lag;
    if (dry > v->short_ms)
        v->short_ms = (uint8_t)dry;
}

static WFrontSpan *wm_current(const Campaign *campaign, const WTrack *track) {
    if (!track->pace.meter)
        return NULL;
    WFrontLog *q = ws.front + track->pace.meter - 1;
    return q->at == campaign->now && track == w_cached(q->index) && q->local == track->life
                   && q->life == wm_life(campaign, q->index)
               ? &q->current
               : NULL;
}

static void wm_gap(uint16_t *out, uint64_t now, uint64_t last) {
    if (w_recent(now, last, WM_WINDOW * 2 - 1) && now - last > *out)
        *out = (uint16_t)wm_clip(now - last, 1023);
}

static void wm_pose(const Campaign *campaign, const WTrack *track, bool confirmed, bool reset) {
    WFrontSpan *v = wm_current(campaign, track);
    if (!v)
        return;
    if (v->poses < UINT16_MAX) {
        v->poses++;
        v->guided += confirmed;
        v->resets += reset;
    }
    wm_gap(&v->pose_gap, campaign->now, track->last_motion);
}

/* Compare the body that AC6 actually returned on the NEXT visit with
   the curve on that same clock. This is pre-correction on both visits,
   not the destination we sent, renderer output or animation playback.
   Only compare adjacent samples of the same verified life. */
static void wm_travel(const Campaign *campaign, const WTrack *track, const float *body,
                      const float *curve) {
    WFrontSpan *v = wm_current(campaign, track);
    if (!v)
        return;
    WFrontLog *q = ws.front + track->pace.meter - 1;
    if (q->prior_at && campaign->now > q->prior_at && campaign->now - q->prior_at <= 50
        && v->travel < UINT16_MAX) {
        double wanted = 0, moved = 0, dot = 0;
        for (unsigned j = 0; j < 3; j++) {
            double a = (double)curve[j] - q->prior_curve[j], b = (double)body[j] - q->prior_body[j];
            wanted += a * a;
            moved += b * b;
            dot += a * b;
        }
        if (wanted >= .1 * .1 && wanted <= 12. * 12.) {
            ++v->travel;
            if (moved < .01 * .01)
                ++v->stationary;
            else if (dot < 0)
                ++v->opposite;
            if (moved > 2.5 * 2.5 && moved > 4. * wanted)
                ++v->skipped;
        }
    }
    memcpy(q->prior_curve, curve, sizeof q->prior_curve);
    memcpy(q->prior_body, body, sizeof q->prior_body);
    q->prior_at = campaign->now;
}

static void wm_offer(const Campaign *campaign, unsigned i, unsigned bits, unsigned delay,
                     bool clipped, bool direction, double gap) {
    WTrack *track = w_track(i);
    WFrontSpan *v = wm_current(campaign, track);
    if (!v || v->offered == UINT16_MAX)
        return;
    ++v->offered;
    v->clipped += clipped;
    v->gait += !!(bits & WD_GAIT_SEEN);
    v->stock += !!(bits & WD_STOCK_SEEN);
    v->directions += direction;
    v->updates += !!(bits & WD_UPDATE_SEEN);
    if (delay > v->reserve)
        v->reserve = (uint8_t)delay;
    if (!track->pace.priority)
        v->outer = true;
    /* Squared distance already computed for the correction gate;
       never report a world coordinate. Quantize only new maxima. */
    if (gap * 1.e6 > (double)v->peak * v->peak && gap <= 25. * 25.)
        v->peak = (uint16_t)lround(1000. * sqrt(gap));
}

static uint64_t wm_sum(unsigned a, unsigned b) {
    return wm_clip(a + b, 1023);
}

static uint64_t wm_dist(float square) {
    return !(square >= 0 && square < 4095.f * 4095.f) ? 4095 : (uint64_t)sqrtf(square);
}

/* A pilot often marks a hitch after the attack or the explosion.
   The live F9 list must not pretend a retired actor is still on screen.
   Finish its existing, bounded sample instead, keyed by the host's life.
   Nothing is read from game memory or from the wire after that death. */
static void wm_departed(const Campaign *campaign, unsigned index, const WFrame *frame) {
    if (index >= W_MAX || !campaign->report || frame->health || !frame->lifetime
        || !(frame->flags & (W_DRAINED | W_DEFEAT)) || (frame->flags & W_HIDDEN))
        return;
    WTrack *track = w_track(index);
    if (!track->life || frame->lifetime != (campaign->host ? track->life : track->bound_to)
        || track->last_summary == frame->lifetime)
        return;
    track->last_summary = frame->lifetime;
    for (unsigned j = 0; j < W_COUNT(ws.front); j++) {
        const WFrontLog *q = ws.front + j;
        if (q->index != index || q->life != frame->lifetime || q->local != track->life
            || !w_recent(campaign->now, q->at, 3999))
            continue;
        const WFrontSpan *p = &q->current;
        WFrontSpan b =
            w_recent(q->at, q->prior.start, WM_WINDOW * 2 - 1) ? q->prior : (WFrontSpan){0};
        uint64_t gap = p->pose_gap > b.pose_gap ? p->pose_gap : b.pose_gap;
        uint64_t span = q->at - (b.start ? b.start : p->start);
        uint64_t packed = wm_sum(p->poses, b.poses) | (wm_sum(p->guided, b.guided) << 10)
                          | (wm_sum(p->resets, b.resets) << 20) | (gap << 30)
                          | ((campaign->now - q->at) / 4 << 40) | (span << 50);
        campaign->report("npc.motion-end", index, frame->lifetime, (int64_t)packed);
        return;
    }
}

static bool wm_markable(const Campaign *campaign, unsigned j) {
    const WFrontLog *q = ws.front + j;
    if (!q->life || !q->at || q->index >= W_MAX)
        return false;
    const WTrack *track = w_cached(q->index);
    return q->local == track->life && track->seen == ws.sweep
           && wm_life(campaign, q->index) == q->life && track->last_summary != q->life
           && q->at >= track->bound;
}

static void od_mark(const Campaign *campaign, uint32_t marker);
static void wl_mark(const Campaign *campaign, uint32_t marker);

void world_mark(const Campaign *campaign, uint32_t marker) {
    /* This also runs on receipt of a partner's mark. Only use cached
       local scalars under the same campaign lock as world_tick. A pause
       may leave a short, explicitly aged, pre-pause sample. */
    if (!campaign || !campaign->report || !(marker & 0x7fffffffu) || !w_ready || !campaign->linked
        || !campaign->room || campaign->room != ws.room || campaign->host != ws.host
        || campaign->epoch != ws.epoch || campaign->peer_epoch != ws.peer_epoch
        || campaign->mission != ws.mission || campaign->scene != ws.scene
        || campaign->peer_scene != ws.peer_scene)
        return;
    wl_mark(campaign, marker);
    w_placement_mark(campaign, marker);
    if (!w_recent(campaign->now, ws.now, 4095))
        return;
    od_mark(campaign, marker);
    /* We often lose the entire foreground on precisely the frame
       someone marked: fresh actor motion expired before the pilot
       moved a finger. If the current selection is empty, describe
       only the last single sampled turn, explicitly marked as prior.
       Never promote or re-read it, or mix it with a current sample. */
    uint64_t turn = 0;
    for (unsigned j = 0; j < W_COUNT(ws.front); j++) {
        const WFrontLog *q = ws.front + j;
        if (!wm_markable(campaign, j))
            continue;
        const WTrack *track = w_cached(q->index);
        if (q->at == ws.now && track->pace.meter == j + 1) {
            turn = ws.now;
            break;
        }
        if (!track->pace.meter && q->at < ws.now && q->at > turn
            && w_recent(campaign->now, q->at, 600))
            turn = q->at;
    }
    if (!turn)
        return;
    unsigned count = 0;
    for (unsigned j = 0; j < W_COUNT(ws.front) && count < WM_FOCUS; j++) {
        const WFrontLog *q = ws.front + j;
        if (q->at != turn || !wm_markable(campaign, j))
            continue;
        const WTrack *t = w_cached(q->index);
        if (t->pace.meter != (turn == ws.now ? j + 1 : 0))
            continue;
        const WFrontSpan *p = &q->current;
        WFrontSpan before =
            w_recent(q->at, q->prior.start, WM_WINDOW * 2 - 1) ? q->prior : (WFrontSpan){0};
        uint64_t age = t->pace.sample && t->pace.sample <= q->at
                           ? wm_clip(q->at - t->pace.sample, 1023)
                           : 1023;
        uint64_t span = q->at - (before.start ? before.start : p->start);
        uint64_t id = ((campaign->now - q->at) << 44) | w_mark_key(q->index, q->life);
        uint64_t sample_gap = p->sample_gap > before.sample_gap ? p->sample_gap : before.sample_gap;
        uint64_t pose_gap = p->pose_gap > before.pose_gap ? p->pose_gap : before.pose_gap;
        uint64_t row = wm_dist(q->host_sq) | (wm_dist(q->wing_sq) << 12)
                       | (wm_sum(p->inspected, before.inspected) << 24)
                       | (wm_sum(p->slow, before.slow) << 34) | (sample_gap << 44)
                       | ((uint64_t)wm_clip(p->samples + before.samples, 511) << 54);
        uint64_t render = wm_sum(p->poses, before.poses) | (wm_sum(p->guided, before.guided) << 10)
                          | (wm_sum(p->resets, before.resets) << 20) | (pose_gap << 30)
                          | (age << 40) | (span << 50);
        campaign->report(turn == ws.now ? "mark.actor" : "mark.recent", marker, (int64_t)id,
                         (int64_t)row);
        campaign->report("mark.render", marker, (int64_t)id, (int64_t)render);
        if (!campaign->host && (p->offered || before.offered)) {
            uint64_t reserve = p->reserve > before.reserve ? p->reserve : before.reserve;
            uint64_t peak = p->peak > before.peak ? p->peak : before.peak;
            uint64_t drive =
                wm_sum(p->offered, before.offered) | (wm_sum(p->clipped, before.clipped) << 10)
                | (wm_sum(p->gait, before.gait) << 20) | (wm_sum(p->stock, before.stock) << 30)
                | (reserve << 40) | (peak << 47) | ((uint64_t)(p->outer || before.outer) << 62);
            campaign->report("mark.drive", marker, (int64_t)id, (int64_t)drive);
        }
        if (!campaign->host && (p->poses || before.poses)) {
            uint64_t gait = wm_sum(p->directions, before.directions)
                            | (wm_sum(p->updates, before.updates) << 10)
                            | (wm_sum(p->travel, before.travel) << 20)
                            | (wm_sum(p->stationary, before.stationary) << 30)
                            | (wm_sum(p->opposite, before.opposite) << 40)
                            | (wm_sum(p->skipped, before.skipped) << 50);
            campaign->report("mark.travel", marker, (int64_t)id, (int64_t)gait);
        }
        if (p->steps || before.steps || p->level || before.level) {
            unsigned lag = p->phase_ms > before.phase_ms ? p->phase_ms : before.phase_ms;
            unsigned dry = p->short_ms > before.short_ms ? p->short_ms : before.short_ms;
            unsigned flags = p->sense | before.sense;
            uint64_t clock =
                wm_sum(p->steps, before.steps) | (wm_sum(p->joined, before.joined) << 10)
                | (wm_sum(p->aligned, before.aligned) << 20) | (wm_sum(p->dry, before.dry) << 30)
                | ((uint64_t)wm_clip(lag, 127) << 40) | ((uint64_t)wm_clip(dry, 127) << 47)
                | ((uint64_t)(flags & 31) << 54) | ((uint64_t)!!(flags & WP_LOCK) << 62)
                | ((uint64_t)(p->level ? p->level : before.level) << 59)
                | ((uint64_t)(p->limited || before.limited) << 61);
            campaign->report("mark.runway", marker, (int64_t)id, (int64_t)clock);
        }
        count++;
    }
}
#endif
