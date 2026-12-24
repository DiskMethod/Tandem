#ifndef TANDEM_WORLD_ACTIVATION_H
#define TANDEM_WORLD_ACTIVATION_H

/* Included only by world.c. Checks a *previously dispatched local order*.
   The ordinary roster deliberately ignores disabled seats. Keep that rule;
   an inactive actor can never receive damage, shots or poses via this path. */
typedef struct {
    WRef ref;
    uintptr_t cache, plan, steering, service, registration;
    WPointSeal point;
    uint32_t observed, accepted;
    uint8_t removed, standard, loaded, disabled, ai, state, want;
} WOrderSample;

static bool w_order_member(const WRoute *route, const WOrder *o) {
    const WSubject *subject = w_subject(route, o->subject);
    if (!wr_order_address(subject, o->verb) || o->placement >= W_MAX || !w_slots[o->placement])
        return false;
    for (unsigned j = 0; j < subject->count; j++)
        if (w_members[subject->first + j] == o->placement)
            return true;
    return false;
}

static bool w_order_shape(const WOrder *o) {
    if (!o)
        return false;
    float seconds;
    memcpy(&seconds, &o->duration, 4);
    if (o->verb == WO_FADE)
        return o->value == 1 && seconds >= .1f && seconds <= 8.f;
    if (o->verb == WO_POINT)
        return o->value >= 2000 && o->value < 3000 && seconds >= 1.f && seconds <= 99999.f;
    if (o->duration)
        return false;
    if (o->verb == WO_PATROL)
        return o->value >= 3000 && o->value < 4000;
    if (o->verb == WO_ALLOW)
        return !o->value;
    return o->value == 1 && (o->verb == WO_AI || o->verb == WO_SHOW || o->verb == WO_DEFAULT);
}

static bool w_route_key(uint32_t base, const uint32_t key[3]) {
    return !key[1] && (uint16_t)key[2] == UINT16_MAX
           && (!key[0] || (key[0] >= base + 3000 && key[0] < base + 4000));
}

static enum WOrderStatus w_order_route(const Campaign *campaign, const WOrder *o,
                                       const WRoute *route, WOrderSample *s) {
    /* A controller can record a request even if route lookup fails. Require the accepted route as
     * well. */
    TandemRead read = campaign->read;
    const WRef *actor_ref = &s->ref;
    uintptr_t link, owner, repo;
    uint32_t cached[3], accepted[3];
    uint8_t assigned;
    uint32_t base = (210000u + route->mst) * 10000u, expected = base + o->value;
    if (!GET(actor_ref->actor, 0x18, s->cache) || !GET(actor_ref->modules, 0x38, s->service)
        || !GET(s->service, 8, owner) || owner != actor_ref->actor
        || !GET(actor_ref->actor, 0x3d0, link) || !GET(link, 0x1a0, s->plan)
        || !GET(s->plan, 0x3340, s->steering) || !valid(s->steering)
        || !GET(campaign->image, 0x4e09630, repo) || !valid(repo) || !GET(s->cache, 0xb0, cached)
        || !w_route_key(base, cached) || !GET(s->plan, 0x48c0, assigned) || assigned > 1
        || (assigned && (!GET(s->plan, 0x48cc, accepted) || !w_route_key(base, accepted))))
        return WO_UNBOUND;
    s->observed = cached[0];
    s->accepted = assigned ? accepted[0] : 0;
    if (s->accepted == expected)
        return s->observed == expected ? WO_MATCH : WO_DENIED;
    /* A different pending order is not a stuck helicopter. Never re-route
       a vehicle if AC6 has already started working on another assignment. */
    if (s->observed && s->observed != expected && s->observed != s->accepted)
        return WO_DENIED;
    return WO_DIFFERENT;
}

#include "world/behavior/destination.h"

static enum WOrderStatus w_order_read(const Campaign *campaign, const WOrder *o, WOrderSample *s) {
    if (!campaign || !campaign->engine || !campaign->read || campaign->now != ws.now
        || (campaign->down && campaign->peer_down))
        return WO_WAIT;
    const WArea *area = w_event_area(campaign);
    if (!area)
        return WO_WAIT;
    TandemRead read = campaign->read;
    const WRoute *route = w_route(campaign->mission);
    const WMap *map = w_maps + area->map;
    unsigned i = o->placement;
    if (!w_order_member(route, o) || i < map->first || i >= map->first + map->count)
        return WO_DENIED;
    unsigned local = i - map->first;
    WSlot seat;
    if (!GET(area->slots, 16u * local, seat))
        return WO_UNBOUND;
    if (!seat.actor)
        return WO_ABSENT; /* no entity allocation or replacement */
    if (seat.actor == campaign->self->actor || seat.actor == campaign->guest->actor)
        return WO_DENIED;
    /* A dormant or staged actor may have a verified placement before its transform is ready. Avoid
     * transitional loading and unloading states. */
    bool streaming = o->verb == WO_ALLOW || o->verb == WO_DEFAULT;
    bool dormant = seat.status != 4;
    if (dormant && (!streaming || !ac6_streamable(&seat)))
        return WO_LOADING;
    WBindReport why;
    WLive now;
    WRef *actor_ref = &s->ref;
    uint8_t fading, override, teardown;
    s->disabled = seat.flags & 1;
    s->state = seat.status;
    s->want = seat.want;
    if (!w_bind_visibility(campaign, area, local, &seat, actor_ref, &why, s->disabled, dormant)
        || !GET(actor_ref->actor, 0x20, s->removed) || s->removed > 1
        || !GET(actor_ref->actor, 0x21, s->standard) || s->standard > 1
        || !GET(actor_ref->actor, 0x369, s->loaded) || !GET(actor_ref->actor, 0x34c, fading)
        || !GET(actor_ref->actor, 0x45c1, teardown) || !GET(actor_ref->actor, 0x462e, override)
        || !GET(actor_ref->control, 0x118, s->ai))
        return WO_UNBOUND;
    if ((teardown & 0xc0) || override)
        return WO_DENIED;
    if (dormant) {
        WSlot check;
        if (s->loaded & 1)
            return WO_LOADING;
        if (!GET(actor_ref->actor, 0x365, now.retiring) || !GET(actor_ref->actor, 0x366, now.ended)
            || !GET(actor_ref->data, 0x278, now.ap) || now.ap.maximum < 1
            || now.ap.maximum > 10000000 || now.ap.current > now.ap.maximum
            || !GET(actor_ref->slot, 0, check) || memcmp(&check, &seat, sizeof seat))
            return WO_UNBOUND;
    } else if (!w_live_visibility(campaign, actor_ref, &now, s->disabled)
               || memcmp(&seat, &now.seat, sizeof seat))
        return WO_UNBOUND;
    const WTrack *track = w_cached(i);
    const WRemote *remote = w_received(i);
    if (now.ap.current <= 0 || (now.ended & 0x27) || (now.retiring & 0x40)
        || (track->ref.actor == actor_ref->actor && track->ref.handle == actor_ref->handle
            && track->terminal)
        || (!campaign->host && remote->frame && (remote->latest.flags & W_DEFEAT)))
        return WO_RETIRED;
    if ((seat.flags & 2) || fading)
        return WO_LOADING;
    s->registration = wr_registration(campaign, area, route, o, actor_ref);
    if (!s->registration || !w_area_same(campaign->image, read, &ws.index, area))
        return WO_UNBOUND;
    bool loaded = seat.want == 4 && (s->loaded & 1);
    /* A streaming preference may be retried only on a fully typed, still
       alive local body. "Requested" isn't evidence that it loaded. */
    if (o->verb == WO_ALLOW) {
        if (s->removed)
            return WO_DIFFERENT;
        return loaded ? WO_MATCH : WO_LOADING;
    }
    if (s->removed)
        return WO_LOADING;
    if (o->verb == WO_DEFAULT) {
        if (!s->standard)
            return WO_DIFFERENT;
        return loaded ? WO_MATCH : WO_LOADING;
    }
    if (!loaded)
        return WO_LOADING;
    if (o->verb == WO_SHOW || o->verb == WO_FADE)
        return s->disabled ? WO_DIFFERENT : WO_MATCH;
    if (s->disabled)
        return WO_LOADING;
    if (o->verb == WO_AI)
        return (s->ai & 1) ? WO_MATCH : WO_DIFFERENT;
    if (o->verb == WO_POINT)
        return w_order_point(campaign, o, route, s);
    return w_order_route(campaign, o, route, s);
}

enum WOrderStatus world_order(const Campaign *campaign, const WOrder *o, WOrderOwner *owner,
                              const WOrderPermit *permit) {
    if (!owner || !w_order_shape(o))
        return WO_DENIED;
    WOrderSample a = {0}, b = {0};
    enum WOrderStatus state = w_order_read(campaign, o, &a);
    if (state != WO_DIFFERENT && state != WO_MATCH) {
        if (owner->actor && state == WO_ABSENT)
            return WO_RETIRED;
        return state;
    }
    if (!owner->actor) {
        owner->actor = a.ref.actor;
        owner->handle = a.ref.handle;
        owner->registration = a.registration;
        owner->slot = a.ref.slot;
        owner->module = a.ref.modules;
        owner->data = a.ref.data;
        owner->control = a.ref.control;
        owner->command = a.ref.command;
        owner->policy = a.ref.policy;
        owner->logic = a.ref.logic;
        owner->cache = a.cache;
        owner->plan = a.plan;
        owner->steering = a.steering;
        owner->service = a.service;
        owner->point = a.point;
    }
    /* Two samples of one actor are not two samples of one route.
       AC6 can replace a planner or a steering service while a command
       is outstanding. The old order must not attach to the new one. */
    if (owner->registration != a.registration || owner->actor != a.ref.actor
        || owner->handle != a.ref.handle || owner->slot != a.ref.slot
        || owner->module != a.ref.modules || owner->data != a.ref.data
        || owner->control != a.ref.control || owner->command != a.ref.command
        || owner->policy != a.ref.policy || owner->logic != a.ref.logic || owner->cache != a.cache
        || owner->plan != a.plan || owner->steering != a.steering || owner->service != a.service
        || (o->verb == WO_POINT && memcmp(&owner->point, &a.point, sizeof a.point)))
        return WO_RETIRED;
    if (state == WO_MATCH)
        return state;
    if (!owner->sampled) {
        owner->observed = a.observed;
        owner->accepted = a.accepted;
        owner->sampled = true;
        return WO_DIFFERENT; /* at least two real snapshots, even with a permit */
    }
    if (owner->observed != a.observed || owner->accepted != a.accepted)
        return WO_DENIED;
    if (!order_current(permit))
        return WO_DIFFERENT;
    /* Story's ordering proof belongs to the same live incarnation as
       this local planner. A streamed replacement must start over. */
    if (campaign->step && (o->verb == WO_AI || o->verb == WO_PATROL || o->verb == WO_POINT)) {
        const WTrack *tracked = w_track(o->placement);
        if (tracked->ref.actor != a.ref.actor || tracked->ref.slot != a.ref.slot
            || tracked->ref.modules != a.ref.modules || tracked->ref.handle != a.ref.handle
            || !ct_live(campaign, o->placement, campaign->host ? tracked->life : tracked->bound_to))
            return WO_DIFFERENT;
    }
    /* Re-resolve the complete map, placement, actor graph and current
       condition just before calling the stock *single actor* path.
       No group-wide reissue: siblings may already be dead or retreating. */
    if (w_order_read(campaign, o, &b) != WO_DIFFERENT || a.registration != b.registration
        || !w_same_ref(&a.ref, &b.ref) || a.cache != b.cache || a.plan != b.plan
        || a.steering != b.steering || a.service != b.service
        || (o->verb == WO_POINT && memcmp(&a.point, &b.point, sizeof a.point))
        || a.observed != b.observed || a.accepted != b.accepted || a.disabled != b.disabled
        || a.loaded != b.loaded || a.ai != b.ai || a.removed != b.removed
        || a.standard != b.standard || a.state != b.state || a.want != b.want
        || !order_current(permit))
        return WO_DENIED;
    uintptr_t actor = b.ref.actor;
    switch (o->verb) {
        case WO_ALLOW:
            w_path.stream_out(actor, 0);
            break;
        case WO_DEFAULT:
            w_path.default_read(actor, 1);
            break;
        case WO_SHOW:
            w_path.visibility(actor, 0);
            break;
        case WO_FADE: {
            float seconds;
            memcpy(&seconds, &o->duration, 4);
            w_path.fade(actor, 0, seconds);
            break;
        }
        case WO_AI:
            w_path.think(actor, 1);
            break;
        case WO_POINT: {
            /* The assignment uses two aligned local vectors, not a partner's transform. Only a
             * later observation can confirm it took effect. */
            _Alignas(16) float point[4], direction[4];
            memcpy(point, b.point.target, sizeof point);
            memcpy(direction, b.point.target + 4, sizeof direction);
            direction[3] = 0;
            w_path.point(actor, point, direction, b.point.target[7]);
            break;
        }
        case WO_PATROL: {
            const uint32_t key[3] = {
                (210000u + w_route(campaign->mission)->mst) * 10000u + o->value, 0, 65535};
            w_path.patrol(actor, key);
            break;
        }
        default:
            return WO_DENIED;
    }
    return WO_SENT;
}
#endif
