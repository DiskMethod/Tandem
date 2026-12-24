#ifndef TANDEM_WATCH_H
#define TANDEM_WATCH_H
#include "game/cadence.h"
#include "game/pose.h"

/* The spectated actor is not the primary pilot. Fresh poses can arrive while its animations tick
 * infrequently. Request cadence only for that verified actor. */
typedef struct {
    ActorCadence rate;
    PoseSample pose;
    uint64_t at, still, stamp;
    int32_t prior[3], origin[3], frame[3];
    unsigned samples, readable, clocks, changes, unchanged, max_step, late;
    unsigned full, limited, distant, asleep;
    bool following, have;
} WatchPace;

static bool watch_sample(WatchPace *p, uint64_t now, const PoseSample *q, const int32_t xyz[3]) {
    ++p->samples;
    if (q)
        ++p->readable;
    if (q && q->timed)
        ++p->clocks;
    bool tracking = q && p->have && p->at && now >= p->at && now - p->at <= 260;
    bool changed =
        tracking
        && (q->fingerprint != p->pose.fingerprint || q->layer != p->pose.layer
            || q->clip != p->pose.clip
            || (q->timed && p->pose.timed && fabsf(q->playback - p->pose.playback) > .0001f));
    if (changed)
        ++p->changes;
    bool same = tracking && !changed && q->timed && p->pose.timed;
    if (!same) {
        p->still = 0;
    } else if (!p->still) {
        p->still = p->at;
        memcpy(p->origin, p->prior, sizeof p->origin);
    }
    p->have = q != NULL;
    p->pose = q ? *q : (PoseSample){0};
    p->at = now;
    memcpy(p->prior, xyz, sizeof p->prior);
    if (p->still && now - p->still >= 440 && tracking_gap2(xyz, p->origin) > 5000. * 5000.) {
        ++p->unchanged;
        return true;
    }
    return false;
}

static void watch_body(WatchPace *p, const Campaign *campaign, CGestures *gestures, bool following,
                       bool authenticated, CadenceRequest request) {
    gestures->watching = false;
    gestures->frozen = false;
    if (!campaign->guest || !campaign->pin || !campaign->state || !campaign->engine
        || !campaign->world || !campaign->synced || !campaign->linked || campaign->peer_down
        || !campaign->state->positioned) {
        p->stamp = 0;
        p->at = p->still = 0;
        p->have = p->following = false;
        return;
    }
    const int32_t *xyz = campaign->state->candidate_xyz;
    bool viewing = campaign->down && following;
    if (!p->stamp || p->following != viewing || campaign->now < p->stamp
        || campaign->now - p->stamp > 160) {
        p->at = p->still = 0;
        p->have = false;
    } else {
        unsigned distance = (unsigned)fmin(1000000., sqrt(tracking_gap2(xyz, p->frame)));
        if (distance > p->max_step)
            p->max_step = distance;
        if (campaign->now - p->stamp > 34)
            ++p->late;
    }
    p->following = viewing;
    p->stamp = campaign->now;
    memcpy(p->frame, xyz, sizeof p->frame);
    /* A clean near-field pilot already costs one update per tick. Do
       not add work to the hundreds of other actors on a large map. */
    if (viewing || tracking_gap2(campaign->state->xyz1000, xyz) > 90000. * 90000.) {
        unsigned prior = p->rate.observed;
        bool ok = authenticated
                  && cadence_tick(campaign->image, campaign->read, campaign->pin, campaign->guest,
                                  &p->rate, request);
        if (!ok)
            ++p->rate.unavailable;
        /* Acknowledging a scheduling request says nothing about the actual update rate. Record the
         * policy before renewing the request. */
        if (p->rate.observed != prior) {
            if (p->rate.period < 0)
                ++p->asleep;
            else if (!p->rate.period)
                ++p->full;
            else if (p->rate.period <= 4)
                ++p->limited;
            else
                ++p->distant;
        }
        /* Even a read-only fixed cadence may prove a normal, active
           seat. Missing ownership or an unloaded seat proves nothing. */
        gestures->watching = viewing && p->rate.observed != prior && p->rate.loaded == 4
                             && !(p->rate.control & 3)
                             && (ok || (p->rate.fixed && p->rate.period == 0));
    }
    if (!p->at || campaign->now - p->at > 88) {
        PoseSample q;
        const PoseSample *view =
            pose_sample(campaign->image, campaign->read, campaign->guest->actor, &q) ? &q : NULL;
        gestures->frozen = watch_sample(p, campaign->now, view, xyz);
    } else
        gestures->frozen = p->still && campaign->now - p->still >= 440
                           && tracking_gap2(xyz, p->origin) > 5000. * 5000.;
}

static void watch_report(WatchPace *p, const Campaign *campaign, CGestures *gestures) {
    ActorCadence *v = &p->rate;
    if (v->observed || v->unavailable) {
        campaign->report("rig.cadence", v->observed, v->confirmed, v->slow);
        campaign->report("rig.demand", v->period, v->unavailable, v->fixed);
        campaign->report("rig.schedule", p->full, p->limited, p->distant);
        if (p->asleep)
            campaign->report("rig.sleep", p->asleep, p->following, 0);
    }
    if (p->samples) {
        campaign->report("rig.layers", p->samples, p->readable, p->clocks);
        campaign->report("rig.visual", p->changes, p->unchanged, p->following);
        campaign->report(
            "rig.chase",
            llround(sqrt(tracking_gap2(campaign->state->xyz1000, campaign->state->candidate_xyz))),
            p->max_step, p->late);
    }
    if (p->following || gestures->examined || gestures->realigned)
        campaign->report("rig.sustain", gestures->examined, gestures->diverged,
                         gestures->realigned);
    if (gestures->body_reads || gestures->body_busy || p->following)
        campaign->report("rig.posture", gestures->body_reads, gestures->body_busy,
                         gestures->body_delay);
    gestures->body_reads = gestures->body_busy = gestures->body_delay = 0;
    gestures->examined = gestures->diverged = gestures->realigned = 0;
    p->full = p->limited = p->distant = p->asleep = 0;
    *v = (ActorCadence){0};
    p->samples = p->readable = p->clocks = p->changes = p->unchanged = p->max_step = p->late = 0;
}
#endif
