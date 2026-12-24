#ifndef TANDEM_CAMPAIGN_POSE_WIRE
#define TANDEM_CAMPAIGN_POSE_WIRE
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include "pilot/movement/moving_platform.h"

/* Measured motion never travels behind a large reliable world update.
   A generation and scene are authenticated by the party transport. */
enum {
    CP_POSE = 96,
    CP_EDGE = 97,
    CP_REFERENCE = 98,
    CP_LAUNCH = 99,
    CP_RECOVERY = 100,
    CP_VITALS = 101,
    CP_CONTROL = 102,
    CP_CAMERA = 103,
    CP_SAMPLES = 32,
    CP_HERE = 1,
    CP_VISITOR = 2,
    CP_DOWN = 4,
    CP_STILL = 8,
    CP_REPLAY = 16,
    CP_PAUSED = 32
};

typedef struct {
    int32_t xyz[3];                /* local-cell offset, millimagnitude */
    int16_t q[4], look[3], vel[3]; /* unit quaternion, relative aim + speed at .1 */
    uint32_t hp, capacity, flags;
    uint32_t clock, ack;
    uint16_t stagger, stress;
    CDeck deck;
} CPose;

enum { CP_BASE = offsetof(CPose, deck) };

_Static_assert(CP_BASE == 56 && sizeof(CPose) == 80, "campaign pose");

typedef struct {
    CPose pose;
    uint64_t when, seen, remote;
} CPoint;

typedef struct {
    CPoint v[CP_SAMPLES];
    unsigned n, drop;
    uint64_t room, epoch, last, received, cursor;
    double offset, jitter, period, queue, loss;
} CTrack;

static inline bool cp_valid(const CPose *p) {
    if (!(p->flags & CP_HERE) || (p->flags & ~63u) || !p->clock || p->capacity > 10000000
        || p->hp > p->capacity || ((p->flags & CP_DOWN) && p->hp > 1) || !deck_valid(&p->deck)
        || (p->deck.surface && (p->flags & (CP_DOWN | CP_PAUSED))))
        return false;
    int64_t squared = 0, look = 0, speed = 0;
    for (unsigned i = 0; i < 4; i++) {
        squared += (int64_t)p->q[i] * p->q[i];
        if (i == 3)
            continue;
        if (p->xyz[i] < -250000000 || p->xyz[i] > 250000000)
            return false;
        speed += (int64_t)p->vel[i] * p->vel[i];
        look += (int64_t)p->look[i] * p->look[i];
    }
    return squared > 1050000000 && squared < 1100000000 && speed < 20000 * 20000
           && (look == 0 || (look >= 2500 && look <= 930000000));
}

static inline uint64_t cp_translate(const CTrack *t, uint64_t stamp, uint64_t now) {
    if (!t->n || !stamp || !now)
        return now;
    double value = (double)stamp + t->offset;
    return value < 1 || value > (double)now + 2000 ? now : (uint64_t)(value + .5);
}

static inline unsigned cp_buffer(const CTrack *t) {
    return t->queue > 0 ? (unsigned)lround(t->queue) : 48;
}

/* The application queue is in addition to the engine controller and
   network delay. Measure the sender's sampling interval separately
   from transit jitter. Empty/stale history starts conservatively.
   Slew, not a jump, so a delayed datagram never rewinds playback. */
static inline void cp_cadence(CTrack *t, uint64_t stamp, uint64_t now, uint32_t sequence) {
    uint32_t frames = sequence - t->v[t->n - 1].pose.clock;
    double interval = (double)(stamp - t->last) / frames;
    if (interval >= 6 && interval <= 75)
        t->period += .12 * (interval - t->period);
    double missing = frames > 1 ? 1. - 1. / frames : 0.;
    t->loss = .94 * t->loss + .06 * missing;
    double desired = 1.25 * t->period + 3. + 3. * t->jitter + fmin(44., t->loss * 170.);
    desired = fmax(21., fmin(155., desired));
    double span = (double)(now - t->received);
    t->queue += fmin(fmin(8., span * .35), fmax(-fmin(.85, span * .06), desired - t->queue));
}

static inline bool cp_append(CTrack *t, const CPose *p, uint64_t room, uint64_t epoch,
                             uint64_t stamp, uint64_t now) {
    if (!room || !epoch || !now || !stamp || !cp_valid(p))
        return false;
    if (room != t->room || epoch != t->epoch)
        *t = (CTrack){.room = room, .epoch = epoch};
    if (t->n && (stamp <= t->last || p->clock <= t->v[t->n - 1].pose.clock || now < t->received)) {
        ++t->drop;
        return false;
    }
    double diff = (double)now - (double)stamp;
    if (!t->n || now - t->received > 600 || stamp - t->last > 600 || fabs(diff - t->offset) > 450) {
        t->n = 0;
        t->cursor = 0;
        t->offset = diff;
        t->jitter = 0;
        t->loss = 0;
        t->queue = 48.;
        t->period = 1000. / 60;
    } else {
        /* Fast attack for a shorter path, gradual adjustment for queueing.
           Don't integrate changes in route length into player velocity. */
        double excess = diff - t->offset;
        t->jitter = fmin(60., .93 * t->jitter + .07 * fabs(excess));
        if (t->n >= 2)
            cp_cadence(t, stamp, now, p->clock);
        if (excess < 0)
            t->offset += excess * .4;
        else
            t->offset += fmin(1., excess * .014);
    }
    uint64_t when = cp_translate(t, stamp, now);
    if (t->n && when <= t->v[t->n - 1].when)
        when = t->v[t->n - 1].when + 1;
    if (t->n == CP_SAMPLES) {
        memmove(t->v, t->v + 1, (CP_SAMPLES - 1) * sizeof(CPoint));
        --t->n;
    }
    t->v[t->n++] = (CPoint){*p, when, now, stamp};
    t->last = stamp;
    t->received = now;
    return true;
}

typedef struct {
    float xyz[3], look[3], velocity[3], yaw;
    unsigned flags;
    uint64_t at;
    CDeck deck;
} CPlayback;

static inline float cp_yaw(const int16_t q[4]) {
    double x = q[0] / 32767., y = q[1] / 32767., z = q[2] / 32767., w = q[3] / 32767.;
    return (float)atan2(2. * (w * y + z * x), 1. - 2. * (y * y + x * x));
}

/* Distance to the current aim point can jump when a near obstacle
   crosses the reticle. Do not let the farther point pull the arm ahead
   of the turn, or let opposite rays collapse through the AC itself.
   This affects the displayed look point only. It never aims a round. */
static inline void cp_sight(const CPose *a, const CPose *b, double f, double theta, double turn,
                            double out[3]) {
    double x[3], y[3], first = 0., second = 0.;
    for (unsigned i = 0; i < 3; i++) {
        x[i] = a->look[i];
        y[i] = b->look[i];
        first += x[i] * x[i];
        second += y[i] * y[i];
    }
    if (!first && (!second || !f)) {
        out[0] = -100. * sin(theta);
        out[1] = 6.;
        out[2] = -100. * cos(theta);
        return;
    }
    if (!f || !first || !second) {
        for (unsigned i = 0; i < 3; i++)
            out[i] = .1 * (first ? x[i] : y[i]);
        return;
    }
    first = sqrt(first);
    second = sqrt(second);
    double dot = 0., normal = 0.;
    for (unsigned i = 0; i < 3; i++) {
        x[i] /= first;
        y[i] /= second;
        dot += x[i] * y[i];
    }
    for (unsigned i = 0; i < 3; i++) {
        y[i] -= dot * x[i];
        normal += y[i] * y[i];
    }
    double length = .1 * (first + f * (second - first));
    if (normal < 1e-14 && dot >= 0.) {
        for (unsigned i = 0; i < 3; i++)
            out[i] = length * x[i];
        return;
    }
    double arc;
    if (normal < 1e-14) {
        /* A precise half turn has two valid routes. Follow chassis yaw
           where available. At a vertical pole choose its heading. */
        double h = hypot(x[0], x[2]);
        double d = turn < 0. ? -1. : 1.;
        y[0] = h > 1e-7 ? d * x[2] / h : -sin(theta);
        y[1] = 0.;
        y[2] = h > 1e-7 ? -d * x[0] / h : -cos(theta);
        arc = 3.141592653589793;
    } else {
        normal = sqrt(normal);
        arc = atan2(normal, dot);
        for (unsigned i = 0; i < 3; i++)
            y[i] /= normal;
    }
    double along = length * cos(arc * f), side = length * sin(arc * f);
    for (unsigned i = 0; i < 3; i++)
        out[i] = along * x[i] + side * y[i];
}

enum { CP_PLAY_MS = 450, CP_LABEL_MS = 760 };

static inline bool cp_label_gap(const CTrack *t, uint64_t now, int replay) {
    if (t->n < 2 || t->n > CP_SAMPLES || !t->received || now < t->received
        || now - t->received <= CP_PLAY_MS || now - t->received >= CP_LABEL_MS
        || (replay != 0 && replay != 1))
        return false;
    const CPose *p = &t->v[t->n - 1].pose;
    return p->hp > 1 && (p->flags & (CP_HERE | CP_PAUSED | CP_DOWN)) == CP_HERE
           && !!(p->flags & CP_REPLAY) == replay;
}

static inline bool cp_play(CTrack *t, uint64_t now, const float center[3], CPlayback *out) {
    if (!t->n || now < t->received || now - t->received > CP_PLAY_MS)
        return false;
    unsigned wait = cp_buffer(t);
    uint64_t at = now >= wait ? now - wait : 0;
    /* A burst can increase the adaptive delay between two observations
       on the same render tick. Never seek back into an earlier pair. */
    if (at < t->cursor)
        at = t->cursor;
    unsigned n = 0;
    while (n + 1 < t->n && t->v[n + 1].when <= at)
        ++n;
    const CPoint *a = &t->v[n], *b = &t->v[n + 1 < t->n ? n + 1 : n];
    double f = a == b || at < a->when ? 0. : (at - a->when) / (double)(b->when - a->when);
    double d2 = 0;
    for (unsigned i = 0; i < 3; i++) {
        double d = b->pose.xyz[i] - (double)a->pose.xyz[i];
        d2 += d * d;
    }
    /* A future sample across a hole or warp is not an interpolation
       partner. Ignore it completely until its timestamp. Setting only
       f=0 would rewind to the pre-coast position and restore full
       velocity for a frame just as new packets begin to arrive. */
    if (d2 > 175000. * 175000. || b->when - a->when > 230) {
        b = a;
        f = 0;
    }
    /* Fade the last measured velocity to zero over a short loss.
       Hold the endpoint, not a snap backwards to the last packet on
       the 46th millisecond. Bound the extra travel at high speed. */
    double extrap = 0., coast = 1.;
    if (a == b && at > a->when) {
        double gap = fmin(60., (double)(at - a->when));
        if (!(a->pose.flags & (CP_STILL | CP_DOWN | CP_PAUSED))) {
            double speed = 0.;
            for (unsigned j = 0; j < 3; j++)
                speed += (double)a->pose.vel[j] * a->pose.vel[j];
            double duration = fmin(60., 240000. / fmax(1., sqrt(speed)));
            gap = fmin(duration, gap);
            coast = 1. - gap / duration;
            extrap = .0005 * gap * (1. + coast);
        } else
            coast = 0.;
    }
    double theta = cp_yaw(a->pose.q);
    const double turn = 6.28318530717958647692;
    double delta = cp_yaw(b->pose.q) - theta;
    /* atan2 returned through float can tip an exact +pi to -pi. */
    if (fabs(fabs(delta) - turn * .5) < 1.e-6)
        delta = copysign(turn * .5, delta);
    else
        delta = remainder(delta, turn);
    out->yaw = (float)remainder(theta + f * delta, turn);
    out->flags = a->pose.flags;
    out->at = at;
    double sight[3];
    cp_sight(&a->pose, &b->pose, f, out->yaw, delta, sight);
    for (unsigned j = 0; j < 3; j++) {
        double velocity = .1 * ((1. - f) * a->pose.vel[j] + f * b->pose.vel[j]);
        double position =
            .001 * ((1. - f) * a->pose.xyz[j] + f * b->pose.xyz[j]) + center[j] + velocity * extrap;
        if (!isfinite(position) || fabs(position) > 100000)
            return false;
        out->xyz[j] = (float)position;
        out->velocity[j] = (float)(velocity * coast);
        out->look[j] = (float)(position + sight[j]);
    }
    /* Delayed animation is fine; delayed detachment is not. The newest
       reading must still witness this uninterrupted ride. */
    out->deck = (CDeck){0};
    const CPoint *latest = &t->v[t->n - 1];
    if (now - t->received <= 95 && b->when - a->when <= 110 && at >= a->when && at - a->when <= 110
        && deck_same(&a->pose.deck, &latest->pose.deck))
        out->deck = deck_blend(&a->pose.deck, &b->pose.deck, f, extrap);
    t->cursor = at;
    return true;
}
#endif
