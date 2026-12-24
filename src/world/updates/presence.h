#ifndef TANDEM_WORLD_PRESENCE_H
#define TANDEM_WORLD_PRESENCE_H

/* Record a gap even when the actor dropped out of the motion list. No
   native query on F9. Age is relative to the LOCAL capture. A suspended
   sample is historical, not a claim about the final rendered image. */
static unsigned wl_age(uint64_t now, uint64_t then) {
    return !then || then > now || now - then >= 4095 ? 4095 : (unsigned)(now - then);
}

/* This is relative order in the host stream, not "frames of lag".
   No new native lookup. An unavailable presentation is distinct from
   one which applied an older publication of the same actor. */
static uint64_t ct_snapshot(const Campaign *campaign, unsigned i, const WLEntity *entity) {
    const WTrack *track = w_cached(i);
    const WRemote *remote = w_received(i);
    uint32_t life = entity->truth.life;
    bool own = ct_owned(track, life);
    uint32_t current = own ? track->timeline.at.frame : 0;
    if (entity->truth.state == WORLD_ENDED && entity->witness.life == life
        && entity->witness.end_frame)
        current = entity->witness.end_frame;
    uint32_t delta =
        current && current <= entity->truth.frame ? entity->truth.frame - current : UINT16_MAX;
    if (delta > UINT16_MAX)
        delta = UINT16_MAX;
    unsigned flags = md.paused ? 128 : 0;
    if (!campaign->host) {
        if (entity->known != entity->truth.frame)
            flags |= 1;
        if (remote->latest.lifetime == life && remote->frame > current
            && entity->truth.state == WORLD_ACTIVE)
            flags |= 2;
        if (remote->armor.lifetime == life && remote->armor.frame > remote->frame
            && remote->armoring > track->last_armor)
            flags |= 4;
        if (remote->impact.lifetime == life && remote->impact.frame > remote->frame
            && remote->gauge > track->last_gauge)
            flags |= 8;
        int n = or_seat(od.map, i);
        if (n >= 0 && od.inbox[n].data.life == life && od.inbox[n].frame > current
            && w_recent(campaign->now, od.inbox[n].seen, OD_LAG))
            flags |= 16;
        if (w_recent(campaign->now, track->timeline.waited, 360))
            flags |= 32;
        if (track->shield.serial)
            flags |= 64;
    }
    unsigned age = wl_age(campaign->now, own ? track->timeline.sample : 0) / 16;
    return entity->truth.frame | ((uint64_t)delta << 32) | ((uint64_t)flags << 48)
           | ((uint64_t)(age > 127 ? 127 : age) << 56);
}

/* Keep the four selected actors. An optional placement record can add
   one scalar line per actor, never an additional lookup. Distinguish
   a native skip from an old command and an unconfirmed phase. A period
   is not a measured frame interval, nor is view evidence of rendering. */
static uint64_t wm_service(const Campaign *campaign, unsigned i, const WLEntity *entity) {
    const WTrack *track = w_cached(i);
    if (track->seen != ws.sweep || !track->life || entity->local.generation != track->life
        || (campaign->host ? track->life : track->bound_to) != entity->truth.life)
        return 0;
    unsigned mode =
        w_recent(campaign->now, track->movement.checked, W_POSE_MS) ? track->movement.service : 0;
    unsigned rate =
        w_recent(campaign->now, track->pace.rate_at, W_POSE_MS) ? track->pace.period : 0;
    unsigned band = !w_recent(campaign->now, track->pace.at, W_POSE_MS) ? 0
                    : track->distance <= WT_FRONT * WT_FRONT            ? 1
                    : track->distance <= WT_CLOSE * WT_CLOSE            ? 2
                    : track->distance <= WP_MEDIUM * WP_MEDIUM          ? 3
                                                                        : 4;
    unsigned seen = band && (track->play.interest & WP_VIEW);
    unsigned waiting = !campaign->host && track->receipt.serial == track->last_armor
                               && track->receipt.revision == atomic_load(&w_revision)
                           ? track->receipt.pending
                           : 0;
    unsigned source = campaign->host
                      && (track->timeline.changed || track->sampled > track->timeline.sample
                          || w_recent(campaign->now, track->missing_phase, W_POSE_MS));
    return (UINT64_C(1) << 62) | ((uint64_t)mode << 40) | ((uint64_t)rate << 42)
           | ((uint64_t)band << 49) | ((uint64_t)seen << 52) | ((uint64_t)waiting << 53)
           | ((uint64_t)source << 57);
}

static void wl_mark(const Campaign *campaign, uint32_t marker) {
    if (!wl_same(campaign) || !wl.map.count || !campaign->report || !ws.room || !ws.scan)
        return;
    unsigned rank[WM_DRIVERS] = {0}, pick[WM_DRIVERS] = {0}, used = 0;
    for (unsigned n = 0; n < wl.map.count; n++) {
        const WLEntity *entity = wl.entry + n;
        if (!entity->truth.life || !entity->truth.frame)
            continue;
        unsigned i = wl.map.first + n;
        unsigned score = w_bar(i) || w_driven[i] ? 110 : 1;
        WorldBody body = wl_body(campaign, i, entity);
        if (entity->truth.state == WORLD_ACTIVE && body != BODY_PRESENT)
            score += 900;
        if (entity->truth.state == WORLD_ENDED && !entity->witness.concluded)
            score += 125;
        if (wl_requested(campaign, entity))
            score += 500;
        if (w_recent(campaign->now, w_cached(i)->timeline.waited, 360))
            score += 725;
        if (w_cached(i)->play.interest & WP_LOCK)
            score += 600;
        if ((w_cached(i)->play.interest & WP_VIEW) && w_cached(i)->movement.service == 2
            && w_recent(campaign->now, w_cached(i)->movement.checked, W_POSE_MS))
            score += 360;
        if (wl_attention(campaign, i))
            score += 190;
        if (w_recent(campaign->now, w_cached(i)->movement.changed, 1700))
            score += 155;
        if (w_recent(campaign->now, entity->observed, W_AUTH_MS))
            score += 280;
        if (w_cached(i)->play.level)
            score += 90;
        if (score <= 1)
            continue;
        unsigned k = used;
        while (k && rank[k - 1] < score)
            --k;
        if (k == WM_DRIVERS)
            continue;
        if (used < WM_DRIVERS)
            ++used;
        for (unsigned j = used - 1; j > k; j--) {
            rank[j] = rank[j - 1];
            pick[j] = pick[j - 1];
        }
        pick[k] = n;
        rank[k] = score;
    }
    for (unsigned k = 0; k < used; k++) {
        unsigned n = pick[k], i = wl.map.first + n;
        const WLEntity *e = wl.entry + n;
        const WLFact *b = &e->truth;
        const WLRequest *q = &e->request;
        uint64_t key = w_mark_key(i, b->life);
        unsigned age = wl_age(campaign->now, e->known == b->frame ? e->observed : 0);
        uint64_t v = b->state | ((uint64_t)wl_body(campaign, i, e) << 3)
                     | ((uint64_t)(wl_requested(campaign, e) ? q->why : 0) << 7)
                     | ((uint64_t)(e->status & 7) << 11) | ((uint64_t)(e->want & 7) << 14)
                     | ((uint64_t)(e->flags & 3) << 17) | ((uint64_t)!!q->floor << 19)
                     | ((uint64_t)(e->known == b->frame) << 20)
                     | ((uint64_t)!!e->witness.concluded << 21)
                     | ((uint64_t)!!w_cached(i)->resume_floor << 22)
                     | ((uint64_t)!!e->local.generation << 23) | ((uint64_t)b->ap << 24)
                     | ((uint64_t)age << 48) | ((uint64_t)wr_gap_status(campaign, e) << 60);
        uint64_t w = (e->allow & 511) | ((uint64_t)(e->deny & 511) << 9)
                     | ((uint64_t)(e->loaded & 1) << 18) | ((uint64_t)e->rejection << 19)
                     | ((uint64_t)wl_age(campaign->now, e->inspected_slot) << 27)
                     | ((uint64_t)wl_age(campaign->now, e->local.at) << 39)
                     | ((uint64_t)wl_age(campaign->now, ws.scan) << 51);
        campaign->report("world.view", marker, (int64_t)key, (int64_t)v);
        campaign->report("world.slot", marker, (int64_t)key, (int64_t)w);
        if (e->origin_observation && wr_gap_status(campaign, e) == WR_HERE) {
            uint64_t record = e->origin_observation;
            campaign->report(record & WR_WIDE_RECORD ? "world.record-wide" : "world.record", marker,
                             (int64_t)key, (int64_t)(record & ~WR_WIDE_RECORD));
        }
        const WMovement *m = &w_cached(i)->movement;
        unsigned remote = campaign->host ? m->sent : w_received(i)->mover;
        uint64_t who = m->kind | (remote << 3) | ((uint64_t)m->transitioning << 6)
                       | ((uint64_t)!!md.paused << 7) | ((uint64_t)m->reason << 8)
                       | ((uint64_t)wl_age(campaign->now, m->checked) << 16)
                       | ((uint64_t)wl_age(campaign->now, m->changed) << 28);
        campaign->report("world.driver", marker, (int64_t)key,
                         (int64_t)(who | wm_service(campaign, i, e)));
        campaign->report("world.clock", marker, (int64_t)key, (int64_t)ct_snapshot(campaign, i, e));
    }
}
#endif
