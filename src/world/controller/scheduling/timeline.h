#ifndef TANDEM_STATION_TIMELINE_H
#define TANDEM_STATION_TIMELINE_H

/* A presentation clock for an already executing auxiliary action.
   An owner may describe timing, not choose a local actor, graph or
   playback rate. Only the ordinary reliable part path can name a cue.
   No progress predicate or damage field is derived from these clocks. */
static bool of_profile(const Campaign *campaign, unsigned i, const WTrack *track) {
    return !track->ref.ac && !track->terminal && !track->inert
           && (w_bar(i) || w_driven[i] || w_special(campaign, w_slots[i]));
}

static bool of_current(const Campaign *campaign, const WTrack *track, unsigned life) {
    const OFMark *m = &track->of_mark;
    if (!life || life != m->life || !w_recent(campaign->now, m->when, 1500) || m->lane < W_MOUNTS
        || m->lane >= W_LANES || !m->native || m->entry <= 1
        || track->part_received[m->lane] != m->entry)
        return false;
    WRow row;
    uint32_t entries;
    int32_t pending;
    uint8_t pulse;
    float value;
    return w_row(campaign->read, track->ref.act + 0x2700 + 0x1340 * m->lane, false, m->lane, &row,
                 &entries, &value, &pending, &pulse)
           && pending == -1 && row.stamp == m->stamp && entries == m->native;
}

static uint32_t of_motion(const Campaign *campaign, const WRef *actor_ref, PoseSample *pose,
                          unsigned *ms) {
    if (!od_pose_sample(campaign->image, campaign->read, actor_ref->actor, pose) || !pose->timed
        || !(pose->playback > .0005f && pose->playback <= 1.35f) || pose->clip < 0
        || pose->layer < 0 || pose->layer >= 32 || !(pose->active & (1u << pose->layer))
        || !(pose->active & 0x07ffff80u))
        return 0;
    /* The diagnostic bank also has persistent housekeeping layers at
       27–29. A base loop with only those layers is not an attack cue.
       Compare the selected motion, not unrelated local blending layers. */
    *ms = (unsigned)lroundf(pose->playback * 1000.f);
    uint64_t hash = w_tag(0x74696d65u, (unsigned)pose->layer, (unsigned)pose->clip, 0);
    uint32_t signature = (uint32_t)(hash ^ (hash >> 32));
    return signature ? signature : 1;
}

static void of_emit(const Campaign *campaign, unsigned i, ODDrive *record) {
    const WTrack *track = w_track(i);
    const OFMark *m = &track->of_mark;
    if (!of_profile(campaign, i, track) || !of_current(campaign, track, record->life))
        return;
    unsigned ms = 0;
    PoseSample pose;
    uint32_t signature = of_motion(campaign, &track->ref, &pose, &ms);
    if (!signature || !ms || ms > 1350 || abs((int)(campaign->now - m->when) - (int)ms) > 90)
        return;
    record->clock = (OFWitness){.motion = signature,
                                .entry = m->entry,
                                .ms = (uint16_t)ms,
                                .stamp = m->stamp,
                                .lane = (uint8_t)m->lane};
}

/* tc_age is a lower bound on queueing, NOT elapsed time in flight.
   Use the existing paired clock only for presentation, never to refresh
   intent or extend the ownership lease. If unreliable, fall back to the
   proven lower bound; an implausibly late estimate suppresses catch-up. */
static unsigned of_span(TcMoment paired, uint64_t now, uint64_t sent, uint64_t projected,
                        unsigned limit) {
    if (!now || !sent || !projected || projected > now || now - projected > limit)
        return UINT_MAX;
    unsigned bound = (unsigned)(now - projected);
    if (!tc_time_ok(paired, now) || paired.rtt > 200 || now > (uint64_t)INT64_MAX / 2
        || paired.shift < INT64_MIN / 2 || paired.shift > INT64_MAX / 2)
        return bound;
    int64_t estimate = (int64_t)now + paired.shift;
    if (estimate <= 0 || (uint64_t)estimate < sent)
        return bound;
    uint64_t lag = (uint64_t)estimate - sent;
    if (lag > limit)
        return UINT_MAX;
    return lag > bound ? (unsigned)lag : bound;
}

static unsigned of_age(TcMoment paired, uint64_t now, uint64_t sent, uint64_t projected) {
    return of_span(paired, now, sent, projected, 115);
}

static void of_plan(const Campaign *campaign, unsigned i, ODDock *dock, const ODInbox *inbox,
                    ODLease *lease) {
    const WTrack *track = w_track(i);
    const WRemote *peer = w_remote(i);
    const WFrame *frame = &peer->latest;
    const ODDrive *drive = &inbox->data;
    const OFWitness *x = &drive->clock;
    const OFMark *m = &track->of_mark;
    if (!x->motion || !of_syntax(*x) || !of_profile(campaign, i, track)
        || (frame->flags & (W_ACS_HELD | W_HIDDEN | W_SETTLING | W_DRAINED))
        || frame->body_epoch != drive->body || frame->body_epoch != track->body_received
        || x->stamp != m->stamp || x->entry != m->entry || x->lane != m->lane
        || !of_current(campaign, track, track->bound_to) || !atomic_load(&dock->engaged)
        || !oj_allowed(&dock->rate.disabled, lease->tenure))
        return;
    unsigned age = of_age(campaign->showtime, campaign->now, inbox->last_sample,
                          w_sample_at(inbox->seen, inbox->lag));
    if (age > 115)
        return;
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    WRow row;
    uint32_t count, ordinal;
    int32_t pending;
    uint8_t pulse;
    float value;
    PoseSample pose;
    unsigned ms = 0, us = 0;
    if (!GET(actor_ref->act, 0x30, ordinal)
        || !w_row(read, actor_ref->act, true, 0, &row, &count, &value, &pending, &pulse)
        || pending != -1 || memcmp(&row, &frame->body, sizeof row)
        || !of_frame(read, actor_ref, &us)
        || of_motion(campaign, actor_ref, &pose, &ms) != x->motion || ms > 1200
        || !w_keep(actor_ref, read))
        return;
    uint32_t token = (uint32_t)w_tag(0x616374u, x->motion, x->stamp, x->entry);
    unsigned add = of_trim(&dock->clock, campaign->now, inbox->last_sample, age, token ? token : 1,
                           ms, x->ms, us);
    if (add)
        lease->trim = (OFRequest){
            .usec = add, .expected = us, .row = ordinal, .clip = pose.clip, .tick = campaign->now};
    if (campaign->report && (add || !w_recent(campaign->now, dock->observed_clock, 140))) {
        campaign->report("of.drift", i, (int)x->ms + (int)age - (int)ms, add);
        campaign->report("of.age", i, age, x->ms);
        dock->observed_clock = campaign->now;
    }
}

static void of_report(const Campaign *campaign, unsigned i, ODDock *dock) {
    if (!campaign->report)
        return;
    OFMeter *m = &dock->rate;
    unsigned applied = atomic_exchange(&m->applied, 0), restored = atomic_exchange(&m->restored, 0);
    unsigned added = atomic_exchange(&m->added, 0), rejected = atomic_exchange(&m->rejected, 0);
    unsigned unsafe = atomic_exchange(&m->unsafe, 0);
    if (applied || restored || rejected || added || unsafe) {
        campaign->report("of.scope", i, applied + 65536LL * restored, added);
        campaign->report("of.skipped", i, rejected, unsafe);
    }
}
#endif
