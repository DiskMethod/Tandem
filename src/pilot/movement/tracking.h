#ifndef TANDEM_PLAYER_TRACKING_H
#define TANDEM_PLAYER_TRACKING_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Tracking the rendered AC, not the distance between pilots. A fast
   fly-by can put the actor a long way behind its current target for an
   instant. Only a stationary body ignoring repeated fresh targets for
   an entire window qualifies for a normal local guest replacement. */
typedef struct {
    uint64_t evidence;
    uint32_t local, polls;
    int32_t point[3];
    bool sampled;
} MotionClock;

typedef struct {
    uint64_t first, last, after;
    int32_t anchor[3];
    uint32_t sequence, observations;
} TrackingWatch;

static inline double tracking_gap2(const int32_t a[3], const int32_t b[3]) {
    double square = 0;
    for (unsigned j = 0; j < 3; j++) {
        double d = (double)a[j] - b[j];
        square += d * d;
    }
    return square;
}

/* A packet is not a simulation tick. In particular, the scheduler
   still runs at 60 Hz while an AC6 results page or prompt can suspend
   BOTH controllers. Don't replace a healthy seat during that stop. */
static inline bool motion_running(MotionClock *p, uint64_t now, unsigned local, unsigned polls,
                                  const int32_t point[3]) {
    if (!p->sampled || now < p->evidence) {
        p->sampled = true;
        p->evidence = 0;
        memcpy(p->point, point, sizeof p->point);
    } else if (local != p->local || polls != p->polls
               || tracking_gap2(p->point, point) > 250. * 250.) {
        p->evidence = now;
        memcpy(p->point, point, sizeof p->point);
    }
    p->local = local;
    p->polls = polls;
    return p->evidence && now - p->evidence <= 215;
}

static inline void tracking_clear(TrackingWatch *s) {
    *s = (TrackingWatch){.after = s->after};
}

static inline bool tracking_stuck(TrackingWatch *s, uint64_t now, uint64_t received, uint32_t seq,
                                  const int32_t actual[3], const int32_t target[3]) {
    if (!received || !seq || now < received || now - received > 200 || now < s->after
        || tracking_gap2(actual, target) < 12000. * 12000.) {
        tracking_clear(s);
        return false;
    }
    if (!s->first || now < s->last || now - s->last > 240 || seq < s->sequence
        || tracking_gap2(actual, s->anchor) > 2500. * 2500.) {
        s->first = s->last = now;
        s->sequence = seq;
        s->observations = 1;
        memcpy(s->anchor, actual, sizeof(s->anchor));
        return false;
    }
    if (seq == s->sequence)
        return false;
    s->last = now;
    s->sequence = seq;
    ++s->observations;
    if (now - s->first < 1850 || s->observations < 16)
        return false;
    s->after = now + 20000;
    tracking_clear(s);
    return true;
}
#endif
