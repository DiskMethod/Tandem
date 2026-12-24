#ifndef TANDEM_WORLD_CONTINUATION_H
#define TANDEM_WORLD_CONTINUATION_H

/* There may be a real observation between publishing a movement goal
   and the physics callback. Attach one measured continuation, never a
   new goal, advancing no authority, receipt, lease or correction clock.
   A newer incompatible point cancels the continuation. */
static void steer_arrival(unsigned i, const WRemote *remote, uint64_t now) {
    atomic_store(&steering.source[i], remote->frame);
    uintptr_t cmd = w_track(i)->ref.command;
    if (!cmd || !remote->frame || remote->glide.count < 2 || !atomic_load(&steering.ready)
        || atomic_load(&steering.until) <= now)
        return;
    const WGPoint *point = remote->glide.point + remote->glide.count - 1;
    if (!point->quiet_edge || !(remote->latest.flags & W_ACTIVE) || remote->held)
        return;
    WDCell *bucket = steer_bucket(cmd);
    for (unsigned j = 0; j < WD_WAYS; j++) {
        if (atomic_load(&bucket[j].key) != cmd)
            continue;
        WDCell *cell = bucket + j;
        if (!steer_take(cell)) {
            atomic_fetch_add(&steering.lost_tail, 1);
            return;
        }
        WDGoal *goal = &bucket[j].data;
        if (goal->ref.command == cmd && goal->index == i && goal->route.count >= 2
            && goal->generation == atomic_load(&steering.version[i])
            && goal->revision == atomic_load(&w_revision) && now >= goal->issued
            && now < goal->expires && point->received >= goal->bound) {
            const WGPoint *last = goal->route.point + goal->route.count - 1;
            const WGPoint *next = point - 1;
            if (point->source > last->source && point->source - last->source <= 95
                && last->source == next->source && last->received == next->received
                && !memcmp(last->point, next->point, sizeof last->point)) {
                goal->extra = *point;
                goal->newer = remote->frame;
            }
        }
        steer_release(cell);
        return;
    }
}

/* Work in the consuming thread's copy only. Keep both requests of the
   native unit-vector/length pair on this exact same destination. */
static void steer_continue(WDGoal *goal, uint64_t now) {
    goal->measured = goal->shortage = 0;
    if (!goal->sampled || now < goal->sampled || !goal->route.count)
        return;
    const WGlide *q = &goal->route;
    uint64_t at = goal->present + goal->lead + goal->advance;
    uint64_t edge = q->at + wg_effective(q, at);
    if (at <= edge)
        return;
    unsigned ms = (unsigned)(at - edge > 255 ? 255 : at - edge);
    goal->shortage = (uint8_t)ms;
    uint32_t source = atomic_load(&steering.source[goal->index]);
    float shift[3];
    if (source && source == goal->newer && goal->extra.received <= now) {
        const WGPoint *last = q->point + q->count - 1;
        uint64_t span = goal->extra.source - last->source;
        if (!span || span > 95)
            return;
        if (ms > span)
            ms = (unsigned)span;
        /* Bound the WHOLE stride from the measured departure, not
           merely the extra portion past the old end. The two segments
           can have quite different velocities. */
        WBlend start;
        if (!wg_read(q, at - goal->lead, goal->bound, &start))
            return;
        double sq = 0, stride = 0;
        for (unsigned j = 0; j < 3; j++) {
            double v = ((double)goal->extra.point[j] - last->point[j]) / span;
            double origin = start.a[j] * (1. - start.phase) + start.b[j] * start.phase;
            double travel = last->point[j] + v * ms - origin;
            stride += travel * travel;
            sq += v * v;
            shift[j] = (float)(v * .001 * ms);
        }
        if (!(sq <= goal->max_speed * goal->max_speed) || sq * ms * ms > 5.7e3 * 5.7e3
            || !(stride < 6e3 * 6e3))
            return;
        goal->measured = (uint8_t)ms;
    } else
        return;
    for (unsigned j = 0; j < 3; j++)
        goal->target[j] += shift[j];
}
#endif
