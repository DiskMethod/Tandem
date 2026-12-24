#ifndef TANDEM_WORLD_RECEIVER_H
#define TANDEM_WORLD_RECEIVER_H

/* Native consumer: in a short frame a burst can contain more
   independent bodies than the presentation loop can process in one
   step. Rank the current heads, never stash a second queue of poses.
   A key appears in exactly one list and is revalidated on use. */
enum { WR_LIMIT = 32 };

typedef struct {
    unsigned key, rank;
} WRVisit;

typedef struct {
    WRVisit next[WR_LIMIT];
    unsigned count;
} WRLine;

static void wr_insert(WRLine *line, unsigned key, unsigned rank, unsigned limit) {
    unsigned j = line->count;
    if (j == limit && line->next[j - 1].rank >= rank)
        return;
    if (j < limit)
        line->count++;
    while (j && rank > line->next[j - 1].rank) {
        if (j < limit)
            line->next[j] = line->next[j - 1];
        --j;
    }
    line->next[j] = (WRVisit){key, rank};
}

static unsigned wr_age(uint64_t now, uint64_t at) {
    return !at || at > now || now - at > W_VITAL_MS ? W_VITAL_MS : (unsigned)(now - at);
}

static void wr_process(const Campaign *campaign) {
    /* The sender can publish 8+2, 12+2 or 16+4 rows per turn. A
       40 Hz viewer limited to 12 processed 480/s, less than a busy
       60 Hz host's ~540/s. Give the receiver a smooth intermediate
       tier. No accumulated budget or unlimited catch-up after a hitch. */
    uint64_t dt = ws.post && campaign->now > ws.post ? campaign->now - ws.post : 0;
    unsigned limit = dt > 38 ? 27 : wp_visits((unsigned)dt);
    /* One display-independent estimate for this receiving world,
       not a per-actor rate inferred from skipped work or arrivals. */
    if (dt >= 6 && dt <= 46) {
        ws.step_q8 =
            ws.step_count ? (7 * ws.step_q8 + 256 * (unsigned)dt + 4) / 8 : 256 * (unsigned)dt;
        if (ws.step_count < 3)
            ++ws.step_count;
    } else if (dt > 46)
        ws.step_count = ws.step_q8 = 0;
    ws.post = campaign->now;
    WRLine ends = {0}, pending = {0}, pose = {0};
    unsigned due_count = 0;
    bool crowded = false;
    for (unsigned j = 0; j < ws.units; j++) {
        unsigned i = ws.active[(ws.cursor + j) % ws.units];
        WTrack *track = w_track(i);
        WRemote *remote = w_remote(i);
        if (!remote->frame || remote->when < track->bound || !wl_usable(i, remote)
            || (remote->latest.lifetime <= track->blocked_life && !wl_ready(campaign, i, remote)))
            continue;
        if (!w_recent(campaign->now, remote->when, W_VITAL_MS)) {
            if (track->terminal_due) {
                track->terminal_due = 0;
                ++ws.declined;
            }
            continue;
        }
        bool due = w_due(campaign, track, remote);
        if (remote->frame > track->last_frame || due) {
            if (track->sampled == campaign->now
                || (!due && track->attempted == remote->frame
                    && w_recent(campaign->now, track->sampled, 60)))
                continue;
            bool terminal =
                (remote->latest.flags == W_DRAINED && track->set_zero != remote->latest.lifetime)
                || ((remote->latest.flags & W_DEFEAT)
                    && track->bar_defeat != remote->latest.lifetime);
            /* Expired, incompatible or unbound rows must not keep an
               old timestamp as a permanent admission pass. Give them
               credit since the most recent attempt. For healthy rows,
               age the applied data, not the latest overwriting packet. */
            unsigned age = wr_age(campaign->now, track->sampled);
            if (terminal)
                wr_insert(&ends, i, age, limit);
            else {
                bool failed = track->attempted && track->attempted != track->last_frame;
                unsigned priority = failed                 ? 0
                                    : track->pace.priority ? 1000
                                    : track->pace.nearby   ? 500
                                    : track->play.level    ? 390
                                                           : 0;
                unsigned oldest =
                    failed || !track->authority ? age : wr_age(campaign->now, track->authority);
                if (!failed && priority < 680 && w_alerted(campaign, i)
                    && (track->authority < ws.alert[i] || !track->bound_to))
                    priority = 680;
                if (!failed && track->blocked_life == remote->latest.lifetime)
                    priority = 1190;
                if (!failed && track->play.level && oldest + dt > 82)
                    priority = 1010;
                if (!failed && oldest + dt > OD_LAG * 2 / 3
                    && ob_waiting(campaign, i, track, remote))
                    priority = 1030;
                if (!failed && priority < 1130) {
                    uint32_t need = ct_wanted(campaign, i);
                    if (need && remote->frame >= need)
                        priority = 1130;
                }
                if (!failed && ag_urgent(campaign, track, remote))
                    priority = 1250;
                if (!failed && track->last_frame && remote->vital_edge > track->last_frame)
                    priority = 1550;
                if (!failed && track->authority && oldest >= 180) {
                    ++due_count;
                    if (oldest >= 245)
                        crowded = true;
                    /* Reserve a final 50 ms before authority expires;
                       old bodies must still outrank the display lane. */
                    if (oldest >= W_AUTH_MS - 50 && priority < 1100)
                        priority = 1100;
                }
                wr_insert(&pending, i, oldest + priority, WR_LIMIT);
            }
            continue;
        }
        bool armor = ag_service(campaign, track, remote);
        if (!armor && (remote->latest.flags & (W_DRAINED | W_SETTLING))) {
            if (wg_draining(&remote->glide, campaign->now)
                && !w_pose_early(track, campaign->now, true)
                && w_recent(campaign->now, w_motion_at(remote), 105)
                && w_fall_window(campaign, i, track))
                wr_insert(&pose, i, wr_age(campaign->now, track->last_motion), limit);
            continue;
        }
        if (!armor
            && (track->last_motion == campaign->now || !(remote->latest.flags & W_ACTIVE)
                || !w_recent(campaign->now, w_motion_at(remote), W_POSE_MS)))
            continue;
        bool gauge = remote->gauge > track->last_gauge && ct_integrated(track, remote)
                     && ct_prepared(track, remote, remote->impact.frame)
                     && remote->impact.lifetime == remote->latest.lifetime
                     && w_recent(campaign->now, remote->gauge_time, W_POSE_MS);
        if (!armor && !gauge
            && (!remote->before || w_pose_early(track, campaign->now, false)
                || !w_recent(campaign->now, w_motion_at(remote),
                             track->pace.nearby || track->play.level ? 74 : 55)
                || (!wg_draining(&remote->glide, campaign->now)
                    && !memcmp(remote->latest.point, remote->previous.point,
                               sizeof(remote->latest.point))
                    && !memcmp(remote->latest.rotation, remote->previous.rotation,
                               sizeof(remote->latest.rotation)))))
            continue;
        unsigned rank = armor || gauge         ? 2000
                        : track->pace.priority ? 1000
                        : track->pace.nearby   ? 500
                        : track->play.level    ? 390
                                               : 0;
        /* Save the ranked candidates, not just today's base budget.
           Otherwise the additional visits below cannot be used when
           this turn has only interpolators and no new packets. */
        wr_insert(&pose, i, rank + wr_age(campaign->now, track->last_motion), WR_LIMIT);
    }
    /* A low-rate client gets three extra places only if a complete
       batch of established bodies is already close to the pose limit.
       Do not spend extra reads on first discovery or a wave of deaths. */
    if (limit > 24 && (due_count < limit || ends.count))
        limit = 24;
    /* Two catch-up visits only for a real backlog with aging
       authority. No blanket increase to the receiver ceiling. */
    if (crowded && !ends.count && pending.count > limit && limit < 24)
        limit += 2;
    unsigned extra = wp_additional(&ws.audience);
    if (extra && !ends.count && pending.count + pose.count > limit && limit < WR_LIMIT) {
        if (extra > WR_LIMIT - limit)
            extra = WR_LIMIT - limit;
        unsigned due = pending.count + pose.count - limit;
        if (extra > due)
            extra = due;
        limit += extra;
        ws.audience.extra += extra;
    }
    /* Drain and terminal work first, with a quarter reserved for
       ordinary changes. Redistribute unused slots, then evaluate the
       nearest still-moving interpolators before distant ones. */
    if (!ends.count && limit > 1)
        limit -= wl_recheck(campaign);
    unsigned work = 0, first = limit - limit / 4;
    if (first > ends.count)
        first = ends.count;
    for (unsigned round = 0; round < 4 && work < limit; round++) {
        const WRLine *list = round == 1 ? &pending : round == 3 ? &pose : &ends;
        unsigned stop = round == 0 ? first : list->count;
        for (unsigned k = round == 2 ? first : 0; k < stop && work < limit; k++) {
            unsigned i = list->next[k].key;
            if (list != &pose) {
                WTrack *s = w_track(i);
                s->sampled = campaign->now;
                s->attempted = w_remote(i)->frame;
            }
            w_consume(campaign, i);
            work++;
        }
    }
    ws.cursor = (ws.cursor + (work ? work : 1u)) % ws.units;
}
#endif
