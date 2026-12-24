#ifndef TANDEM_WORLD_CHALLENGE_H
#define TANDEM_WORLD_CHALLENGE_H

static bool w_resize(const Campaign *campaign, unsigned i, WLive *live, int32_t cap) {
    /* Scale the fraction remaining. Never refill an injured target. The
       canonical +280 base remains unmodified for rebinding/reconnection. */
    const WRef *actor_ref = &w_track(i)->ref;
    WLive fresh;
    if (!w_playing(live) || cap < 1 || cap > 10000000 || live->ap.maximum == cap
        || !w_current(campaign, i, &fresh) || memcmp(live, &fresh, sizeof(fresh)))
        return false;
    /* Ceiling when growing, floor when shrinking prevents a free AP point
       on every increase/remove cycle. Never turn a living actor into 0. */
    const int32_t round = cap > live->ap.maximum ? live->ap.maximum - 1 : 0;
    int32_t desired = (int32_t)(((int64_t)live->ap.current * cap + round) / live->ap.maximum);
    if (!desired)
        desired = 1;
    if (desired < 1 || desired > cap || !w_keep(actor_ref, campaign->read)
        || !w_owned(campaign->image, campaign->read, actor_ref->data, VITAL_TYPE, actor_ref->actor))
        return false;
    Vital before = live->ap;
    TandemRead read = campaign->read;
    Vital check;
    uint8_t flags;
    int32_t minimum;
    float ratio;
    if (!GET(actor_ref->data, 0x384, flags) || (flags & 12) == 12
        || ((flags & 4)
            && (!GET(actor_ref->data, 0x2c4, minimum) || minimum < 0 || minimum > desired))
        || ((flags & 8)
            && (!GET(actor_ref->data, 0x2c8, ratio) || !(ratio >= 0 && ratio <= 1)
                || (int32_t)(cap * ratio) > desired)))
        return false;
    if (!GET(actor_ref->data, 0x278, check) || memcmp(&before, &check, sizeof(check)))
        return false;
    w_path.capacity(actor_ref->data, cap);
    if (!GET(actor_ref->data, 0x278, check) || check.maximum != cap || check.base != before.base
        || check.current != (before.current < cap ? before.current : cap)
        || !w_keep(actor_ref, read))
        return false;
    w_path.ap(actor_ref->data, desired, 0);
    WLive changed;
    if (!w_live(campaign, actor_ref, &changed))
        return false;
    *live = changed;
    return changed.ap.current == desired && changed.ap.maximum == cap
           && changed.ap.base == before.base;
}

static int32_t w_capacity(unsigned difficulty, int32_t base) {
    int percent = difficulty == 1 ? 135 : difficulty == 2 ? 165 : 100;
    return (int32_t)(((int64_t)base * percent + 50) / 100);
}

static void w_tune(const Campaign *campaign, unsigned i, WLive *live) {
    if (campaign->difficulty > 2 || !w_rating[i] || !w_playing(live) || live->ap.base <= 0)
        return;
    WScaling *claim = w_scaled + w_rating[i] - 1;
    if (!campaign->difficulty && !claim->maximum)
        return;
    const WRoster *cal = w_roster + w_rating[i] - 1;
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    if (!(cal->rank & W_DURABLE) || w_recent(campaign->now, track->tune_at, 370))
        return;
    track->tune_at = campaign->now;
    const int stress = campaign->difficulty == 1 ? 15 : 25;
    int32_t target = w_capacity(campaign->difficulty, live->ap.base);
    track->tuning = (WAugment){0};
    /* No stacking over an unknown scripted maximum. No teammate buff.
       Respect a genuine allegiance change even with the same actor ID. */
    if (claim->maximum
        && (!w_same_ref(&claim->body, actor_ref) || claim->base != live->ap.base
            || claim->maximum != live->ap.maximum))
        *claim = (WScaling){0};
    if (!claim->maximum && live->ap.maximum != live->ap.base)
        return;
    int enemy = campaign->difficulty
                    ? w_relation(campaign->read, campaign->self->actor, actor_ref->actor)
                    : 0;
    if (enemy < 0)
        return;
    if (!enemy || !w_bound_bonus[0] || !w_bound_bonus[1]) {
        if (claim->maximum && w_resize(campaign, i, live, live->ap.base))
            *claim = (WScaling){0};
        return;
    }
    if (target > 10000000 || target <= live->ap.base)
        return;
    uint32_t gauge;
    int32_t standard;
    int32_t threshold = w_threshold(campaign->read, campaign->image, actor_ref, &gauge, &standard);
    if (threshold < 1 || cal->index != i
        || w_tag(6, cal->seed, actor_ref->definition, gauge) != cal->calibration)
        return;
    int32_t extra = (threshold * stress + 50) / 100;
    if (extra < 1)
        return;
    if (live->ap.maximum != target && !w_resize(campaign, i, live, target))
        return;
    *claim = (WScaling){*actor_ref, live->ap.base, target};
    track->tuning = (WAugment){
        actor_ref->actor, actor_ref->slot, actor_ref->data, actor_ref->modules, actor_ref->handle,
        standard,         extra,           target,          actor_ref->ac};
    if (campaign->host && !atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire)) {
        WCredit *v = w_credit(i, actor_ref);
        if (!v->scaled) {
            v->scaled = true;
            ++w_run.reports.scaled;
            ++w_run.changed;
        }
        atomic_flag_clear_explicit(&w_guard, memory_order_release);
    }
}

static bool w_publish_party(const Campaign *campaign) {
    static WAugment prepared[W_COUNT(w_roster)];
    unsigned n = 0;
    if (campaign->difficulty)
        for (unsigned j = 0; j < ws.units && n < W_COUNT(prepared); j++) {
            const WTrack *track = w_track(ws.active[j]);
            if (track->tuning.extra && track->verified && track->seen == ws.sweep
                && w_recent(campaign->now, track->tune_at, 1100))
                prepared[n++] = track->tuning;
        }
    return w_publish(campaign, &ws.index, ws.areas, ws.count, prepared, n);
}

static bool w_read_overload(const Campaign *campaign, unsigned i, int32_t hp, WStress *sample) {
    const WRef *actor_ref = &w_track(i)->ref;
    if (!w_overload(campaign->read, actor_ref, sample))
        return false;
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return true;
    WCredit *v = w_run.credit + i;
    if (v->actor == actor_ref->actor && v->handle == actor_ref->handle) {
        if (hp > 0) {
            v->finisher = 0;
            v->zero_at = 0;
        }
        w_overload_check(v, *sample, w_clock());
    }
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    return true;
}

static bool w_totals_read(WTotals *out, unsigned *epoch) {
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return false;
    *out = w_run.reports;
    *epoch = w_run.changed;
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    return true;
}

static bool w_receive_totals(const Campaign *campaign, const WHeader *header, const uint8_t *bytes,
                             size_t n) {
    if (n != sizeof(WTotals) || header->count != 1)
        return false;
    WTotals v;
    memcpy(&v, bytes, n);
    if (v.difficulty != campaign->difficulty || v.scaled > 1000000)
        return false;
    for (unsigned k = 0; k < 2; k++)
        if (v.damage[k] > UINT64_C(1000000000000) || v.boss[k] > v.damage[k]
            || v.defeats[k] > v.damage[k] || v.defeats[k] > 1000000
            || v.assists[k] > v.defeats[1 - k] || v.staggers[k] > 10000000)
            return false;
    if (header->serial <= ws.last_totals) {
        ++ws.stale;
        return true;
    }
    if (ws.last_totals) {
        const WTotals *p = &ws.totals;
        if (v.scaled < p->scaled)
            return false;
        for (unsigned k = 0; k < 2; k++)
            if (v.damage[k] < p->damage[k] || v.boss[k] < p->boss[k] || v.defeats[k] < p->defeats[k]
                || v.assists[k] < p->assists[k] || v.staggers[k] < p->staggers[k])
                return false;
    }
    ws.totals = v;
    ws.last_totals = header->serial;
    ++ws.rx;
    return true;
}

static void w_post_totals(const Campaign *campaign) {
    if (!campaign->send)
        return;
    WResults p = {0};
    unsigned epoch;
    if (!w_totals_read(&p.row, &epoch))
        return;
    if (w_recent(campaign->now, ws.report_at, 249) && p.row.defeats[0] == ws.totals.defeats[0]
        && p.row.defeats[1] == ws.totals.defeats[1])
        return;
    if ((!epoch || epoch == ws.last_totals) && w_recent(campaign->now, ws.report_at, 1100))
        return;
    p.header.count = 1;
    if (w_send(campaign, W_TOTALS, &p.header, sizeof(WTotals))) {
        ws.report_at = campaign->now;
        ws.last_totals = epoch;
        ws.totals = p.row;
    }
}

bool world_statistics(const Campaign *campaign, WorldStatistics *out) {
    if (!out || !w_session(campaign))
        return false;
    WTotals v;
    unsigned revision;
    if (campaign->host) {
        if (!w_totals_read(&v, &revision))
            return false;
    } else {
        if (!ws.last_totals)
            return false;
        v = ws.totals;
    }
    *out = (WorldStatistics){
        .host = {v.damage[0], v.boss[0], v.defeats[0], v.assists[0], v.staggers[0]},
        .wing = {v.damage[1], v.boss[1], v.defeats[1], v.assists[1], v.staggers[1]},
        .scaled = v.scaled};
    return true;
}
#endif
