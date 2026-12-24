/* Refresh the directory before binding live seats to map placements. */
/* Directory and seat discovery is cheap. Bind a bounded handful of new
   identities per update rather than walking every module on the first
   frame of a large encounter. Never refresh a stale pointer as authority. */
static bool w_census(const Campaign *campaign) {
    TandemRead read = campaign->read;
    ActiveMaps maps;
    WArea areas[W_MAPS];
    bool included[W_MAPS] = {0};
    WLVisibility visible[OR_SEATS] = {0};
    unsigned n = 0;
    uint32_t last = 0;
    unsigned mismatch = W_MAPS;
    uint32_t observed = 0;
    if (!maps_open(read, campaign->self->manager, campaign->self->actor, &maps))
        return false;
    for (unsigned k = 0; k < maps.count; k++) {
        ActiveArea a;
        if (!map_get(campaign->image, read, &maps, k, &a) || (k && a.key <= last))
            return false;
        last = a.key;
        int map = w_map(a.map);
        if (map < 0)
            continue;
        uint32_t capacity;
        uintptr_t slots;
        if (included[map])
            return false;
        included[map] = true;
        if (!GET(a.bucket, 0x10, capacity) || !capacity || !GET(a.bucket, 0x18, slots)
            || !valid(slots) || (slots & 7))
            continue;
        if (!w_supported_span((unsigned)map, capacity)) {
            /* Never truncate or zip a shifted layout to the vanilla roster.
               A zero, missing or changing directory isn't positive evidence. */
            uint32_t again;
            if (campaign->content && mismatch == W_MAPS && GET(a.bucket, 0x10, again)
                && again == capacity) {
                mismatch = (unsigned)map;
                observed = capacity;
            }
            continue;
        }
        areas[n++] = (WArea){a, slots, (unsigned)map};
    }
    if (!maps_same(campaign->image, read, &maps))
        return false;
    if (campaign->content && campaign->synced) {
        if (mismatch < W_MAPS)
            campaign_evidence(campaign, TD_MAP_SPAN, w_maps[mismatch].map, w_maps[mismatch].count,
                              observed);
        else if (campaign->content->row[TD_MAP_SPAN].seen) {
            uint32_t prior = campaign->content->row[TD_MAP_SPAN].key;
            for (unsigned i = 0; i < n; i++)
                if (areas[i].area.map == prior) {
                    campaign_evidence(campaign, TD_MAP_SPAN, prior, 0, 0);
                    break;
                }
        }
    }
    if (++ws.sweep == 0)
        return false;
    ws.units = ws.queued = ws.visit = 0;
    for (unsigned k = 0; k < n; k++) {
        const WArea *area = &areas[k];
        const WMap *map = &w_maps[area->map];
        WSlot slots[W_BUCKET_LIMIT];
        if (!field(read, area->slots, 0, slots, map->count * sizeof(*slots)))
            continue;
        for (unsigned j = 0; j < map->count; j++) {
            unsigned i = map->first + j;
            const WSlot *row = slots + j;
            if (map->first == wl.map.first && j < wl.map.count)
                visible[j] = wl_slot(row);
            if (!w_slots[i])
                continue;
            const WTrack *prior = w_cached(i);
            if (prior->ref.actor && prior->ref.slot == area->slots + 16u * j
                && (prior->authority || prior->verified)
                && w_displaced(read, &prior->ref, row, &(WBindReport){0}))
                w_release_actor(i, w_track(i));
            if (!valid(row->actor) || row->status != 4 || (row->flags & 1))
                continue;
            WTrack *track = w_track(i);
            WHead h;
            if (track->seen + 1 == ws.sweep && track->ref.actor == row->actor
                && track->ref.slot == area->slots + 16u * j
                && w_recent(campaign->now, track->verified, W_REBIND_MS) && GET(row->actor, 0, h)
                && h.id == track->ref.handle && h.slot == track->ref.slot
                && h.table == campaign->image + (track->ref.ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)) {
                track->role_area = k;
                track->seen = ws.sweep;
                ws.active[ws.units++] = (uint16_t)i;
            } else {
                /* A whole arriving wave can be urgent at once. Never
                   put that wave ahead of a live encounter controller. */
                WJob job = {(uint16_t)i, (uint8_t)k, 0};
                if (row->want == 4 && !(row->flags & 2))
                    job.priority = w_bar(i) || w_driven[i] ? 3 : w_alerted(campaign, i) ? 2 : 1;
                unsigned q = ws.queued++;
                while (q && ws.jobs[q - 1].priority < job.priority) {
                    ws.jobs[q] = ws.jobs[q - 1];
                    --q;
                }
                ws.jobs[q] = job;
            }
        }
        if (!w_area_same(campaign->image, read, &maps, area))
            return false;
    }
    if (!w_anchors(campaign) || !maps_same(campaign->image, read, &maps))
        return false;
    ws.index = maps;
    ws.count = n;
    ws.scan = campaign->now;
    ws.rescan = false;
    memcpy(ws.areas, areas, n * sizeof(*areas));
    wl_census(campaign, visible);
    wr_gaps(campaign);
    return true;
}

static bool w_discover(const Campaign *campaign) {
    TandemRead read = campaign->read;
    unsigned area_id = W_MAPS;
    for (unsigned n = 0; n < W_BURST && ws.visit < ws.queued; n++) {
        WJob job = ws.jobs[ws.visit++];
        const WArea *area = ws.areas + job.area;
        if (area_id != job.area) {
            if (!w_area_same(campaign->image, read, &ws.index, area))
                return false;
            area_id = job.area;
        }
        unsigned j = job.index - w_maps[area->map].first;
        WSlot row = {0};
        WRef actor_ref;
        WLive live;
        WTrack *track = w_track(job.index);
        WBindReport why = {0};
        bool bound = GET(area->slots, j * 16u, row)
                     && w_bind_report(campaign, area, j, &row, &actor_ref, &why);
        /* Retire the old lease even if the new occupant's modules need
           another frame to load. An unreadable seat itself proves nothing.
           Only repeated template conflicts can diagnose a different map. */
        if (w_displaced(read, &track->ref, &row, &why))
            w_release_actor(job.index, track);
        bool rejected = w_placement_evidence(campaign, job.index, area->map,
                                             !bound && job.priority ? &why : NULL);
        if (!bound || !w_live(campaign, &actor_ref, &live)) {
            WLEntity *entity = wl_at(job.index);
            if (entity) {
                entity->rejection = bound ? 255 : (uint8_t)why.step;
                if (rejected)
                    entity->local = (WLLocal){.at = campaign->now, .kind = BODY_MISMATCH};
            }
            if (job.priority) {
                if (bound)
                    ws.live_miss++;
                else
                    ws.bind_miss++;
                if (w_bar(job.index) && campaign->report
                    && !w_recent(campaign->now, track->bar_at, 3000)) {
                    campaign->report("npc.bar-miss", job.index, bound ? 2 : 1, campaign->mission);
                    if (!bound)
                        campaign->report("npc.binding", job.index, why.step, why.checks);
                    track->bar_at = campaign->now;
                }
            }
            continue;
        }
        if (!track->ref.actor || !w_same_ref(&track->ref, &actor_ref)
            || (track->local_end && w_playing(&live))) {
            uint32_t prior = track->bound_to ? track->bound_to : track->blocked_life;
            WLEntity *e = wl_at(job.index);
            if (e && !campaign->host) {
                if (!prior)
                    prior = e->paired;
                e->request = (WLRequest){0};
            }
            if (++ws.spawn == 0)
                return false;
            if (track->local_end && campaign->report)
                campaign->report("world.reused", job.index, track->life, ws.spawn);
            if (track->ref.actor)
                md_yield(job.index);
            w_bias_drop(job.index);
            steer_retire(job.index);
            charge_forget(job.index);
            atomic_store(&charge_changed[job.index], 0);
            *track = (WTrack){.life = ws.spawn, .bound = campaign->now, .blocked_life = prior};
            wc_offer(job.index, 0);
        }
        track->ref = actor_ref;
        track->role_area = job.area;
        track->seen = ws.sweep;
        track->verified = campaign->now;
        WLEntity *matched = wl_at(job.index);
        if (matched)
            matched->rejection = 0;
        w_tune(campaign, job.index, &live);
        wl_local(campaign, job.index, &live);
        wt_position(campaign, track, &live);
        ws.active[ws.units++] = job.index;
    }
    return area_id == W_MAPS || w_area_same(campaign->image, read, &ws.index, &ws.areas[area_id]);
}
