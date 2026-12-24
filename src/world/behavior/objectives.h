#ifndef TANDEM_WORLD_OBJECTIVES_H
#define TANDEM_WORLD_OBJECTIVES_H

/* Authored vital endpoints. c9980 also includes flags, anchors, decorations
   and pilot placement markers: neither the model nor an AP field is proof.
   The script's named target, the immutable map placement AND a local native
   actor lookup must agree, separately on each side. This path cannot move,
   spawn or steer an actor; it does not command an asset or mission outcome. */

static uint32_t w_proxy_name(const WProxy *proxy) {
    return 2100000000u + (uint32_t)proxy->mst * 10000u + proxy->entity;
}

static bool w_index_objectives(void) {
    memset(w_proxy_index, 0, sizeof w_proxy_index);
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = w_proxies + k;
        if (proxy->index >= W_MAX || w_slots[proxy->index] || !proxy->key || w_find(proxy->key) >= 0
            || !proxy->entity || proxy->entity >= 10000 || proxy->bar > 1
            || w_proxy_index[proxy->index] || (k && proxy->index <= proxy[-1].index)
            || proxy->definition / 10000 != 9980)
            return false;
        uint32_t low = (uint32_t)proxy->key;
        if (low <= W_PARTNER || low == UINT32_MAX)
            return false;
        for (unsigned n = 0; n < k; n++)
            if ((uint32_t)w_proxies[n].key == low)
                return false;
        for (unsigned n = 0; n < W_MAX; n++)
            if ((uint32_t)w_slots[n] == low)
                return false;
        bool linked = false;
        for (unsigned n = 0; n < W_COUNT(w_routes); n++)
            if (w_routes[n].mst == proxy->mst) {
                int map = w_route_map(w_routes + n);
                if (map < 0 || proxy->index < w_maps[map].first
                    || proxy->index >= w_maps[map].first + w_maps[map].count
                    || w_subject(w_routes + n, proxy->entity))
                    return false;
                linked = true;
            }
        if (!linked)
            return false;
        w_proxy_index[proxy->index] = (uint8_t)(k + 1);
    }
    bool direct[W_COUNT(w_proxies)] = {false};
    for (unsigned n = 0; n < W_COUNT(w_goals); n++) {
        const WGoal *g = w_goals + n;
        if (!g->entity || g->entity >= 10000 || !g->count
            || g->first + g->count > W_COUNT(w_goal_members)
            || (n && (g[-1].mst > g->mst || (g[-1].mst == g->mst && g[-1].entity >= g->entity))))
            return false;
        for (unsigned j = 0; j < g->count; j++) {
            unsigned k = w_goal_members[g->first + j];
            if (k >= W_COUNT(w_proxies) || w_proxies[k].mst != g->mst
                || (j && k <= w_goal_members[g->first + j - 1]))
                return false;
            if (g->entity == w_proxies[k].entity) {
                if (g->count != 1 || direct[k])
                    return false;
                direct[k] = true;
            }
        }
    }
    for (unsigned k = 0; k < W_COUNT(direct); k++)
        if (!direct[k])
            return false;
    return true;
}

/* The game thread is the only caller of the native direct-name resolver.
   Presence queries elsewhere may re-check an already named lease but must
   not refresh it. The final area check rules out a mid-read cell reload. */
static enum WEndpointCheck w_named_endpoint(const Campaign *campaign, const WArea *area,
                                            const WProxy *proxy, WRef *actor_ref, WLive *live) {
    if (!proxy || campaign->scene != campaign->peer_scene
        || !w_area_same(campaign->image, campaign->read, &ws.index, area))
        return WE_MAP;
    enum WEndpointCheck result = w_probe_endpoint(campaign, area, proxy, actor_ref, live);
    if (result != WE_OK)
        return result;
    if (campaign->engine) {
        uint32_t subject[3] = {w_proxy_name(proxy), 0, UINT16_MAX};
        if (!wr_direct(campaign, actor_ref, subject))
            return WE_NAME;
    } else if (!w_recent(campaign->now, w_track(proxy->index)->verified, 160))
        return WE_NAME;
    return w_keep(actor_ref, campaign->read)
                   && w_area_same(campaign->image, campaign->read, &ws.index, area)
               ? WE_OK
               : WE_CHANGED;
}

static bool w_proxy_current(const Campaign *campaign, unsigned i, WLive *live) {
    WTrack *track = w_track(i);
    const WProxy *proxy = w_proxy(i);
    const WRoute *route = w_route(campaign->mission);
    if (!proxy || !route || route->mst != proxy->mst || track->role_area >= ws.count
        || !track->ref.actor || track->seen != ws.sweep)
        return false;
    WRef actor_ref;
    return w_named_endpoint(campaign, ws.areas + track->role_area, proxy, &actor_ref, live) == WE_OK
           && w_same_ref(&track->ref, &actor_ref);
}

/* A direct attachment can be a real homing target. The optional position
   reader grants no source, steering, damage or AI capability. Passive
   endpoints with no bound physics point continue to use a free shot. */
static uint64_t w_endpoint_lock(const Campaign *campaign, const WProxy *proxy, int32_t mm[3]) {
    unsigned i = proxy->index;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    uint32_t life = w_launch_life(campaign, i);
    if (!life || !actor_ref->actor || track->terminal
        || !w_recent(campaign->now, track->authority, W_AUTH_MS) || !w_anchors(campaign))
        return 0;
    WLive live;
    if (!w_proxy_current(campaign, i, &live) || !w_playing(&live) || (live.blocked & 1))
        return 0;
    if (!campaign->host) {
        const WFrame *frame = &w_remote(i)->latest;
        if (frame->health != (uint32_t)live.ap.current || frame->base != (uint32_t)live.ap.base
            || frame->maximum != (uint32_t)live.ap.maximum)
            return 0;
    }
    TandemRead read = campaign->read;
    uintptr_t body, again;
    float pos[3];
    if (!GET(actor_ref->modules, 0x68, body) || body == campaign->self->physics
        || body == campaign->guest->physics
        || !w_owned(campaign->image, read, body, AC6_PHYSICS_TYPE, actor_ref->actor)
        || !GET(body, 0x60, pos) || !GET(actor_ref->modules, 0x68, again) || again != body
        || !w_keep(actor_ref, read))
        return 0;
    for (unsigned j = 0; j < 3; j++)
        if (!(fabsf(pos[j]) <= 100000.f))
            return 0;
    if (mm)
        for (unsigned j = 0; j < 3; j++)
            mm[j] = (int32_t)lround((double)pos[j] * 1000.);
    return proxy->key ^ ((uint64_t)life << 32);
}

uint64_t world_aim_endpoint(const Campaign *campaign, uint64_t handle, int32_t xyz[3]) {
    if (!xyz || !w_session(campaign) || !campaign->engine || !handle
        || (uint32_t)handle == UINT32_MAX)
        return 0;
    const WProxy *match = NULL;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WTrack *track = w_track(w_proxies[k].index);
        if (track->ref.handle != handle || track->seen != ws.sweep)
            continue;
        if (match)
            return 0;
        match = w_proxies + k;
    }
    return match ? w_endpoint_lock(campaign, match, xyz) : 0;
}

uint64_t world_endpoint_handle(const Campaign *campaign, uint64_t key) {
    if (!key || !w_session(campaign) || !campaign->engine)
        return UINT64_MAX;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = w_proxies + k;
        if ((uint32_t)proxy->key != (uint32_t)key)
            continue;
        return w_endpoint_lock(campaign, proxy, NULL) == key ? w_track(proxy->index)->ref.handle
                                                             : UINT64_MAX;
    }
    return UINT64_MAX;
}

static bool w_empty_endpoint(const Campaign *campaign, const WArea *area, const WProxy *proxy) {
    const WTrack *track = w_track(proxy->index);
    const WMap *map = w_maps + area->map;
    TandemRead read = campaign->read;
    uintptr_t current;
    return track->terminal && track->proof_revision == atomic_load(&w_revision)
           && track->ref.map == area->map && proxy->index >= map->first
           && proxy->index < map->first + map->count
           && track->ref.slot == area->slots + 16u * (proxy->index - map->first)
           && w_recent(campaign->now, track->proof_at, 4200) && GET(track->ref.slot, 0, current)
           && !current;
}

static bool w_objective_event(const Campaign *campaign, const WArea *area, uint32_t entity) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || campaign->scene != campaign->peer_scene || !entity || entity >= 10000)
        return false;
    for (unsigned n = 0; n < W_COUNT(w_goals); n++) {
        const WGoal *g = w_goals + n;
        if (g->mst != route->mst || g->entity != entity)
            continue;
        for (unsigned j = 0; j < g->count; j++) {
            const WProxy *proxy = w_proxies + w_goal_members[g->first + j];
            const WTrack *track = w_track(proxy->index);
            const WRemote *remote = w_remote(proxy->index);
            if (track->ref.map != area->map || !track->ref.actor
                || (!campaign->host
                    && (!track->bound_to || remote->latest.lifetime != track->bound_to)))
                continue;
            WLive live;
            if (w_proxy_current(campaign, proxy->index, &live)) {
                bool active = w_playing(&live) && !(live.blocked & 1);
                bool end = track->terminal && !live.ap.current && (live.ended & 7)
                           && track->proof_revision == atomic_load(&w_revision);
                if (!active && !end)
                    continue;
                if (campaign->host)
                    return true;
                if ((uint32_t)live.ap.maximum != remote->latest.maximum
                    || (uint32_t)live.ap.base != remote->latest.base
                    || (uint32_t)live.ap.current != remote->latest.health)
                    continue;
                if (active && (remote->latest.flags & W_ACTIVE) && track->last_frame
                    && w_recent(campaign->now, track->authority, W_VITAL_MS)
                    && w_recent(campaign->now, remote->when, W_VITAL_MS))
                    return true;
                if (end && track->bar_defeat == track->bound_to
                    && (remote->latest.flags & W_DEFEAT))
                    return true;
            } else if (w_empty_endpoint(campaign, area, proxy)
                       && (campaign->host
                           || (track->bar_defeat == track->bound_to
                               && (remote->latest.flags & W_DEFEAT))))
                return true;
        }
        break;
    }
    return false;
}

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/targets.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/targets.inc"
#else
#include "content/tables/world/stage_targets.inc"
#endif

static bool w_step_allowed(const WProxy *proxy) {
    for (unsigned k = 0; k < W_COUNT(w_step_targets); k++)
        if (w_step_targets[k].index == proxy->index)
            return w_step_targets[k].mst == proxy->mst && w_step_targets[k].entity == proxy->entity;
    return false;
}

#include "world/updates/component.h"
#include "world/combat/breakage.h"

/* A passive component can be spent without EVER entering a character's
   death animation. Observe the real AP==0 predicate and require an earlier
   living body, the same named placement, then another independent zero
   read in the world tick. A group wait or an empty slot cannot arm this. */
bool world_component_zero(const Campaign *campaign, uint32_t entity) {
    if (!campaign || !campaign->engine || !entity || entity >= 5000
        || campaign->scene != campaign->peer_scene)
        return false;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return false;
    for (unsigned k = 0; k < W_COUNT(w_proxies); k++) {
        const WProxy *proxy = w_proxies + k;
        if (route->mst != proxy->mst || proxy->entity != entity)
            continue;
        if (!w_step_allowed(proxy) || !w_event_area(campaign))
            return false;
        WTrack *track = w_track(proxy->index);
        WGoalState *goal = ws.objectives + k;
        WLive live;
        if (!track->life || track->terminal || !w_proxy_current(campaign, proxy->index, &live)
            || live.ap.current)
            return false;
        if (campaign->host) {
            if (!track->sent || goal->last.lifetime != track->life
                || (!goal->last.health && goal->last.flags != W_DRAINED)
                || goal->last.maximum != (uint32_t)live.ap.maximum
                || goal->last.base != (uint32_t)live.ap.base)
                return false;
            if (!goal->observed || goal->life != track->life
                || goal->revision != atomic_load(&w_revision)) {
                goal->life = track->life;
                goal->revision = atomic_load(&w_revision);
                goal->observed = campaign->now;
                track->rush = true;
                if (campaign->report)
                    campaign->report("npc.component", proxy->index, proxy->entity, 1);
            }
            return true;
        }
        const WRemote *remote = w_remote(proxy->index);
        w_step_report(campaign, proxy, goal, track, &live, remote);
        return track->bound_to && track->bound_to == remote->latest.lifetime
               && track->last_frame == remote->frame && remote->latest.flags == W_DRAINED
               && !remote->latest.health && (uint32_t)live.ap.maximum == remote->latest.maximum
               && (uint32_t)live.ap.base == remote->latest.base && goal->applied == track->bound_to
               && w_recent(campaign->now, remote->when, W_VITAL_MS);
    }
    return false;
}

/* Stage the complete typed batch before updating any serial watermark.
   No placement ordinals, actor addresses, attack values or flags from a
   mission script ever cross this channel. Epoch and scene checked by caller. */
static bool w_receive_objectives(const Campaign *campaign, const WHeader *header,
                                 const uint8_t *data, size_t n) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || campaign->scene != campaign->peer_scene || header->count > W_BURST
        || n != header->count * sizeof(WObjective))
        return false;
    WObjective rows[W_BURST];
    unsigned index[W_BURST];
    memcpy(rows, data, n);
    for (unsigned j = 0; j < header->count; j++) {
        const WObjective *v = rows + j;
        if (!v->key || !v->lifetime || !v->maximum || v->maximum > 10000000 || !v->base
            || v->base > 10000000 || v->health > v->maximum || v->unused || v->reserved
            || (v->health ? v->flags != W_ACTIVE : (v->flags != W_DEFEAT && v->flags != W_DRAINED)))
            return false;
        for (unsigned l = 0; l < j; l++)
            if (rows[l].key == v->key)
                return false;
        unsigned k = 0;
        while (k < W_COUNT(w_proxies) && w_proxies[k].key != v->key)
            k++;
        if (k == W_COUNT(w_proxies) || w_proxies[k].mst != route->mst
            || (v->flags == W_DRAINED && !w_step_allowed(w_proxies + k)))
            return false;
        index[j] = w_proxies[k].index;
    }
    for (unsigned j = 0; j < header->count; j++) {
        WRemote *remote = w_remote(index[j]);
        const WObjective *v = rows + j;
        if (header->serial <= remote->frame || v->lifetime < remote->latest.lifetime
            || (remote->latest.lifetime == v->lifetime && (remote->latest.flags & W_DEFEAT)
                && v->flags != W_DEFEAT)) {
            ws.stale++;
            continue;
        }
        if (v->lifetime != remote->latest.lifetime
            || !w_recent(campaign->now, remote->when, W_VITAL_MS))
            remote->series = 1;
        else if (remote->series < UINT32_MAX)
            remote->series++;
        remote->latest = (WFrame){.key = v->key,
                                  .lifetime = v->lifetime,
                                  .health = v->health,
                                  .base = v->base,
                                  .maximum = v->maximum,
                                  .flags = v->flags};
        remote->frame = header->serial;
        remote->when = campaign->now;
        ++ws.rx;
    }
    return true;
}

static WObjective w_goal_sample(const WProxy *proxy, const WTrack *track, const WLive *live) {
    return (WObjective){proxy->key,
                        track->life,
                        (uint32_t)live->ap.current,
                        (uint32_t)live->ap.maximum,
                        (uint32_t)live->ap.base,
                        live->ap.current ? W_ACTIVE : W_DEFEAT,
                        0,
                        0};
}

static void w_goal_end(const Campaign *campaign, const WProxy *proxy, const WLive *live) {
    WTrack *track = w_track(proxy->index);
    WGoalState *goal = ws.objectives + (proxy - w_proxies);
    unsigned rev = atomic_load(&w_revision);
    if (!campaign->host || !track->life || live->ap.current || !(live->ended & 7)
        || live->seat.actor != track->ref.actor || live->seat.status != 4 || live->seat.want != 4
        || (live->seat.flags & 3) || live->ap.base < 1 || live->ap.maximum < 1)
        return;
    /* A presentation pause can revoke the publication after the last
       hit. On resume, a currently present and freshly named ending may
       renew the evidence. An empty seat can never refresh it. */
    if (track->terminal && (track->proof_revision == rev || !w_keep(&track->ref, campaign->read)))
        return;
    if (!track->terminal && !atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire)) {
        w_terminal_credit(proxy->index, &track->ref);
        atomic_flag_clear_explicit(&w_guard, memory_order_release);
    }
    if (!track->terminal)
        w_log_end(campaign, proxy->index, track->life, true);
    track->terminal = true;
    track->proof_at = campaign->now;
    track->proof_revision = rev;
    wc_offer(proxy->index, 0);
    *goal = (WGoalState){.last = w_goal_sample(proxy, track, live)};
}

/* Never call w_final or a death notification for a phase zero.
   Honor the stock AP policy and verify the independent local readback.
   A subsequent real ending still requires its own native evidence. */
static bool w_step_apply(const Campaign *campaign, const WProxy *proxy, WLive *live,
                         const WFrame *frame) {
    unsigned i = proxy->index;
    WTrack *track = w_track(i);
    WGoalState *goal = ws.objectives + (proxy - w_proxies);
    if (track->terminal || !goal->previous || goal->previous != frame->lifetime
        || !w_step_allowed(proxy) || frame->health || track->ref.map >= W_MAPS)
        return false;
    if (live->ap.current) {
        TandemRead read = campaign->read;
        uint8_t policy;
        if (!w_playing(live) || (live->blocked & 1) || !GET(track->ref.data, 0x384, policy)
            || (policy & 1) || !w_keep(&track->ref, read))
            return false;
        w_path.ap(track->ref.data, 0, 0);
        if (!w_proxy_current(campaign, i, live) || live->ap.current
            || (uint32_t)live->ap.base != frame->base
            || (uint32_t)live->ap.maximum != frame->maximum)
            return false;
        ++ws.goal_ap;
        ++ws.ap;
    }
    if (!goal->applied && campaign->report)
        campaign->report("npc.component", i, proxy->entity, 2);
    goal->applied = frame->lifetime;
    goal->closing = (WLocalEnd){.seen = campaign->now, .revision = atomic_load(&w_revision)};
    return true;
}

/* Experimental, *observation only*. A named non-AI component may drain
   now but finish its local animation much later. The host's end MUST be
   acquired while fresh. Only the local fact "is this same thing still at
   zero, and did its own end bit arrive?" survives the short packet lease.
   No later use of a packet to write AP, send a death or complete a script. */
static void w_remember_ending(const Campaign *campaign, unsigned i, WTrack *track, unsigned rev) {
    track->terminal_due = 0;
    if (track->bar_defeat != track->bound_to || track->proof_revision != rev) {
        track->proof_revision = rev;
        track->proof_at = campaign->now;
    }
    if (track->bar_defeat != track->bound_to) {
        ws.goal_dead++;
        track->terminal = true;
        track->bar_defeat = track->dead_handled = track->bound_to;
        w_log_end(campaign, i, track->bound_to, true);
    }
}

/* Called only after a successful named check and the existing receiver.
   The receipt belongs to the current bound WGoalState, not the event number.
   A new binding zero-initializes that entire object. No time bound on a local
   animation so long as the owner is observed continuously. */
static void w_local_end(const Campaign *campaign, const WProxy *proxy, WGoalState *goal,
                        WTrack *track, const WRemote *remote, const WLive *live) {
    WLocalEnd *q = &goal->closing;
    if (!q->seen)
        return;
    const WFrame *frame = &remote->latest;
    if (campaign->host || !campaign->engine || !w_recent(campaign->now, q->seen, W_VITAL_MS)
        || q->revision != atomic_load(&w_revision) || track->terminal
        || track->verified != campaign->now || !track->bound_to
        || track->bound_to != frame->lifetime || goal->previous != track->bound_to
        || goal->applied != track->bound_to || track->set_zero || track->bar_defeat
        || !track->last_frame || track->last_frame != remote->frame || remote->when < track->bound
        || frame->health || live->ap.current || (live->blocked & 1) || (live->ended & 0x20)
        || frame->maximum != (uint32_t)live->ap.maximum || frame->base != (uint32_t)live->ap.base
        || live->seat.actor != track->ref.actor || live->seat.status != 4 || live->seat.want != 4
        || (live->seat.flags & 3)) {
        q->seen = 0;
        return;
    }
    /* Only the local seat read may renew this check. */
    q->seen = campaign->now;
    if (frame->flags == W_DRAINED && !q->serial)
        return;
    if (frame->flags != W_DEFEAT) {
        q->seen = 0;
        return;
    }
    if (q->serial != remote->frame) {
        /* w_apply_goal accepted and compared this exact fresh delivery;
           the only missing evidence was the local terminal bit. */
        if (!track->terminal_due || !w_recent(campaign->now, remote->when, W_VITAL_MS)
            || (live->ended & 7)) {
            q->seen = 0;
            return;
        }
        if (!q->serial)
            q->first = campaign->now;
        q->serial = remote->frame;
        track->terminal_due = 0;
    }
    if (!(live->ended & 7))
        return;
    WLive end;
    if (!w_proxy_current(campaign, proxy->index, &end) || !(end.ended & 7) || (end.ended & 0x20)
        || end.ap.current || end.ap.base != live->ap.base || end.ap.maximum != live->ap.maximum
        || end.seat.actor != track->ref.actor || end.seat.status != 4 || end.seat.want != 4
        || (end.seat.flags & 3) || (end.blocked & 1) || !w_keep(&track->ref, campaign->read)
        || q->revision != atomic_load(&w_revision)) {
        q->seen = 0;
        return;
    }
    q->seen = 0;
    w_remember_ending(campaign, proxy->index, track, q->revision);
    if (campaign->report && campaign->now >= q->first && campaign->now - q->first > W_VITAL_MS)
        campaign->report("npc.objective-late", proxy->index, proxy->entity,
                         campaign->now - q->first);
}

/* A host AP snapshot is an outcome of the stock collision or script, not a
   repeat of its damage. A local phase floor, owner change or immortality
   is NOT evidence that the endpoint was destroyed. Retry only with a fresh
   observation, and confirm the endpoint's real local ending bit. */
static void w_apply_goal(const Campaign *campaign, const WProxy *proxy, WLive *live) {
    unsigned i = proxy->index;
    WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const WFrame *frame = &remote->latest;
    if (!remote->frame || !w_recent(campaign->now, remote->when, W_VITAL_MS)
        || remote->when < track->bound || frame->lifetime <= track->blocked_life
        || (track->bound_to && track->bound_to != frame->lifetime)
        || (remote->frame == track->last_frame
            && (!track->terminal_due || campaign->now < track->terminal_due)))
        return;
    if (frame->base != (uint32_t)live->ap.base || frame->maximum != (uint32_t)live->ap.maximum) {
        wc_offer(i, 0);
        if (!track->terminal_due)
            ++ws.goal_diff;
        track->terminal_due = campaign->now + 72;
        return;
    }
    track->bound_to = frame->lifetime;
    track->last_frame = remote->frame;
    wc_offer(i, 0);
    WGoalState *goal = ws.objectives + (proxy - w_proxies);
    /* Never undo a locally observed destruction with an older positive.
       Once the late host appears the receipt can be returned using that
       exact lifetime, even if the short event wait already finished. */
    bool pending = !live->ap.current && wb_bound(&goal->broken, track)
                   && (goal->broken.verified || (goal->broken.zero && w_watching(campaign, goal)))
                   && (!goal->broken.host || goal->broken.host == frame->lifetime);
    if (frame->flags == W_ACTIVE
        && (pending || (goal->previous == frame->lifetime && w_watching(campaign, goal)))
        && (uint32_t)live->ap.current < frame->health) {
        /* Preserve partial hits on this one locally polled component.
           Only a real zero can cross back, not an additive damage stream. */
        if (w_playing(live) && !(live->blocked & 1)) {
            track->authority = remote->when;
            wc_offer(i, track->ref.handle);
        }
        track->terminal_due = 0;
        return;
    }
    if (frame->flags == W_DRAINED) {
        /* The local body may have loaded AFTER the original host clear.
           Use an independently verified positive local seat, a live
           first registration and at least two matched publications. */
        if (!goal->previous && !proxy->bar && remote->series >= 2 && w_watching(campaign, goal)
            && (goal->step.site >> 8) == 1 && wb_bound(&goal->broken, track) && w_playing(live)
            && !(live->blocked & 1) && !track->blocked_life
            && goal->broken.maximum == frame->maximum && goal->broken.base == frame->base
            && (!goal->broken.host || goal->broken.host == frame->lifetime))
            goal->previous = frame->lifetime;
        if (w_step_apply(campaign, proxy, live, frame))
            track->terminal_due = 0;
        else {
            if (!track->terminal_due)
                ++ws.goal_diff;
            track->terminal_due = campaign->now + 72;
        }
        return;
    }
    bool verified = true;
    if (frame->health != (uint32_t)live->ap.current
        || (!frame->health && !(live->ended & 7) && track->set_zero == frame->lifetime)) {
        unsigned previous = ws.ap;
        (void)w_health(campaign, i, remote, live);
        ws.goal_ap += ws.ap - previous;
        verified = w_proxy_current(campaign, i, live);
    }
    if (campaign->report && verified && proxy->bar
        && (!w_recent(campaign->now, track->bar_at, 1700)
            || (!frame->health && track->bar_defeat != frame->lifetime && !track->terminal_due))) {
        campaign->report("npc.bar-ap", i, live->ap.current, frame->health);
        track->bar_at = campaign->now;
    }
    if (!verified || frame->base != (uint32_t)live->ap.base
        || frame->maximum != (uint32_t)live->ap.maximum
        || frame->health != (uint32_t)live->ap.current || (!frame->health && !(live->ended & 7))) {
        if (!track->terminal_due)
            ++ws.goal_diff;
        track->terminal_due = campaign->now + 72;
        return;
    }
    track->terminal_due = 0;
    if (!frame->health) {
        w_remember_ending(campaign, i, track, atomic_load(&w_revision));
    } else if (w_playing(live) && !(live->blocked & 1)) {
        goal->previous = frame->lifetime;
        goal->applied = 0;
        track->authority = remote->when;
        wc_offer(i, track->ref.handle);
    }
}

static bool w_seat_goal(const Campaign *campaign, const WArea *area, const WProxy *proxy,
                        WLive *live) {
    unsigned i = proxy->index;
    WTrack *track = w_track(i);
    WRef actor_ref;
    enum WEndpointCheck probe = w_named_endpoint(campaign, area, proxy, &actor_ref, live);
    if (probe != WE_OK) {
        ++ws.goal_missed;
        wc_offer(i, 0);
        track->verified = 0;
        if (campaign->report && !w_recent(campaign->now, track->noticed, 3000)) {
            campaign->report("npc.objective-miss", i, proxy->bar, campaign->mission);
            campaign->report("npc.objective-check", i, probe, campaign->mission);
            track->noticed = campaign->now;
        }
        return false;
    }
    if (!track->ref.actor || !w_same_ref(&track->ref, &actor_ref)
        || (track->terminal && w_playing(live))) {
        if (ws.spawn == UINT32_MAX)
            return false;
        if (campaign->host && track->ref.actor) {
            if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
                return false;
            w_run.credit[i] = (WCredit){0};
            atomic_flag_clear_explicit(&w_guard, memory_order_release);
        }
        uint32_t prior = track->bound_to ? track->bound_to : track->blocked_life;
        *track = (WTrack){
            .ref = actor_ref, .life = ++ws.spawn, .bound = campaign->now, .blocked_life = prior};
        wc_offer(i, 0);
        ws.objectives[proxy - w_proxies] = (WGoalState){0};
    }
    track->seen = ws.sweep;
    track->role_area = (uint32_t)(area - ws.areas);
    track->verified = campaign->now;
    return true;
}

static void w_tick_objectives(const Campaign *campaign) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || campaign->scene != campaign->peer_scene)
        return;
    const WArea *area = NULL;
    WObjectives output = {0};
    unsigned chosen[W_BURST];
    /* A rotating independent read budget keeps a crowd or repeated bad
       controller from starving a late-attached generator. The largest
       authored span here is 17 targets. No slots consumed from w_pulse. */
    unsigned budget = 4, start = ws.next_goal;
    for (unsigned n = 0; n < W_COUNT(w_proxies) && output.header.count < W_BURST; n++) {
        unsigned k = (start + n) % W_COUNT(w_proxies);
        const WProxy *proxy = w_proxies + k;
        if (proxy->mst != route->mst)
            continue;
        if (!area && !(area = w_event_area(campaign)))
            return;
        WGoalState *goal = ws.objectives + k;
        WTrack *track = w_track(proxy->index);
        const WRemote *remote = w_remote(proxy->index);
        if (!campaign->host && track->terminal_due
            && !w_recent(campaign->now, remote->when, W_VITAL_MS)) {
            track->terminal_due = 0;
            ++ws.goal_expired;
        }
        TandemRead read = campaign->read;
        WSlot row;
        if (!GET(area->slots, 16u * (proxy->index - w_maps[area->map].first), row)) {
            goal->closing.seen = 0;
            continue;
        }
        if (!row.actor || (track->ref.actor && row.actor != track->ref.actor) || row.status != 4
            || row.want != 4 || (row.flags & 3))
            goal->closing.seen = 0;
        if (!row.actor) {
            wc_offer(proxy->index, 0);
            if (!campaign->host || !w_empty_endpoint(campaign, area, proxy))
                continue;
        } else {
            if (row.status != 4 || row.want != 4 || (row.flags & 3)) {
                wc_offer(proxy->index, 0);
                continue;
            }
            if (!budget)
                continue;
            if (!track->verified && !track->rush && w_recent(campaign->now, track->sampled, 72))
                continue;
            bool dirty = track->rush || row.actor != track->ref.actor || track->seen != ws.sweep
                         || (track->terminal && track->proof_revision != atomic_load(&w_revision))
                         || (!campaign->host
                             && ((remote->frame > track->last_frame && remote->when >= track->bound
                                  && remote->latest.lifetime > track->blocked_life
                                  && w_recent(campaign->now, remote->when, W_VITAL_MS)
                                  && (!track->terminal_due || campaign->now >= track->terminal_due))
                                 || (track->terminal_due && campaign->now >= track->terminal_due)));
            if (!dirty && w_recent(campaign->now, track->sampled, 65))
                continue;
            budget--;
            ws.next_goal = (k + 1) % W_COUNT(w_proxies);
            track->rush = false;
            track->sampled = campaign->now;
            WLive live;
            if (!w_seat_goal(campaign, area, proxy, &live)) {
                goal->closing.seen = 0;
                continue;
            }
            track->sampled = campaign->now;
            wb_observe(campaign, proxy, goal, track, &live);
            if (!campaign->host) {
                w_apply_goal(campaign, proxy, &live);
                w_local_end(campaign, proxy, goal, track, remote, &live);
                continue;
            }
            if (goal->step.paired) {
                w_accept_step(campaign, proxy, goal, track, &live);
                if (!track->verified)
                    continue;
            }
            if (w_playing(&live) && !(live.blocked & 1)) {
                track->authority = campaign->now;
                wc_offer(proxy->index, track->ref.handle);
                goal->observed = 0;
                WObjective current = w_goal_sample(proxy, track, &live);
                if (track->sent && !memcmp(&goal->last, &current, sizeof(current))
                    && campaign->now < goal->retry)
                    continue;
                goal->last = current;
            } else if (!live.ap.current && !(live.ended & 7) && !track->terminal && goal->observed
                       && goal->life == track->life && goal->revision == atomic_load(&w_revision)
                       && w_recent(campaign->now, goal->observed, 4000)
                       && campaign->now > goal->observed
                       && goal->last.maximum == (uint32_t)live.ap.maximum
                       && goal->last.base == (uint32_t)live.ap.base) {
                wc_offer(proxy->index, 0);
                if (track->sent && goal->last.flags == W_DRAINED && campaign->now < goal->retry)
                    continue;
                goal->last = w_goal_sample(proxy, track, &live);
                goal->last.flags = W_DRAINED;
            } else {
                wc_offer(proxy->index, 0);
                w_goal_end(campaign, proxy, &live);
                if (!track->terminal || live.ap.current || !(live.ended & 7))
                    continue;
            }
        }
        if (track->terminal
            && (track->proof_revision != atomic_load(&w_revision) || goal->deliveries >= 3
                || !w_recent(campaign->now, track->proof_at, 4200) || campaign->now < goal->retry))
            continue;
        unsigned j = output.header.count++;
        chosen[j] = k;
        output.row[j] = goal->last;
    }
    if (!output.header.count || !w_anchors(campaign)
        || !w_area_same(campaign->image, campaign->read, &ws.index, area))
        return;
    bool ok = w_send(campaign, W_OBJECTIVE, &output.header, sizeof(WObjective));
    for (unsigned j = 0; j < output.header.count; j++) {
        unsigned k = chosen[j];
        WTrack *s = w_track(w_proxies[k].index);
        WGoalState *g = ws.objectives + k;
        s->sent = ok;
        if (!ok) {
            g->retry = campaign->now + 32;
            continue;
        }
        ++ws.goal_sent;
        if (campaign->report && w_proxies[k].bar
            && (!w_recent(campaign->now, s->bar_at, 1700) || (s->terminal && !g->deliveries))) {
            campaign->report("npc.bar", w_proxies[k].index, g->last.health, g->last.maximum);
            s->bar_at = campaign->now;
        }
        if (s->terminal) {
            g->deliveries++;
            g->retry = campaign->now + (g->deliveries == 1 ? 700 : 1400);
        } else
            g->retry = campaign->now + 215;
    }
}
#endif
