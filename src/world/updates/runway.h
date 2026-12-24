#ifndef TANDEM_RUNWAY_H
#define TANDEM_RUNWAY_H

/* Short-lived feedback, sent by the viewer of the replicated enemies.
   The frequency budget is independent of the combat state. A complete,
   newer snapshot replaces the previous one. Late rows cannot authorize
   movement, trigger an engine operation, or keep an actor alive. */
static bool wp_receive(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                       size_t length, uint32_t age) {
    if (!campaign->host || !header->count || header->count > WP_SLOTS
        || length != header->count * sizeof(WNeed))
        return false;
    unsigned id[WP_SLOTS];
    WNeed row[WP_SLOTS];
    bool selected = false;
    memcpy(row, src, length);
    for (unsigned j = 0; j < header->count; j++) {
        const WNeed *q = row + j;
        int i = w_find(q->key);
        if (i < 0 || !q->life || !w_slots[i] || w_proxy((unsigned)i) || w_driven[i]
            || (q->interest & ~(WP_MASK | WP_LIMITED))
            || ((q->interest & (WP_CENTER | WP_RAY)) && !(q->interest & WP_VIEW))
            || row->frame != q->frame || ((row->interest ^ q->interest) & WP_LIMITED)
            || q->reserve < WG_QUICK || q->reserve > WG_MAX_DELAY || q->frame < 6 || q->frame > 46)
            return false;
        if (!((q->interest & WP_MASK) || q->shortage) || q->shortage > WP_STARVE)
            return false;
        if (q->interest & WP_LOCK) {
            if (selected)
                return false;
            selected = true;
        }
        id[j] = (unsigned)i;
        for (unsigned k = 0; k < j; k++)
            if (id[j] == id[k])
                return false;
    }
    WAudience *u = &ws.audience;
    if (header->serial <= u->serial) {
        ++u->ignored;
        return true;
    }
    u->serial = header->serial;
    u->advised = 0;
    if (age >= WP_LEASE || !campaign->synced || (campaign->down && campaign->peer_down)) {
        ++u->ignored;
        return true;
    }
    unsigned taken = 0;
    for (unsigned j = 0; j < header->count; j++) {
        const WNeed *q = row + j;
        WTrack *track = w_track(id[j]);
        if (track->life != q->life || !track->sent || !(track->phase & W_ACTIVE) || track->terminal
            || track->inert || track->seen != ws.sweep
            || !w_recent(campaign->now, track->pace.at, W_AUTH_MS))
            continue;
        track->play.advice.serial = header->serial;
        track->play.advice.life = q->life;
        track->play.advice.flags = q->interest & WP_MASK;
        track->play.advice.frame = q->frame;
        track->play.advice.delay = q->reserve;
        track->play.advice.miss = q->shortage;
        ++taken;
    }
    if (taken) {
        u->advised = w_sample_at(campaign->now, age);
        u->accepted += taken;
        u->frame = row->frame;
        u->limited = !!(row->interest & WP_LIMITED);
    } else
        ++u->ignored;
    return true;
}

static void wp_motion(unsigned i, const WRemote *remote) {
    WPlayback *q = &w_track(i)->play;
    const WFrame *a = &remote->previous, *b = &remote->latest;
    if (!b->lifetime || q->life != b->lifetime || !(b->flags & W_ACTIVE) || !remote->glide.count) {
        *q = (WPlayback){.life = b->lifetime};
        return;
    }
    /* Two real arrivals can describe travel even if the interval was
       too long for a continuous curve. This is priority, NOT a bridge. */
    if (a->lifetime != b->lifetime || a->placement != b->placement || !(a->flags & W_ACTIVE)
        || !w_recent(w_motion_at(remote), w_prior_at(remote), W_AUTH_MS))
        return;
    double distance = 0;
    for (unsigned j = 0; j < 3; j++) {
        double d = (double)b->point[j] - a->point[j];
        distance += d * d;
    }
    if (distance >= 25. * 25. && distance < 48000. * 48000.)
        q->moved = w_motion_at(remote);
}

static bool wp_budget_ok(const Campaign *campaign) {
    return campaign->cost.mean_us && campaign->cost.queued < 20 && campaign->cost.last_us < 2300
           && campaign->cost.mean_us < 1050;
}

static void wp_begin(const Campaign *campaign) {
    WAudience *u = &ws.audience;
    u->count = u->urgent = u->selected = 0;
    u->spill = false;
    u->touched++;
    /* No banked catch-up. One expensive engine update, a queue building
       up, or a game hitch disables discretionary work for a short while. */
    if (!wp_budget_ok(campaign) || (u->turn && !w_recent(campaign->now, u->turn, 55)))
        u->throttle = campaign->now;
    u->turn = campaign->now;
    if (!w_recent(campaign->now, u->throttle, 200))
        u->room = campaign->cost.mean_us < 650 && campaign->cost.queued < 12 ? 2 : 1;
    else {
        u->room = 0;
        ++u->braked;
    }
    if (campaign->view.at == campaign->now && !campaign->host)
        u->frames++;
}

/* This is an advisory ranking only. Sample AC6's selected target point
   once per eligible guest turn (including the re-read in w_selected),
   never once per enemy. Resolve a unique existing handle locally. No
   target handle, point or camera data goes to the other machine. */
static void wp_selection(const Campaign *campaign) {
    WAudience *u = &ws.audience;
    u->selected = 0;
    if (!u->room || campaign->host || campaign->down || !campaign->view.at
        || campaign->view.at != campaign->now || !campaign->engine || !campaign->guest
        || !campaign->self || !campaign->read || !ws.units)
        return;
    int i = w_by_handle(w_selected(campaign));
    if (i < 0)
        return;
    const WTrack *track = w_track(i);
    if (!track->bound_to || track->bound_to != w_remote(i)->latest.lifetime
        || !w_recent(campaign->now, track->authority, W_POSE_MS)
        || track->ref.actor == campaign->self->actor || track->ref.actor == campaign->guest->actor
        || track->inert || track->terminal || !w_keep(&track->ref, campaign->read))
        return;
    u->selected = 1 + (unsigned)i;
}

static void wp_pressure(const Campaign *campaign, unsigned i, const WRemote *remote) {
    WPlayback *q = &w_track(i)->play;
    unsigned gap = 0;
    uint64_t used = atomic_load(&steering.used_at[i]);
    /* Only a confirmed physics step exposes how much of its goal was
       missing. Charging every offer would count unused or native work. */
    if (used != q->checked && w_recent(campaign->now, used, 90)
        && atomic_load(&steering.observed[i])
               == (((uint64_t)atomic_load(&w_revision) << 32)
                   | atomic_load(&steering.version[i]))) {
        q->checked = used;
        unsigned reading = atomic_load(&steering.timing[i]);
        gap = (reading & 255) - ((reading >> 8) & 255);
    }
    if (remote->glide.count < 2 || !w_recent(campaign->now, w_motion_at(remote), 90))
        gap = WP_STARVE;
    else if (w_recent(campaign->now, remote->glide.at, W_AUTH_MS)) {
        unsigned dry = (unsigned)(campaign->now - remote->glide.at);
        unsigned limit = wg_delay(&remote->glide);
        if (dry > limit && dry - limit > gap)
            gap = dry - limit;
    }
    if (!w_recent(campaign->now, q->pressure, 140))
        q->misses = 0;
    if (gap > 2) {
        if (gap > q->misses)
            q->misses = gap > WP_STARVE ? WP_STARVE : gap;
        q->pressure = campaign->now;
    }
    q->slack = (uint8_t)q->misses;
}

/* An actual traveler can brake to shoot, then turn around. Forgetting
   the trajectory as soon as its feet are still makes the first step
   back a placement correction. Remember ONLY eligibility for a lower
   refresh rate. No lease, curve, stationary command or receipt lasts
   any longer. An object that was always parked never gets this. */
static uint64_t wp_last_travel(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    return campaign->host ? track->pace.displaced : track->play.moved;
}

static bool wp_trackable(const Campaign *campaign, unsigned i) {
    return w_recent(campaign->now, wp_last_travel(campaign, i), WP_COOL);
}

/* Estimate a send-by interval. The fixed travel of the link already
   appears in the reconstructed playout clock. Charge only a bounded
   margin for service phase and additional jitter, not a whole RTT
   on every packet. Do not move the presentation clock to hide errors. */
static unsigned wp_interval(const Campaign *campaign, const WTrack *track) {
    const WPlayback *q = &track->play;
    unsigned gap = q->level == 1 ? 33 : q->level == 2 ? 47 : 73;
    if (q->advice.serial == ws.audience.serial && q->advice.life == track->life
        && w_recent(campaign->now, ws.audience.advised, WP_LEASE)) {
        unsigned travel =
            tc_time_ok(campaign->showtime, campaign->now) ? campaign->showtime.rtt / 10 : 0;
        if (travel > 8)
            travel = 8;
        unsigned margin = q->advice.frame / 2 + travel;
        unsigned pressure = q->slack / 3;
        if (pressure > 12)
            pressure = 12;
        if (q->interest & (WP_SHOT | WP_RAY | WP_THREAT | WP_LOCK))
            margin += 6;
        unsigned need =
            q->advice.delay > margin + pressure ? q->advice.delay - margin - pressure : 0;
        unsigned low = q->level == 1 ? 24 : q->level == 2 ? 31 : 48;
        if (need < low)
            need = low;
        if (need < gap)
            gap = need;
    }
    return gap;
}

static unsigned wp_interest(const Campaign *campaign, unsigned i, double range) {
    WTrack *track = w_track(i);
    WPlayback *q = &track->play;
    if (range > WP_MEDIUM * WP_MEDIUM)
        return 0;
    if (campaign->host) {
        if (q->advice.serial != ws.audience.serial || q->advice.life != track->life
            || !w_recent(campaign->now, ws.audience.advised, WP_LEASE)
            || !wp_trackable(campaign, i))
            return 0;
        q->slack = q->advice.miss;
        return q->advice.flags;
    }
    const WRemote *remote = w_remote(i);
    unsigned bits = wp_cone(campaign, track->pace.position);
    if (!campaign->down && ws.audience.selected == i + 1)
        bits |= WP_LOCK;
    if (!campaign->down && q->focused == track->bound_to
        && w_recent(campaign->now, q->fired, WP_HOT))
        bits |= WP_SHOT;
    if ((remote->latest.flags & W_FOCUS)
        && remote->latest.focus == (campaign->down ? W_PLAYER : W_PARTNER))
        bits |= WP_THREAT;
    if (wp_trackable(campaign, i))
        wp_pressure(campaign, i, remote);
    return bits;
}

static double wp_preference(unsigned bits) {
    return ((bits & WP_LOCK) ? 180000. : 0.) + ((bits & WP_SHOT) ? 140000. : 0.)
           + ((bits & WP_RAY) ? 80000. : 0.) + ((bits & WP_THREAT) ? 26000. : 0.)
           + ((bits & WP_CENTER) ? 48000. : 0.) + ((bits & WP_VIEW) ? 36000. : 0.);
}

/* Keep a fast crossing from losing its measured segments at 350 m.
   Allow at most one ordinary authority window of extra travel near
   the 650 m boundary (~100 m at the planner's speed ceiling). Beyond
   that, only a recent mover in view can use medium-range service. */
static bool wp_visible_run(double viewer, unsigned sense, bool moving) {
    return viewer <= WT_CLOSE * WT_CLOSE
           || (moving && viewer <= WP_MEDIUM * WP_MEDIUM
               && (viewer < (WT_CLOSE + WP_BUFFER) * (WT_CLOSE + WP_BUFFER) || (sense & WP_VIEW)));
}

/* Inspection and transmission have separate eligibility. An uncertain
   parked body can deserve an inspection without evicting a proven
   mover from the list of trajectories to maintain. */
typedef struct {
    unsigned size, total;

    struct WPSeat {
        double cost;
        unsigned key;
    } item[WP_QUEUE];
} WPQueue;

static void wp_choose(WPQueue *line, unsigned i, double price) {
    unsigned at = line->size;
    ++line->total;
    while (at && line->item[at - 1].cost > price)
        --at;
    if (at >= WP_QUEUE)
        return;
    if (line->size < WP_QUEUE)
        line->size++;
    for (unsigned j = line->size - 1; j > at; j--)
        line->item[j] = line->item[j - 1];
    line->item[at] = (struct WPSeat){price, i};
}

static void wp_admit(const Campaign *campaign, unsigned i, unsigned place) {
    WAudience *u = &ws.audience;
    WPlayback *q = &w_track(i)->play;
    /* Throttle the number of visits, not eligibility. Cutting this list
       to eight on a hitch discarded the other deadlines exactly when
       the remaining fixed budget needed to be shared most carefully. */
    if (u->count >= WP_SLOTS) {
        /* A crowded view can maintain more trajectories than it needs
           to discuss over the network. Use spare visits for deadlines,
           not a larger packet. Prefer the reported actors under load. */
        unsigned spare = u->room == 2 ? WT_SLOTS : u->room == 1 ? 2 : 0;
        if (place < WP_SLOTS + spare) {
            q->level = 3;
            q->gap = 73;
            ++u->extended;
        }
        return;
    }
    bool edge = w_distance(w_track(i)->pace.position, wt_viewer(campaign)) > WT_CLOSE * WT_CLOSE;
    q->level = edge || !w_recent(campaign->now, wp_last_travel(campaign, i), W_AUTH_MS) ? 3
               : place < 4                                                              ? 1
               : place < 8                                                              ? 2
                                                                                        : 3;
    q->gap = (uint8_t)wp_interval(campaign, w_track(i));
    u->pick[u->count++] = (uint16_t)i;
    u->targets++;
    if (q->slack >= 8) {
        u->urgent++;
        u->urgent_visits++;
    }
    u->wide += !!(q->interest & WP_VIEW);
    u->center += !!(q->interest & WP_CENTER);
    u->shots += !!(q->interest & WP_SHOT);
    u->threats += !!(q->interest & WP_THREAT);
    u->aim += !!(q->interest & WP_RAY);
    if (q->interest & WP_LOCK) {
        ++u->fcs;
        u->leading += q->level == 1;
    }
    if (campaign->host && (q->interest || q->slack))
        u->contributed++;
}

static void wp_feedback(const Campaign *campaign) {
    WAudience *u = &ws.audience;
    if (campaign->host || !campaign->engine || !campaign->world || !campaign->synced
        || !campaign->linked || !campaign->guest || (campaign->down && campaign->peer_down)
        || !campaign->send || campaign->cost.queued >= 20 || ws.step_count < 3 || !u->count
        || w_recent(campaign->now, u->sent, WP_PERIOD - 1))
        return;
    WNeeds packet = {0};
    unsigned frame = (ws.step_q8 + 128) / 256;
    if (frame < 6 || frame > 46)
        return;
    for (unsigned j = 0; j < u->count && packet.header.count < WP_SLOTS; j++) {
        unsigned i = u->pick[j];
        const WTrack *track = w_track(i);
        const WPlayback *q = &track->play;
        const WRemote *remote = w_remote(i);
        if ((!q->interest && !q->slack) || !q->level || !track->bound_to
            || track->bound_to != remote->latest.lifetime || track->bound_to != q->life
            || !(remote->latest.flags & W_ACTIVE) || track->terminal || track->inert
            || !w_recent(campaign->now, w_motion_at(remote), W_AUTH_MS))
            continue;
        packet.row[packet.header.count++] =
            (WNeed){.key = w_slots[i],
                    .life = track->bound_to,
                    .interest = (uint8_t)(q->interest | (u->room < 2 ? WP_LIMITED : 0)),
                    .frame = (uint8_t)frame,
                    .reserve = (uint8_t)wg_delay(&remote->glide),
                    .shortage = q->slack};
    }
    u->sent = campaign->now;
    if (!packet.header.count) {
        ++u->empty;
        return;
    }
    if (w_send(campaign, W_NEED, &packet.header, sizeof(WNeed))) {
        ++u->ask;
        u->rows += packet.header.count;
    }
}

static void wp_report(const Campaign *campaign) {
    WAudience *p = &ws.audience;
    if (!p->touched)
        return;
    if (!campaign->host)
        campaign->report("npc.requests", p->ask, p->rows, p->empty);
    else
        campaign->report("npc.advice", p->accepted, p->contributed, p->ignored);
    campaign->report("npc.cone", p->frames, p->wide, p->center);
    campaign->report("npc.interest", p->targets, p->shots, p->threats);
    campaign->report("npc.tracking", p->aim, p->fcs, p->leading);
    campaign->report("npc.service", p->extended, p->overflow, p->corrections);
    campaign->report("npc.schedule", p->touched, p->urgent_visits, p->braked);
    campaign->report("npc.capacity", p->borrowed, p->extra, p->room);
    p->ask = p->rows = p->accepted = p->contributed = p->ignored = p->empty = 0;
    p->frames = p->wide = p->center = p->shots = p->threats = 0;
    p->aim = p->fcs = p->leading = p->extended = p->overflow = p->corrections = 0;
    p->targets = p->borrowed = p->extra = p->urgent_visits = p->braked = p->touched = 0;
}
#endif
