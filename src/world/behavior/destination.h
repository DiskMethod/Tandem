#ifndef TANDEM_WORLD_DESTINATION_H
#define TANDEM_WORLD_DESTINATION_H

/* This command assigns a point. It is not a patrol, a home setting or proof of arrival. Accept only
 * a fixed, unattached region. */
typedef struct {
    uintptr_t left, parent, right;
    uint8_t color, sentinel, pad[6];
    uint32_t key, variant;
    int16_t slot;
    uint8_t other[6];
    uintptr_t region;
} WPointRow;

_Static_assert(offsetof(WPointRow, region) == 0x30 && offsetof(WPointRow, key) == 0x20,
               "point lookup");

static bool w_destination(const Campaign *campaign, uint32_t key, WPointSeal *point) {
    TandemRead read = campaign->read;
    uintptr_t head, root, node, again;
    if (!GET(campaign->image, 0x4e131c0, point->bank) || !GET(point->bank, 0x10, head)
        || !GET(head, 8, root))
        return false;
    node = root;
    for (unsigned depth = 0; node != head && depth < 36; depth++) {
        WPointRow row;
        if (!GET(node, 0, row) || row.sentinel || row.color > 1)
            return false;
        if (row.key != key || row.variant || row.slot != -1) {
            node = (row.key < key || (row.key == key && !row.variant && row.slot < -1)) ? row.right
                                                                                        : row.left;
            continue;
        }
        uintptr_t vt;
        uint8_t inactive;
        float source[6], offset[3];
        point->region = row.region;
        /* Position can be translated independently of orientation. Reject the variant that
         * introduces a moving reference. */
        if (!GET(row.region, 0, vt) || vt != campaign->image + 0x3891588
            || !GET(row.region, 0x10, point->data) || !GET(point->data, 0x60, inactive) || inactive
            || !GET(point->data, 0x18, point->row) || !GET(point->row, 0x14, source)
            || !GET(row.region, 0x20, offset))
            return false;
        for (unsigned i = 0; i < 3; i++) {
            point->target[i] = source[i] + offset[i];
            point->target[4 + i] = source[3 + i];
            if (!(fabsf(point->target[i]) <= 250000.f) || !(fabsf(source[i + 3]) <= 36000.f))
                return false;
        }
        point->target[3] = 1.f;
        return GET(node, 0x30, again) && again == row.region && GET(head, 8, again) && again == root
               && GET(point->bank, 0x10, again) && again == head
               && GET(campaign->image, 0x4e131c0, again) && again == point->bank;
    }
    return false;
}

/* A placement may be cached before the planner exists. Never use a missing planner to replace a
 * different current destination. */
static enum WOrderStatus w_order_point(const Campaign *campaign, const WOrder *o,
                                       const WRoute *route, WOrderSample *s) {
    TandemRead read = campaign->read;
    const WRef *actor_ref = &s->ref;
    uintptr_t alt, driver;
    const uint32_t base = (210000u + route->mst) * 10000u;
    float cached[8], live[9];
    if (!w_path.point || !GET(actor_ref->actor, 0x18, s->cache) || !GET(s->cache, 0x80, cached)
        || !GET(actor_ref->actor, 0x3d0, driver) || driver != actor_ref->command
        || !GET(actor_ref->control, 0x6b8, alt) || (alt && alt != driver)
        || !GET(driver, 0x1a0, s->plan) || !GET(s->plan, 0x37a0, live)
        || !w_destination(campaign, base + o->value, &s->point))
        return WO_UNBOUND;
    memcpy(s->point.target + 7, &o->duration, 4);
    if (memcmp(cached, s->point.target, sizeof cached))
        return WO_DENIED;
    if (!memcmp(live, cached, 7 * sizeof(float)) && !memcmp(live + 8, cached + 7, sizeof(float)))
        return WO_MATCH;
    /* No half-filled or contradictory vector, stale heading or radius. */
    for (unsigned i = 0; i < 9; i++)
        if (live[i] != 0.f && !(i == 3 && live[i] == 1.f))
            return WO_DENIED;
    return WO_DIFFERENT;
}
#endif
