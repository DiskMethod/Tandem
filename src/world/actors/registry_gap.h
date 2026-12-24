#ifndef TANDEM_WORLD_REGISTRY_GAP_H
#define TANDEM_WORLD_REGISTRY_GAP_H
#include "game/parts.h"

/* Why is a previously published actor missing from one copy? Inspect
   registration separately from rendering or simulation. One observation
   can explain why a lease was refused; it cannot reassign the lease.
   No OS reads on F9 or on the receiving network thread. */
enum {
    WR_NOT_SAMPLED,
    WR_UNNAMED,
    WR_UNLISTED,
    WR_OTHER,
    WR_EMPTY,
    WR_HERE,
    WR_UNREADABLE,
    WR_CONFLICT,
    WR_PER_SCAN = 2
};

/* Preserve existing F9 records where both ordinals fit. Never let the
   ninth seat bit spill into the source ordinal on a large map. */
#define WR_WIDE_RECORD (UINT64_C(1) << 62)

static inline uint64_t wr_record(Ac6Origin source) {
    uint64_t part = source.part + 1u;
    if (source.ordinal <= UINT8_MAX && source.seat <= UINT8_MAX)
        return (part << 16) | ((uint32_t)source.ordinal << 8) | source.seat;
    return WR_WIDE_RECORD | (part << 32) | ((uint32_t)source.ordinal << 16) | source.seat;
}

static unsigned wr_inspect(const Campaign *campaign, const WRoute *route, const WArea *area,
                           unsigned i, uint64_t *source) {
    if (source)
        *source = 0;
    uint16_t number = wr_labels[i];
    if (!number)
        return WR_UNNAMED;
    if (number == UINT16_MAX)
        return WR_CONFLICT;
    unsigned first = w_maps[area->map].first;
    if (i < first || i - first >= w_maps[area->map].count)
        return WR_UNREADABLE;
    TandemRead read = campaign->read;
    Ac6Registration r = ac6_registration(read, area->area.bucket,
                                         (210000u + route->mst) * 10000u + number, AC6_DIRECT, 0);
    if (r.status == AC6_REPEATED)
        return WR_CONFLICT;
    if (r.status == AC6_MISSING)
        return WR_UNLISTED;
    if (r.status != AC6_REGISTERED)
        return WR_UNREADABLE;
    if (r.slot != area->slots + 16u * (i - first))
        return WR_OTHER;
    uintptr_t actor;
    if (!GET(r.slot, 0, actor))
        return WR_UNREADABLE;
    if (!actor)
        return WR_EMPTY;
    Ac6Head h;
    if (!GET(actor, 0, h) || !h.id || (uint32_t)h.id == UINT32_MAX || h.slot != r.slot
        || !ac6_same_actor(read, actor, r.slot, h.id))
        return WR_UNREADABLE;
    Ac6Origin record;
    if (source
        && ac6_placement_source(read, area->area.bucket, w_maps[area->map].count, i - first, r.slot,
                                actor, h.id, &record))
        *source = wr_record(record);
    return WR_HERE;
}

static void wr_gaps(const Campaign *campaign) {
    if (!campaign->engine || !wl.map.count || !wl_same(campaign))
        return;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return;
    const WArea *area = NULL;
    int map = w_route_map(route);
    for (unsigned j = 0; j < ws.count; j++)
        if ((int)ws.areas[j].map == map) {
            area = ws.areas + j;
            break;
        }
    if (!area || w_maps[area->map].first != wl.map.first)
        return;
    unsigned budget = WR_PER_SCAN, start = wl.review;
    for (unsigned j = 0; j < wl.map.count && budget; j++) {
        unsigned n = (start + j) % wl.map.count, i = wl.map.first + n;
        WLEntity *entity = wl.entry + n;
        if (!w_slots[i] || !entity->truth.life || entity->truth.state != WORLD_ACTIVE
            || (wl_body(campaign, i, entity) == BODY_PRESENT && !wl_requested(campaign, entity)))
            continue;
        uint64_t source = 0;
        unsigned state = wr_inspect(campaign, route, area, i, &source);
        if (!w_area_same(campaign->image, campaign->read, &ws.index, area))
            return;
        entity->registered_at = campaign->now;
        entity->registered_life = entity->truth.life;
        entity->registration = (uint8_t)state;
        entity->origin_observation = source;
        wl.review = (n + 1) % wl.map.count;
        budget--;
    }
}

static unsigned wr_gap_status(const Campaign *campaign, const WLEntity *entity) {
    return entity->truth.state == WORLD_ACTIVE && entity->registered_life == entity->truth.life
                   && w_recent(campaign->now, entity->registered_at, W_SCAN * 2)
               ? entity->registration
               : WR_NOT_SAMPLED;
}
#endif
