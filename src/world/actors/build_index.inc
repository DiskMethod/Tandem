/* Build lookups from the local campaign catalog. A registered actor still needs a live binding. */
static bool w_bar(unsigned i) {
    return i < W_MAX && w_rating[i] && (w_roster[w_rating[i] - 1].rank & W_BOSS);
}

static int w_route_map(const WRoute *route) {
    return w_map(0x01000000u | ((unsigned)route->mst / 100) << 16
                 | ((unsigned)route->mst % 100) << 8);
}

static const WSubject *w_subject(const WRoute *route, uint32_t entity) {
    if (!route || !entity || entity >= 10000)
        return NULL;
    unsigned lo = route->first, hi = route->first + route->count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (w_subjects[mid].entity < entity)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < route->first + route->count && w_subjects[lo].entity == entity ? w_subjects + lo
                                                                               : NULL;
}

static bool w_build_index(void) {
    memset(indices, 0, sizeof(indices));
    memset(wr_labels, 0, sizeof(wr_labels));
    memset(w_rating, 0, sizeof(w_rating));
    for (unsigned j = 0; j < W_COUNT(w_roster); j++) {
        unsigned i = w_roster[j].index;
        if (i >= W_MAX || !w_slots[i] || w_rating[i] || !w_roster[j].rank
            || (w_roster[j].rank & ~3u))
            return false;
        w_rating[i] = (uint16_t)(j + 1);
    }
    for (unsigned i = 0; i < W_MAX; i++)
        if (w_slots[i]) {
            if ((uint32_t)w_slots[i] <= W_PARTNER || (uint32_t)w_slots[i] == UINT32_MAX)
                return false;
            unsigned j = (unsigned)w_slots[i] & (W_HASH - 1u);
            while (indices[j]) {
                if ((uint32_t)w_slots[indices[j] - 1] == (uint32_t)w_slots[i])
                    return false;
                j = (j + 1) & (W_HASH - 1u);
            }
            indices[j] = (uint16_t)(i + 1);
        }
    for (unsigned j = 0; j < W_COUNT(w_routes); j++) {
        const WRoute *d = w_routes + j;
        int at = w_route_map(d);
        if (at < 0 || !d->count || (j && d[-1].mission >= d->mission)
            || d->first + d->count > W_COUNT(w_subjects))
            return false;
        const WMap *map = w_maps + at;
        for (unsigned n = 0; n < d->count; n++) {
            const WSubject *subject = w_subjects + d->first + n;
            if (!subject->entity || subject->entity >= 10000
                || (n && subject[-1].entity >= subject->entity) || subject->named > 1
                || (subject->named && subject->count != 1) || !subject->count
                || subject->count > W_BUCKET_LIMIT
                || subject->first + subject->count > W_COUNT(w_members))
                return false;
            for (unsigned k = 0; k < subject->count; k++) {
                unsigned i = w_members[subject->first + k];
                if (i < map->first || i >= map->first + map->count || !w_slots[i]
                    || (k && w_members[subject->first + k - 1] >= i))
                    return false;
                if (subject->named)
                    wr_labels[i] = !wr_labels[i] || wr_labels[i] == subject->entity
                                       ? subject->entity
                                       : UINT16_MAX;
            }
        }
    }
    memset(w_rule_index, 0, sizeof(w_rule_index));
    for (unsigned j = 0; j < W_COUNT(w_phase_rules); j++) {
        const WPhaseRule *r = w_phase_rules + j;
        if (r->index >= W_MAX || !w_slots[r->index] || w_rule_index[r->index]
            || r->first + r->count > W_COUNT(w_phase_ids) || r->count > 5 || r->immunity > 1
            || (r->floors & 0x8001u) || !(r->floors || r->count || r->immunity))
            return false;
        bool matched = false;
        for (unsigned k = 0; k < W_COUNT(w_routes); k++)
            if (r->mst == w_routes[k].mst) {
                const WSubject *v = w_subject(w_routes + k, r->entity);
                if (!v || !v->named || w_members[v->first] != r->index)
                    return false;
                matched = true;
                break;
            }
        if (!matched)
            return false;
        w_rule_index[r->index] = (uint16_t)(j + 1);
    }
    memset(w_driven, 0, sizeof w_driven);
    for (unsigned j = 0; j < W_COUNT(w_drivers); j++) {
        const WDriver *d = w_drivers + j;
        bool found = false;
        for (unsigned k = 0; k < W_COUNT(w_routes); k++)
            if (w_routes[k].mst == d->mst) {
                const WSubject *v = w_subject(w_routes + k, d->entity);
                if (!v || !v->named || v->count != 1)
                    return false;
                unsigned i = w_members[v->first];
                if (i >= W_MAX || !w_slots[i])
                    return false;
                found = true;
                w_driven[i] |= 1;
            }
        if (!found)
            return false;
    }
    /* Validate the generated exception table against the same direct-name
       joins as ordinary phases. No actor may inherit both roles. */
    for (const TDActor *a = td_actors; a->mission; ++a) {
        const WRoute *route = w_route(a->mission);
        const WSubject *v = w_subject(route, a->entity);
        if (!v || !v->named || v->count != 1 || w_members[v->first] != a->index || a->index >= W_MAX
            || !a->key || w_slots[a->index] != a->key || w_rule_index[a->index]
            || w_model(a->index) != a->model || td_actor(a->mission, a->key) != a
            || a->local != 2100000000u + 10000u * route->mst + a->entity || !a->definition
            || !a->effects || !a->held || a->held > a->count || a->count > a->observed
            || a->observed >= 64 || a->immunity > 1 || a->shield > 1 || (a->ending >> a->held)
            || (a->ending & (a->ending - 1)))
            return false;
    }
    for (const TDDetector *d = td_detectors; d->mission; ++d) {
        const WRoute *route = w_route(d->mission);
        if (!route || route->mst != d->area || !d->count || d->count > TD_OBSERVERS || !d->radius
            || d->predicate == d->icon || d->warning == d->icon)
            return false;
        for (unsigned k = 0; k < d->count; k++) {
            const TDObserver *o = d->observers + k;
            const WSubject *v = w_subject(route, o->entity);
            if (!v || !v->named || v->count != 1 || w_members[v->first] != o->index
                || o->index >= W_MAX || w_slots[o->index] != o->key || !o->key || w_driven[o->index]
                || (k && o[-1].slot >= o->slot))
                return false;
        }
    }
    if (!w_index_objectives() || !w_vision_index())
        return false;
    for (unsigned j = 0; j < W_COUNT(w_referrals); j++) {
        const WReferral *p = w_referrals + j;
        const WProxy *proxy = w_proxy(p->target);
        if (!proxy || proxy->mst != p->mst || proxy->entity != p->component || proxy->bar != p->bar
            || p->source >= W_MAX || !w_driven[p->source] || !w_rule_index[p->source])
            return false;
        const WPhaseRule *v = w_phase_rules + w_rule_index[p->source] - 1;
        if (v->mst != p->mst || v->entity != p->controller)
            return false;
        w_driven[p->source] |= 2;
    }
    return true;
}

static int w_find(uint64_t key) {
    if (!key)
        return -1;
    unsigned j = (unsigned)key & (W_HASH - 1u);
    while (indices[j]) {
        unsigned i = indices[j] - 1;
        if (w_slots[i] == key)
            return (int)i;
        j = (j + 1) & (W_HASH - 1u);
    }
    return -1;
}
