#ifndef TANDEM_STATION_OBSERVE_STEP_H
#define TANDEM_STATION_OBSERVE_STEP_H

/* Each worker may complete the supplementary translation at most once.
   Neither the native command nor the authoritative position is rewritten.
   Observe AC6's own travel after commit on the following worker turn;
   no guess based solely on enemy type or the identity of a mission. */
/* This is deliberately checked at execution, after od_seat(), not
   at the preceding campaign poll. AC6 can lift a 1-in-30 budget before
   the next actual tick. A suspended or batched tick still gets no fit. */
static bool ou_serviced(TandemRead read, uintptr_t actor, float seconds) {
    uint32_t mode;
    int32_t period;
    return actor && seconds > 0.f && seconds <= .042f && GET(actor, 0x4278, mode) && !mode
           && GET(actor, 0x188, period) && period >= -2 && period <= 1;
}

static bool ou_corridor(const OURequest *x, const float from[4], const float delta[4]) {
    double miss[3], frame[3], step[3];
    for (int k = 0; k < 3; k++) {
        step[k] = 1000. * delta[k];
        double next = 1000. * from[k] + step[k];
        if (!(fabs(next) < 500000000.))
            return false;
        miss[k] = next - x->frame.point[k];
        frame[k] = next - x->reference[k];
    }
    return ou_len(miss) < 119900. && ou_len(frame) < 119900. && ou_len(step) < 35000.;
}

static bool ou_same(const OUReceipt *prev, const ODTravel *r, const OURequest *x, uint64_t now) {
    return prev->ready && now >= prev->at && now - prev->at <= 55 && r->handle == prev->handle
           && r->revision == prev->revision && r->body == prev->body && r->actor == prev->actor
           && r->cmd == prev->cmd && prev->interval == x->interval && prev->life == x->life
           && prev->area == x->area && prev->placement == x->placement;
}

/* Called with the local dock guard held. Losing a receipt or replacing
   an actor invalidates the estimator, not the underlying game's tick. */
static void ou_propose(ODDock *dock, const ODLease *lease, ODTravel *r, float seconds,
                       uint64_t now) {
    const OURequest *x = &lease->course;
    OUReceipt *last = &dock->previous;
    memcpy(r->supplement, r->step, sizeof r->step);
    if (!x->interval || !now || now < x->stamp || now - x->stamp > 45 || x->frame.age > OD_LAG
        || now - x->stamp > OD_LAG - x->frame.age || !x->life || r->serial != x->frame.serial
        || r->serial != od_number(dock) || r->revision != atomic_load(&w_revision)
        || !atomic_load(&dock->engaged) || !(seconds > 0.f && seconds <= .042f)) {
        if (last->ticket) {
            dock->cursor = (OUPath){0};
            *last = (OUReceipt){0};
        }
        return;
    }
    bool valid = ou_same(last, r, x, now);
    if (!valid)
        dock->cursor = (OUPath){0};
    OUFrame f = x->frame;
    /* Publishing observes the actor at the end of the preceding simulation
       step. The next native turn starts at that position; its own movement
       is already part of the result. Wall time to first dispatch therefore
       cannot be counted again as missing motion. Additional native turns
       before another observation do advance this presentation clock. */
    uint64_t first = valid && last->published == x->stamp ? last->first : now;
    if (!first || first > now || first < x->stamp)
        first = now;
    f.age += (unsigned)(now - first);
    double here[3], travel[3];
    for (int k = 0; k < 3; k++) {
        here[k] = 1000. * r->from[k];
        travel[k] = valid ? 1000. * ((double)r->from[k] - last->after[k]) : 0.;
    }
    OUResult m = ou_step(&dock->cursor, f, now, 1000. * seconds, here, travel);
    if (!++dock->mark)
        dock->mark++;
    *last = (OUReceipt){.at = now,
                        .ticket = dock->mark,
                        .serial = r->serial,
                        .published = x->stamp,
                        .first = first,
                        .interval = x->interval,
                        .life = x->life,
                        .area = x->area,
                        .placement = x->placement,
                        .handle = r->handle,
                        .revision = r->revision,
                        .actor = r->actor,
                        .body = r->body,
                        .cmd = r->cmd};
    memcpy(last->goal, x->frame.point, sizeof last->goal);
    r->mark = dock->mark;
    r->sample_age = f.age;
    if (!valid || !m.model)
        return;
    float step[4] = {0};
    for (int k = 0; k < 3; k++)
        step[k] = (float)(m.step[k] * .001);
    if (!ou_corridor(x, r->from, step))
        return;
    memcpy(r->supplement, step, sizeof step);
    r->guidance = m.model;
    r->lead = (unsigned)lround(ou_len(m.offset));
    atomic_fetch_add(&dock->guided[m.model - 1], 1);
    if (seconds < .004f)
        atomic_fetch_add(&dock->guided[2], 1);
}

/* One late worker, or the serialized main-thread fallback, not both. */
static void ou_receipt(ODDock *dock, const ODTravel *r, const float before[4], const float after[4],
                       bool native_turn) {
    if (!r->mark || !od_try(dock))
        return;
    /* A superseded proposal cannot complete a newer ticket. */
    OUReceipt *p = &dock->previous;
    if (p->ticket == r->mark && r->revision == atomic_load(&w_revision) && p->handle == r->handle
        && r->serial == od_number(dock) && fabsf(after[0]) < 500000.f && fabsf(after[1]) < 500000.f
        && fabsf(after[2]) < 500000.f) {
        memcpy(p->before, before, sizeof p->before);
        memcpy(p->after, after, sizeof p->after);
        p->native_turn = native_turn;
        p->ready = true;
    }
    od_drop(dock);
}

static void ou_report(const Campaign *campaign, unsigned i, ODDock *dock) {
    unsigned a = atomic_exchange(&dock->guided[0], 0), b = atomic_exchange(&dock->guided[1], 0),
             stopped = atomic_exchange(&dock->guided[2], 0);
    if (campaign->report && (a || b || stopped))
        campaign->report("ou.motion", i, a + 4294967296LL * b, stopped);
}
#endif
