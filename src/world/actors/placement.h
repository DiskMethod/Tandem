#ifndef TANDEM_WORLD_PLACEMENT_H
#define TANDEM_WORLD_PLACEMENT_H

/* Authority follows the compiled placement and current lifetime. An alternate match is diagnostic
 * only: zero means absent, 1 through W_MAX are one-based candidates, and the three reserved high
 * values identify disagreement. Never adopt a new seat from a mismatch. */
static uint16_t w_alternate(const WMap *map, uint32_t number, uint32_t kind) {
    uint16_t candidate = 0;
    const uint64_t label = w_tag(8, map->map, number, 0);
    for (unsigned j = 0; j < map->count; j++) {
        unsigned i = map->first + j;
        if (!w_slots[i] || w_origins[i].label != label)
            continue;
        if (candidate)
            return UINT16_MAX;
        candidate =
            w_key(map->map, j, number, kind) == w_slots[i] ? (uint16_t)(i + 1) : UINT16_MAX - 1u;
    }
    return candidate;
}

static bool w_consistent(const WBinding *b, uint64_t now) {
    return b->count >= 3 && b->at >= b->since && b->at - b->since >= 350
           && w_recent(now, b->at, 1800);
}

static void w_placement_note(const Campaign *campaign, enum TDSource kind, unsigned i,
                             const WBinding *b) {
    TDEvidence item = {.key = i,
                       .expected = i + 1,
                       .actual = b->alternate,
                       .samples = b->count,
                       .since = b->since,
                       .seen = b->at};
    if (td_placement(campaign->content, campaign->room, campaign->epoch, campaign->mission,
                     campaign->now, kind, item)
        && campaign->report) {
        campaign->report("content.mismatch", kind, campaign->mission, i);
        campaign->report("content.values", kind, item.expected, item.actual);
    }
}

static void w_forget_pair(const Campaign *campaign, unsigned i) {
    TDWatch *w = campaign->content;
    if (!td_scope(w, campaign->room, campaign->epoch, campaign->mission))
        return;
    TDEvidence *item = w->row + TD_LAYOUT;
    if (item->seen && (item->key == i || item->actual == i + 1))
        *item = (TDEvidence){0};
}

static bool w_placement_evidence(const Campaign *campaign, unsigned i, unsigned map,
                                 const WBindReport *why) {
    WBinding *b = &w_track(i)->mismatch;
    if (!why || why->step != WB_KEY || !why->number || !campaign->synced || !campaign->linked
        || !campaign->now || !ws.sweep || map >= W_MAPS) {
        if (b->at) {
            *b = (WBinding){0};
            w_forget_pair(campaign, i);
        }
        return false;
    }
    uint64_t signature = ((uint64_t)why->number << 32) | why->kind;
    if (b->at && b->sweep == ws.sweep && b->signature == signature
        && b->model_tag == why->model_tag)
        return w_consistent(b, campaign->now);
    if (!b->at || b->signature != signature || b->model_tag != why->model_tag
        || b->sweep + 1 != ws.sweep || !w_recent(campaign->now, b->at, 1800)) {
        if (b->at)
            w_forget_pair(campaign, i);
        *b =
            (WBinding){.signature = signature, .model_tag = why->model_tag, .since = campaign->now};
    }
    b->sweep = ws.sweep;
    if (b->at == campaign->now)
        return w_consistent(b, campaign->now);
    b->at = campaign->now;
    /* Reserve the map search for a stable disagreement. One bounded
       scan per episode, not once per occupant per update. */
    if (b->count < 3)
        ++b->count;
    if (!w_consistent(b, campaign->now))
        return false;
    if (b->count == 3) {
        b->alternate = w_alternate(w_maps + map, why->number, why->kind);
        if (b->alternate && b->alternate <= W_MAX && b->model_tag
            && w_model(b->alternate - 1) + 1 != b->model_tag)
            b->alternate = UINT16_MAX - 2u;
        b->count = 4;
    }
    w_placement_note(campaign, TD_BINDING, i, b);
    if (b->alternate && b->alternate <= W_MAX) {
        const WBinding *other = &w_cached(b->alternate - 1)->mismatch;
        if (other->sweep == ws.sweep && other->alternate == i + 1
            && w_consistent(other, campaign->now))
            w_placement_note(campaign, TD_LAYOUT, i, b);
    }
    return true;
}

/* F9: at most four one-based local correlations, never actual actor
   handles, traffic or a fresh game read. A missing alternate is not death. */
static void w_placement_mark(const Campaign *campaign, uint32_t marker) {
    if (!td_scope(campaign->content, campaign->room, campaign->epoch, campaign->mission)
        || !(campaign->content->reported & (1u << TD_BINDING)))
        return;
    unsigned left = WORLD_BIND_MARKS;
    for (unsigned n = 0; n < ws.used && left; n++) {
        unsigned i = ws.source[n];
        const WBinding *b = &w_track(i)->mismatch;
        if (b->sweep != ws.sweep || !w_consistent(b, campaign->now))
            continue;
        campaign->report("content.placement", marker, i, b->alternate);
        --left;
    }
}
#endif
