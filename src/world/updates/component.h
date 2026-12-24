#ifndef TANDEM_COMPONENT_H
#define TANDEM_COMPONENT_H

/* Narrow return lane for named, independently damageable switches.
   The host still owns NPCs and combat. This is a binary, monotone fact:
   a local script testing this one component's zero-AP condition got true.
   Not a damage amount, actor pointer, item, kill or mission command. */

static bool w_step_site(const WProxy *proxy, uint16_t site) {
    unsigned a = site & 255u, n = site >> 8;
    if (!a || !n || n > 15)
        return false;
    for (unsigned j = 0; j < W_COUNT(w_step_targets); j++) {
        if (w_step_targets[j].index != proxy->index)
            continue;
        if (w_step_targets[j].mst != proxy->mst || w_step_targets[j].entity != proxy->entity)
            return false;
        for (unsigned i = 0; i < W_COUNT(w_step_targets[j].site); i++)
            if (w_step_targets[j].site[i] == a)
                return true;
        return false;
    }
    return false;
}

static bool w_watching(const Campaign *campaign, const WGoalState *goal) {
    return goal->step.site && goal->step.revision == atomic_load(&w_revision)
           && w_recent(campaign->now, goal->step.watched, 230);
}

void world_component_watch(const Campaign *campaign, uint32_t entity, uint16_t site) {
    if (!site || !campaign || !campaign->engine || !w_session(campaign)
        || campaign->scene != campaign->peer_scene)
        return;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = &w_proxies[k];
        if (route->mst != proxy->mst || proxy->entity != entity)
            continue;
        WGoalState *goal = &ws.objectives[k];
        WTrack *track = w_track(proxy->index);
        if (!track->ref.handle || track->terminal || track->seen != ws.sweep
            || !w_step_site(proxy, site))
            return;
        /* Several native watchers can be armed for one component.
           Choose one deterministically, independent of the polling rotor.
           Expiry never rearms an accepted report or a stale serial. */
        bool current = w_watching(campaign, goal);
        if (current && (site & 255) > (goal->step.site & 255))
            return;
        if (goal->step.site != site || !current) {
            uint32_t serial = goal->step.serial;
            bool used = goal->step.used;
            memset(&goal->step, 0, sizeof goal->step);
            goal->step.serial = serial;
            goal->step.used = used;
            goal->step.site = site;
            goal->step.revision = atomic_load(&w_revision);
        }
        uint64_t previous = goal->step.watched;
        goal->step.watched = campaign->now;
        if (!campaign->host && !campaign->down && track->bound_to
            && track->bound_to == goal->previous
            && (!previous || campaign->now / 80 != previous / 80)
            && !atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire)) {
            /* This lease merely leaves the pilot's own stock hit alone.
               It cannot order an attack or disable a native script floor. */
            w_step_lease[k] = (WStepLease){track->ref.handle, w_clock() + 180, goal->step.revision};
            atomic_flag_clear_explicit(&w_guard, memory_order_release);
        }
        return;
    }
}

static void w_step_report(const Campaign *campaign, const WProxy *proxy, WGoalState *goal,
                          const WTrack *track, const WLive *live, const WRemote *remote) {
    if (campaign->host || !w_watching(campaign, goal) || !track->bound_to
        || goal->previous != track->bound_to || remote->latest.lifetime != track->bound_to
        || remote->latest.flags != W_ACTIVE || remote->latest.maximum != (uint32_t)live->ap.maximum
        || remote->latest.base != (uint32_t)live->ap.base
        || !w_recent(campaign->now, remote->when, W_VITAL_MS)
        || w_recent(campaign->now, goal->step.sent, 110) || live->ap.current
        || !w_anchors(campaign))
        return;
    WObjectives out = {.header.count = 1};
    out.row[0] =
        (WObjective){proxy->key,    track->bound_to, 0, remote->latest.maximum, remote->latest.base,
                     W_STEP_REPORT, goal->step.site, 0};
    if (w_send(campaign, W_OBJECTIVE, &out.header, sizeof(WObjective))) {
        if (!goal->step.sent && campaign->report)
            campaign->report("npc.component", proxy->index, proxy->entity, 3);
        goal->step.sent = campaign->now;
    }
}

/* Staging only. A guest cannot send a normal NPC or objective frame
   upstream. Require two advancing, separated observations, the same live
   host incarnation previously shown healthy and a current local MAIN
   poll on the same table ordinal and registration. */
static bool w_receive_step(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                           size_t n, uint32_t lag) {
    if (header->count != 1 || n != sizeof(WObjective) || campaign->scene != campaign->peer_scene)
        return false;
    WObjective v;
    memcpy(&v, src, sizeof v);
    if (v.flags != W_STEP_REPORT || v.health || !v.key || !v.lifetime || !v.maximum || !v.base
        || v.maximum > 10000000 || v.base > 10000000 || v.reserved || !v.unused
        || (v.unused >> 8) > 15 || !(v.unused >> 8) || !(v.unused & 255) || (v.unused & 255) > 192)
        return false;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return false;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = w_proxies + k;
        if (v.key != proxy->key || proxy->mst != route->mst)
            continue;
        if (!w_step_site(proxy, v.unused))
            return false;
        WGoalState *goal = ws.objectives + k;
        WTrack *track = w_track(proxy->index);
        /* Distinct first registrations can watch the same named AP.
           A later occurrence must match EXACTLY. Never combine two
           different sources into the required pair of observations. */
        bool sibling = (v.unused >> 8) == 1 && (goal->step.site >> 8) == 1
                       && w_step_site(proxy, goal->step.site) && !proxy->bar;
        if (!w_watching(campaign, goal) || (v.unused != goal->step.site && !sibling)
            || header->serial <= goal->step.serial || track->terminal || !track->sent
            || !goal->last.health || goal->step.used || track->life != v.lifetime
            || goal->last.lifetime != v.lifetime || goal->last.maximum != v.maximum
            || goal->last.base != v.base)
            return true;
        goal->step.serial = header->serial;
        /* A delayed group of readings cannot renew the current switch.
           Keep both the source-age and the distinct local-arrival tests:
           spacing in just one of the two domains isn't a live pair. */
        uint64_t at = w_sample_at(campaign->now, lag);
        if (!w_recent(campaign->now, at, 240) || at <= goal->step.last)
            return true;
        if (goal->step.source != v.unused || !w_recent(campaign->now, goal->step.last, 390)
            || !w_recent(campaign->now, goal->step.first, 1800)) {
            goal->step.source = v.unused;
            goal->step.first = at;
            goal->step.arrived = campaign->now;
            goal->step.paired = false;
        } else if (at - goal->step.first >= 70 && campaign->now >= goal->step.arrived
                   && campaign->now - goal->step.arrived >= 70)
            goal->step.paired = true;
        goal->step.last = at;
        track->rush = true;
        return true;
    }
    return false;
}

/* The stock AP setter observes the actual local floor. Never call the
   separate death notification, award credit, or force a success bit. */
static void w_accept_step(const Campaign *campaign, const WProxy *proxy, WGoalState *goal,
                          WTrack *track, WLive *live) {
    if (!campaign->host || !goal->step.paired || goal->step.used || !w_watching(campaign, goal)
        || !w_recent(campaign->now, goal->step.last, 240)
        || !w_recent(campaign->now, goal->step.first, 1800) || !track->sent || track->terminal
        || track->life != goal->last.lifetime || !goal->last.health || !w_playing(live)
        || (live->blocked & 1) || !w_anchors(campaign))
        return;
    WLive second;
    uint8_t policy;
    TandemRead read = campaign->read;
    if (!w_proxy_current(campaign, proxy->index, &second) || second.ap.current != live->ap.current
        || second.ap.maximum != (int32_t)goal->last.maximum
        || second.ap.base != (int32_t)goal->last.base || !w_playing(&second) || (second.blocked & 1)
        || !GET(track->ref.data, 0x384, policy) || (policy & 1) || !w_keep(&track->ref, read))
        return;
    if (w_recent(campaign->now, goal->step.attempted, 210))
        return;
    goal->step.attempted = campaign->now;
    w_path.ap(track->ref.data, 0, 0);
    bool readback = w_proxy_current(campaign, proxy->index, live);
    goal->step.used = readback && !live->ap.current;
    if (campaign->report)
        campaign->report("npc.component", proxy->index, proxy->entity,
                         !readback          ? 6
                         : live->ap.current ? 5
                                            : 4);
    if (!readback)
        track->verified = 0;
}
#endif
