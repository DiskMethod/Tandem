/* Match encounter phases to live observations, not just a displayed health value. */
static int w_event_map(const Campaign *campaign) {
    const WRoute *route = w_session(campaign) ? w_route(campaign->mission) : NULL;
    return route ? w_route_map(route) : -1;
}

static const WArea *w_event_area(const Campaign *campaign) {
    int map = w_event_map(campaign);
    if (map < 0 || !w_anchors(campaign))
        return NULL;
    for (unsigned k = 0; k < ws.count; k++)
        if (ws.areas[k].map == (unsigned)map
            && w_area_same(campaign->image, campaign->read, &ws.index, &ws.areas[k]))
            return ws.areas + k;
    return NULL;
}

bool world_encounter(const Campaign *campaign) {
    return w_event_area(campaign) != NULL;
}

#include "world/behavior/activation.h"

/* 4:1009 returns zero on missing actors or modules. Such a fallback must
   never qualify as proof that a campaign barrier really reached zero. */
typedef struct {
    float maximum, current;
    uintptr_t module;
} WShield;

static bool w_shield(const Campaign *campaign, const WRef *actor_ref, WShield *result) {
    TandemRead read = campaign->read;
    uintptr_t barrier, again;
    WShield b;
    if (!GET(actor_ref->modules, 0x148, barrier)
        || !w_owned(campaign->image, read, barrier, W_BARRIER, actor_ref->actor)
        || !GET(barrier, 0x60, b.maximum) || !(b.maximum > 0.00000012f && b.maximum <= 10000000.f)
        || !GET(barrier, 0x84, b.current) || !(b.current >= -.000101f && b.current <= b.maximum)
        || !GET(actor_ref->modules, 0x148, again) || again != barrier)
        return false;
    b.module = barrier;
    *result = b;
    return true;
}

static bool w_needs_shield(const Campaign *campaign, unsigned i, uint32_t entity) {
    const TDActor *rule = td_actor(campaign->mission, w_slots[i]);
    return rule && rule->shield && rule->entity == entity;
}

static bool w_event(const Campaign *campaign, uint32_t entity, bool barrier) {
    const WArea *area = w_event_area(campaign);
    if (!area || !entity)
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject)
        return !barrier && w_objective_event(campaign, area, entity);
    const WMap *map = w_maps + area->map;
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        WTrack *track = w_track(i);
        WRemote *remote = w_remote(i);
        if (!track->ref.actor || track->ref.map != area->map)
            continue;
        if (!campaign->host
            && (!track->bound_to || track->bound_to != remote->latest.lifetime
                || !track->last_frame))
            continue;
        WLive live;
        if (w_current(campaign, i, &live)) {
            WShield shield;
            /* Presence is not evidence of an already confirmed terminal
               while a different local phase or occupant is still live. */
            if (!campaign->host && (remote->latest.flags & W_DEFEAT)
                && (live.ap.current || !(live.ended & 7) || track->bar_defeat != track->bound_to
                    || track->proof_revision != atomic_load(&w_revision)))
                continue;
            if ((!campaign->host
                 && ((uint32_t)live.ap.maximum != remote->latest.maximum
                     || (uint32_t)live.ap.base != remote->latest.base
                     || !w_recent(campaign->now, remote->when, W_VITAL_MS)))
                || (barrier && (!w_playing(&live) || !w_shield(campaign, &track->ref, &shield)))
                || (!barrier && live.ap.current && w_needs_shield(campaign, i, entity)
                    && !w_shield(campaign, &track->ref, &shield)))
                continue;
            return true;
        }
        if (barrier)
            continue;
        /* A just-retired body is acceptable only with a real terminal
           receipt and a still-empty slot in the same verified map. */
        TandemRead read = campaign->read;
        uintptr_t current;
        if (track->ref.slot != area->slots + 16u * (i - map->first)
            || !GET(track->ref.slot, 0, current) || current)
            continue;
        if (!campaign->host) {
            if (track->bar_defeat == track->bound_to && (remote->latest.flags & W_DEFEAT)
                && track->proof_revision == atomic_load(&w_revision)
                && w_recent(campaign->now, track->proof_at, 4200))
                return true;
        } else
            for (unsigned k = 0; k < W_CUES; k++) {
                WTerminal *t = ws.terminal + k;
                if (t->index == i && t->frame.lifetime == track->life
                    && t->revision == atomic_load(&w_revision)
                    && w_recent(campaign->now, t->recorded, 4200))
                    return true;
            }
    }
    return false;
}

bool world_event(const Campaign *campaign, uint32_t entity) {
    return w_event(campaign, entity, false);
}

bool world_event_shield(const Campaign *campaign, uint32_t entity) {
    return w_event(campaign, entity, true);
}

static bool w_aligned(const Campaign *campaign, const WArea *area, unsigned i) {
    if (i >= W_MAX || !wl_owner_ok(i, campaign->host ? w_track(i)->life : w_track(i)->bound_to))
        return false;
    const WTrack *track = w_track(i);
    WLive live;
    if (!track->ref.actor || track->ref.map != area->map || track->terminal
        || !w_current(campaign, i, &live) || !w_playing(&live) || (live.blocked & 1))
        return false;
    if (campaign->host)
        return true;
    const WRemote *remote = w_remote(i);
    const WFrame *frame = &remote->latest;
    if (!track->bound_to || track->bound_to != frame->lifetime || !track->last_frame
        || track->last_frame != remote->frame || !w_recent(campaign->now, w_motion_at(remote), 250)
        || track->authority != w_motion_at(remote) || !(frame->flags & W_ACTIVE)
        || track->dead_handled == frame->lifetime || frame->maximum != (uint32_t)live.ap.maximum
        || frame->base != (uint32_t)live.ap.base || frame->placement != live.spawn)
        return false;
    double squared = 0;
    for (unsigned k = 0; k < 3; k++) {
        double d = (double)live.pos[k] - campaign->center[k] - .001 * frame->point[k];
        squared += d * d;
    }
    return squared <= 8. * 8.;
}

static bool w_phase_subject(const Campaign *campaign, const WRoute *route, unsigned i,
                            uint32_t entity);

uint32_t world_controller_life(const Campaign *campaign, uint32_t entity) {
    if (!campaign || !campaign->engine || campaign->scene != campaign->peer_scene)
        return 0;
    const WArea *area = w_event_area(campaign);
    if (!area)
        return 0;
    const WRoute *route = w_route(campaign->mission);
    const WSubject *subject = w_subject(route, entity);
    if (!subject || !subject->named || subject->count != 1)
        return 0;
    unsigned i = w_members[subject->first];
    if (!w_phase_subject(campaign, route, i, entity))
        return 0;
    const WTrack *track = w_track(i);
    if (!wl_owner_ok(i, campaign->host ? track->life : track->bound_to))
        return 0;
    WLive live;
    WShield shield;
    if (!track->ref.actor || track->ref.map != area->map
        || (w_needs_shield(campaign, i, entity) && !w_shield(campaign, &track->ref, &shield))
        || track->terminal || !w_current(campaign, i, &live) || !w_playing(&live))
        return 0;
    if (campaign->host)
        return track->sent && (track->phase & W_ACTIVE) ? track->life : 0;
    const WRemote *remote = w_remote(i);
    const WFrame *frame = &remote->latest;
    return track->bound_to && track->bound_to == frame->lifetime && track->last_frame
                   && (frame->flags & W_ACTIVE) && w_recent(campaign->now, remote->when, W_VITAL_MS)
                   && frame->maximum == (uint32_t)live.ap.maximum
                   && frame->base == (uint32_t)live.ap.base && live.spawn == frame->placement
               ? track->bound_to
               : 0;
}

bool world_event_aligned(const Campaign *campaign, uint32_t entity) {
    const WArea *area = w_event_area(campaign);
    if (!area)
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    return subject && subject->named && subject->count == 1
           && w_aligned(campaign, area, w_members[subject->first]);
}

/* Waypoints concern a moving NPC, not just an event number. The host
   must already have published the living placement. Return the same
   host lifetime on the wing only for the applied, current pose. */
uint32_t world_aligned_life(const Campaign *campaign, uint32_t entity) {
    if (!campaign || !campaign->engine || !campaign->scene
        || campaign->scene != campaign->peer_scene)
        return 0;
    const WArea *area = w_event_area(campaign);
    if (!area)
        return 0;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject || !subject->named || subject->count != 1)
        return 0;
    unsigned i = w_members[subject->first];
    if (!w_aligned(campaign, area, i))
        return 0;
    const WTrack *track = w_track(i);
    return campaign->host ? (track->sent && (track->phase & W_ACTIVE) ? track->life : 0)
                          : track->bound_to;
}

bool world_alert(const Campaign *campaign, uint32_t group) {
    const WArea *area = w_event_area(campaign);
    if (!area)
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), group);
    if (!subject || subject->named)
        return false;
    /* Rotating, bounded checks: a deliberately distant or inactive first
       group member must not obstruct the whole party or stall the frame. */
    unsigned budget = 3;
    for (unsigned j = 0; j < subject->count && budget; j++) {
        unsigned i = w_members[subject->first + (campaign->now / 25 + j) % subject->count];
        const WTrack *track = w_track(i);
        if (track->seen != ws.sweep || !track->ref.actor || track->terminal
            || (campaign->host ? !(track->phase & W_ACTIVE)
                               : !w_recent(campaign->now, track->authority, 250)))
            continue;
        --budget;
        if (w_aligned(campaign, area, i))
            return true;
    }
    return false;
}
