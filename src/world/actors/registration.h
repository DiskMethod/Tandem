#ifndef TANDEM_WORLD_REGISTRATION_H
#define TANDEM_WORLD_REGISTRATION_H
#include "game/registry.h"

/* Keep script operands, authored candidates, local registrations and resident actors distinct.
 * Patrol uses a direct lookup even where another action accepts a group. All resolution stays on
 * the game thread. */
static inline bool wr_group(uint32_t local) {
    return local < 10000 && ac6_group_operand(local);
}

static inline bool wr_order_address(const WSubject *subject, uint16_t verb) {
    if (!subject || !subject->count || subject->count > W_BUCKET_LIMIT || subject->entity < 200
        || subject->entity >= 10000 || (subject->named && subject->count != 1))
        return false;
    switch (verb) {
        case WO_PATROL:
        case WO_POINT:
            return subject->named;
        case WO_AI:
        case WO_ALLOW:
        case WO_DEFAULT:
        case WO_SHOW:
        case WO_FADE:
            return !!subject->named != wr_group(subject->entity);
        default:
            return false;
    }
}

/* A directory hit does not prove AP, residency or simulation authority. Recheck the reverse
 * association after lookup to catch replacement. */
static bool wr_direct(const Campaign *campaign, const WRef *actor_ref, const uint32_t key[3]) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || !campaign->engine || !ac6_ordinary_key(key) || !actor_ref
        || actor_ref->map >= W_MAPS || actor_ref->map != (unsigned)w_route_map(route)
        || actor_ref->index >= w_maps[actor_ref->map].count)
        return false;
    uint32_t local = key[0] - (210000u + route->mst) * 10000u;
    return local && local < 10000
           && ac6_named_actor(campaign->read, w_path.entity, key, actor_ref->actor, actor_ref->slot,
                              actor_ref->handle);
}

static inline uintptr_t wr_member(TandemRead read, uintptr_t bucket, uint32_t n, uintptr_t slot) {
    Ac6Registration match = ac6_registration(read, bucket, n, AC6_GROUP, slot);
    return match.status == AC6_REGISTERED ? match.node : 0;
}

/* Local-only evidence, scoped to an already bound WRef. The caller keeps
   the node with that binding, never dereferences a cached node, and
   rechecks the tree and the body immediately before a corrective action. */
static uintptr_t wr_registration(const Campaign *campaign, const WArea *area, const WRoute *route,
                                 const WOrder *o, const WRef *actor_ref) {
    const WSubject *subject = w_subject(route, o->subject);
    if (!campaign->engine || !wr_order_address(subject, o->verb) || area->map >= W_MAPS
        || area->map != actor_ref->map || w_maps[area->map].first + actor_ref->index != o->placement
        || area->slots + 16u * actor_ref->index != actor_ref->slot)
        return 0;
    const uint32_t key[3] = {(210000u + route->mst) * 10000u + o->subject, 0, UINT16_MAX};
    if (subject->named)
        return wr_direct(campaign, actor_ref, key) ? actor_ref->slot : 0;
    uintptr_t node = wr_member(campaign->read, area->area.bucket, key[0], actor_ref->slot);
    return node && w_keep(actor_ref, campaign->read) ? node : 0;
}
#endif
