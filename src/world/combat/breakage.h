#ifndef TANDEM_WORLD_BREAKAGE_H
#define TANDEM_WORLD_BREAKAGE_H

/* Direct passive receivers only. Keep a witnessed destruction separate
   from an ordinary combat hit or a kill. A mission may have up to three
   different scripts watching the *same* named switch. The game retires
   some of those scripts (or the actor) before the other pilot arrives.

   A first, real AP==0 poll AND a second native poll at least 70 ms later
   must agree with the earlier, independently observed live -> zero on
   the authenticated endpoint. This is additional to the short, regular
   component exchange. Never use a different actor on a retry or stage a
   new action on a later registration. Nothing here grants a script bit. */
static bool wb_bound(const WBreak *b, const WTrack *track) {
    return b->alive && b->life == track->life && !b->closed && !track->blocked_life
           && b->revision == atomic_load(&w_revision);
}

static void wb_observe(const Campaign *campaign, const WProxy *proxy, WGoalState *goal,
                       const WTrack *track, const WLive *live) {
    if (proxy->bar || !w_step_allowed(proxy) || !track->life || track->blocked_life
        || track->terminal)
        return;
    WBreak *b = &goal->broken;
    if (w_playing(live) && !(live->blocked & 1)) {
        if (b->verified) {
            b->closed = true;
            return;
        } /* a real revival is not a new target */
        if (b->closed)
            return;
        *b = (WBreak){.life = track->life,
                      .revision = atomic_load(&w_revision),
                      .alive = campaign->now,
                      .host = campaign->host ? track->life : track->bound_to,
                      .maximum = (uint32_t)live->ap.maximum,
                      .base = (uint32_t)live->ap.base};
    } else if (!live->ap.current && wb_bound(b, track) && !b->zero
               && (uint32_t)live->ap.maximum == b->maximum && (uint32_t)live->ap.base == b->base)
        b->zero = campaign->now;
}

static bool wb_zero(const Campaign *campaign, const WTrack *track, const WBreak *b) {
    /* A retired slot may corroborate a previously completed observation,
       never create one. The same owner, handle, modules, base and maximum
       are required for both zero samples, even if a render flag changed. */
    TandemRead read = campaign->read;
    Vital v;
    return w_keep(&track->ref, read) && GET(track->ref.data, 0x278, v) && !v.current
           && (uint32_t)v.maximum == b->maximum && (uint32_t)v.base == b->base
           && w_keep(&track->ref, read);
}

void world_component_sample(const Campaign *campaign, uint32_t entity, uint16_t site,
                            uint64_t observation) {
    if (!campaign || !campaign->engine || !observation || site >> 8 != 1 || !w_session(campaign)
        || campaign->scene != campaign->peer_scene)
        return;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = w_proxies + k;
        if (proxy->mst != route->mst || proxy->entity != entity)
            continue;
        if (proxy->bar || !w_step_site(proxy, site))
            return;
        WTrack *track = w_track(proxy->index);
        WGoalState *goal = ws.objectives + k;
        WBreak *b = &goal->broken;
        if (b->verified || b->closed || track->terminal || !wb_bound(b, track)
            || !w_watching(campaign, goal) || (b->site && b->site != site)
            || observation <= b->observed)
            return;
        if (!b->first && !w_recent(campaign->now, b->alive, 900))
            return;
        if (!wb_zero(campaign, track, b))
            return;
        if (!b->zero)
            b->zero = campaign->now;
        if (!b->first || !w_recent(observation, b->observed, 225)) {
            b->site = site;
            b->first = observation;
            b->accepted = campaign->now;
        }
        b->observed = observation;
        if (observation - b->first < 70 || campaign->now < b->accepted
            || campaign->now - b->accepted < 70)
            return;
        if (!w_anchors(campaign) || !wb_bound(b, track))
            return;
        b->verified = true;
        track->rush = true;
        if (campaign->report)
            campaign->report("npc.break-confirm", proxy->index, proxy->entity,
                             campaign->now - b->accepted);
        return;
    }
}

/* This is the sender's *local* status. Losing the seat before a second
   sample, or replacing it at any time, invalidates the receipt. A plain
   unload after completion does not reverse a destruction. */
static bool wb_retained(const Campaign *campaign, WTrack *track, WBreak *b) {
    if (!b->verified || !wb_bound(b, track) || track->terminal || !track->ref.actor)
        return false;
    TandemRead read = campaign->read;
    WSlot row;
    if (!GET(track->ref.slot, 0, row))
        return false;
    if (!row.actor)
        return true;
    uint64_t id;
    if (row.actor != track->ref.actor || !GET(row.actor, 8, id) || id != track->ref.handle) {
        b->closed = true;
        return false;
    }
    return wb_zero(campaign, track, b);
}

/* Game-thread outbox. Do not tie the second observation to whether a
   story cache hits, a watcher has already retired, or the recipient
   happened to have the corresponding actor loaded during a 2.2 s wait. */
static void wb_relay(const Campaign *campaign) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || !campaign->engine || campaign->scene != campaign->peer_scene)
        return;
    unsigned start = ws.next_return, budget = 2;
    for (unsigned n = 0; n < W_COUNT(w_proxies) && budget; n++) {
        unsigned k = (start + n) % W_COUNT(w_proxies);
        const WProxy *proxy = w_proxies + k;
        if (proxy->mst != route->mst || proxy->bar)
            continue;
        WGoalState *goal = ws.objectives + k;
        WTrack *track = w_track(proxy->index);
        WBreak *b = &goal->broken;
        if (!b->verified || b->closed || !wb_bound(b, track)
            || w_recent(campaign->now, b->last, campaign->host ? 350 : 120))
            continue;
        if (!w_step_site(proxy, b->site) || b->site >> 8 != 1 || track->terminal)
            continue;
        WObjective row = {.key = proxy->key, .maximum = b->maximum, .base = b->base};
        if (campaign->host) {
            /* Retain the exact announcement after the local script has
               disabled its actor. Fresh normal publications win. */
            if (!track->sent || track->life != b->host || goal->last.lifetime != track->life
                || goal->last.maximum != b->maximum || goal->last.base != b->base
                || (goal->last.flags != W_DRAINED && goal->last.flags != W_ACTIVE)
                || (goal->last.flags == W_DRAINED && campaign->now < goal->retry)
                || !w_recent(campaign->now, b->accepted, 90000))
                continue;
            row.lifetime = b->host;
            row.flags = W_DRAINED;
        } else {
            WRemote *remote = w_remote(proxy->index);
            if (!remote->frame || !remote->latest.lifetime || remote->latest.key != proxy->key
                || !w_recent(campaign->now, remote->when, W_VITAL_MS)
                || remote->when < track->bound)
                continue;
            if (!b->host)
                b->host = remote->latest.lifetime;
            if (b->host != remote->latest.lifetime
                || (track->bound_to && track->bound_to != b->host)
                || remote->latest.maximum != b->maximum || remote->latest.base != b->base) {
                b->closed = true;
                continue;
            }
            if (!remote->latest.health || remote->latest.flags != W_ACTIVE) {
                if (campaign->report)
                    campaign->report("npc.break-return", proxy->index, proxy->entity, 2);
                b->closed = true;
                continue;
            }
            if (w_recent(campaign->now, goal->step.sent, 110))
                continue;
            row.lifetime = b->host;
            row.flags = W_STEP_REPORT;
            row.unused = b->site;
        }
        const WArea *area = w_event_area(campaign);
        if (!area || area->map != track->ref.map
            || track->ref.slot != area->slots + 16u * track->ref.index
            || !wb_retained(campaign, track, b))
            continue;
        WObjectives out = {.header.count = 1};
        out.row[0] = row;
        budget--;
        ws.next_return = (k + 1) % W_COUNT(w_proxies);
        if (!w_send(campaign, W_OBJECTIVE, &out.header, sizeof(WObjective)))
            continue;
        if (!b->issued && campaign->report)
            campaign->report("npc.break-return", proxy->index, proxy->entity,
                             campaign->host ? 0 : 1);
        b->issued++;
        b->last = campaign->now;
        if (!campaign->host)
            goal->step.sent = campaign->now;
        else {
            goal->last = row;
            goal->retry = campaign->now + 350;
        }
    }
}
#endif
