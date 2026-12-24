#ifndef TANDEM_STATION_INTEREST_SOURCE_H
#define TANDEM_STATION_INTEREST_SOURCE_H

/* A sender can report a genuinely loaded enemy even before any host pose
   is bound to it. Waiting for that pose creates a circular dependency.
   Never echo a local demand we borrowed; only a fresh living pilot is a
   source. Reports do not make the guest an AP or script owner. */
static bool al_describe(const Campaign *campaign, unsigned i, ALNote *note) {
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    uint32_t allow, deny;
    uint8_t ready, ai;
    WLive live;
    ALProof p;
    if (!track->life || !track->ref.actor || track->seen != ws.sweep || track->role_area >= ws.count
        || !w_recent(campaign->now, track->verified, W_REBIND_MS) || track->terminal || track->inert
        || actor_ref->ac || !al_ordinary(od.map, i) || !oz_static(campaign, i)
        || actor_ref->map != ws.areas[track->role_area].map
        || w_maps[actor_ref->map].first + actor_ref->index != i || od_zone[actor_ref->index].r.actor
        || w_recent(campaign->now, al.blocked[actor_ref->index], AL_COLD)
        || !GET(actor_ref->actor, 0x330, allow) || allow != 511
        || !GET(actor_ref->actor, 0x4274, deny) || deny || !GET(actor_ref->actor, 0x369, ready)
        || !(ready & 1) || !GET(actor_ref->control, 0x118, ai) || !(ai & 1)
        || !w_live(campaign, actor_ref, &live) || !w_playing(&live) || live.blocked & 1
        || live.spawn & 1 || w_distance(live.pos, campaign->state->xyz1000) > AL_NEAR * AL_NEAR
        || !w_hostile(read, campaign->self->actor, actor_ref->actor)
        || !al_read(campaign, &ws.index, ws.areas + track->role_area, actor_ref, &p))
        return false;
    unsigned width = al_count(&p.actor.area);
    if (!width || width == 256 || !al_overlap(&p.actor.area, &p.local.area))
        return false;
    ALNote q = {.key = w_slots[i],
                .life = track->life,
                .placement = live.spawn,
                .shape = al_stamp(&p.actor.area)};
    for (unsigned j = 0; j < 3; j++) {
        double mm = 1000. * ((double)live.pos[j] - campaign->center[j]);
        if (!(fabs(mm) <= 100000000.))
            return false;
        q.point[j] = (int32_t)lround(mm);
    }
    if (!q.shape || !w_keep(actor_ref, read))
        return false;
    *note = q;
    return true;
}

static inline void al_ask(const Campaign *campaign) {
    if (campaign->peer_down || w_recent(campaign->now, al.queried, 44))
        return;
    ALList list = {0};
    bool changed = false, room = al_space();
    for (unsigned n = 0; n < od.map.count; n++) {
        bool want = od_zone[n].ticket.life
                    || (room
                        && (w_recent(campaign->now, al.probed[n], 475)
                            || wl_pair_needed(campaign, od.map.first + n))
                        && !w_recent(campaign->now, al.blocked[n], AL_COLD));
        if (!want || !oz_static(campaign, od.map.first + n))
            continue;
        list.bits[n >> 5] |= 1u << (n & 31);
        changed = true;
    }
    bool same = !memcmp(&list, &al.last, sizeof list);
    if (same && (!changed || w_recent(campaign->now, al.queried, 109)))
        return;
    ALQuery q = {.header = {.count = 1}, .list = list};
    if (w_anchors(campaign) && w_send(campaign, AL_QUERY, &q.header, sizeof list)) {
        for (unsigned n = 0; n < od.map.count; n++)
            if (al_listed(&list, n))
                al.asked[n] = campaign->now;
        al.last = list;
        al.queried = campaign->now;
        al.sent_queries++;
    }
}

static void al_emit(const Campaign *campaign, bool report) {
    if (report
        && (al.offers || al.receipts || al.granted || al.released || al.changes || al.sent_queries
            || al.got_queries)) {
        campaign->report("al.queries", al.sent_queries, al.got_queries, 0);
        al.sent_queries = al.got_queries = 0;
        campaign->report("al.view", al.attempts, al.offers, al.receipts);
        campaign->report("al.proof", al.pairs, al.late, al.granted);
        campaign->report("al.local", al.ready, al.released, al.changes);
        al.attempts = al.offers = al.receipts = al.granted = al.released = al.changes = al.ready =
            al.pairs = al.late = 0;
    }
    if (!campaign->send || !campaign->engine || campaign->duel || !campaign->scene
        || campaign->scene == UINT32_MAX || campaign->scene != campaign->peer_scene
        || !campaign->pose_sender || !w_recent(campaign->now, campaign->pose_data, AL_SPAN))
        return;
    al_ask(campaign);
    if (campaign->down || !w_recent(campaign->now, al.requested, 600)
        || w_recent(campaign->now, al.stamp, 30))
        return;
    al.stamp = campaign->now;
    /* Tiny round-robin within the nearby cohort. Stale position observations
       from discovery may nominate a missing-host actor for a real read,
       not qualify it. No unbounded search for a speaking actor. */
    unsigned index[AL_ROWS] = {0}, n = 0;
    uint64_t rank[AL_ROWS] = {0};
    for (unsigned j = 0; j < ws.units; j++) {
        unsigned i = ws.active[j];
        const WTrack *track = w_track(i);
        if (!track->ref.actor || track->seen != ws.sweep || track->terminal || track->inert
            || !oz_static(campaign, i))
            continue;
        unsigned b = i - od.map.first;
        if (!al_listed(&al.wanted, b) || od_zone[b].r.actor
            || w_recent(campaign->now, al.blocked[b], AL_COLD)
            || w_recent(campaign->now, al.tried[b], 55) || !track->pace.at)
            continue;
        double d = w_distance(track->pace.position, campaign->state->xyz1000);
        if (!(d <= (AL_NEAR + 100) * (AL_NEAR + 100)))
            continue;
        uint64_t age =
            al.tried[b] && campaign->now >= al.tried[b] ? campaign->now - al.tried[b] : 1000;
        if (age > 1000)
            age = 1000;
        uint64_t score = age + (uint64_t)((AL_NEAR + 100) - sqrt(d)) / 15;
        /* Beside a crowd, sending one truthful report per actor never
           produces two reports about any one actor in time. Finish a
           bounded cohort first. A later successful read of the same
           life still has to come from the local game on every turn. */
        if (track->life == al.origin[b] && w_recent(campaign->now, al.offered[b], AL_GAP))
            score += 2048;
        if (wl_attention(campaign, i))
            score += 180;
        unsigned at = n;
        while (at && score > rank[at - 1])
            --at;
        if (at == AL_ROWS)
            continue;
        if (n < AL_ROWS)
            ++n;
        for (unsigned k = n - 1; k > at; k--) {
            rank[k] = rank[k - 1];
            index[k] = index[k - 1];
        }
        rank[at] = score;
        index[at] = i;
    }
    ALMail mail = {0};
    for (unsigned k = 0; k < n; k++) {
        al.tried[index[k] - od.map.first] = campaign->now;
        ++al.attempts;
        if (al_describe(campaign, index[k], mail.row + mail.header.count))
            mail.header.count++;
        else
            al.offered[index[k] - od.map.first] = 0;
    }
    if (mail.header.count && w_anchors(campaign)
        && w_send(campaign, AL_VIEW, &mail.header, sizeof(ALNote))) {
        al.offers += mail.header.count;
        for (unsigned k = 0; k < mail.header.count; k++) {
            int slot = w_find(mail.row[k].key);
            int b = slot < 0 ? -1 : or_seat(od.map, (unsigned)slot);
            if (b >= 0) {
                al.offered[b] = campaign->now;
                al.origin[b] = mail.row[k].life;
            }
        }
    }
}

/* One end of an actively confirmed cross-area handoff is waiting for
   the other's control stream. Prefer it to equally ordinary onlookers
   in the same tier. This is not an actor admission test. */
static inline bool al_handoff(const Campaign *campaign, unsigned i, const WTrack *track) {
    int n = or_seat(od.map, i);
    if (n < 0 || !campaign->host || !al_ordinary(od.map, i))
        return false;
    const ODResident *resident = od_zone + n;
    if (resident->ticket.life && resident->delivered && resident->layer.active
        && w_same_ref(&resident->r, &track->ref) && al_holds(campaign, n, resident))
        return true;
    return al_listed(&al.wanted, n) && w_recent(campaign->now, al.requested, 600)
           && w_recent(campaign->now, al.offered[n], AL_GAP) && al.origin[n] == track->life;
}
#endif
