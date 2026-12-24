#ifndef TANDEM_STATION_CURSOR_H
#define TANDEM_STATION_CURSOR_H
/* Pure, per-controller translation filter. All vectors in this file
   are millimetres; clocks are milliseconds. A sample is immutable and
   belongs to one life. A repeat may advance presentation, never the host
   sample, attack, heading, graph, or authority expiration. The caller
   supplies only prior confirmed movement, not the future game result. */
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { OU_WALK = 1, OU_FLIGHT = 2, OU_SEQUENCE = 3 };

typedef struct {
    uint64_t sent;
    unsigned serial, age, kind;
    double point[3];
} OUFrame;

typedef struct {
    OUFrame sample[4];
    unsigned count;
    uint64_t seen, full;
    double nominal, period, phase, span[3], floor, share, recent;
    bool aligned;
} OUPath;

typedef struct {
    double step[3], offset[3], credit[3], desired[3];
    unsigned model;
} OUResult;

static inline double ou_len(const double x[3]) {
    return sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
}

static inline void ou_clip(double x[3], double limit) {
    double d = ou_len(x);
    if (d > limit)
        for (int k = 0; k < 3; k++)
            x[k] *= limit / d;
}

static inline bool ou_push(OUPath *p, const OUFrame *f, uint64_t now) {
    if (!now || !f->sent || !f->serial || f->kind < OU_WALK || f->kind > OU_SEQUENCE
        || f->age > 145)
        return false;
    for (unsigned k = 0; k < 3; k++)
        if (!(fabs(f->point[k]) <= 500000000.))
            return false;
    const OUFrame *last = p->sample;
    if (p->count) {
        if (now < p->seen || now - p->seen > 105 || f->kind != last->kind
            || f->serial < last->serial || f->sent < last->sent)
            return false;
        if (f->serial == last->serial) {
            if (f->sent != last->sent || memcmp(f->point, last->point, sizeof f->point)
                || now - p->seen > 65)
                return false;
            return true;
        }
        uint64_t gap = f->sent - last->sent;
        if (gap < 5 || gap > 105)
            return false;
        /* Quantized transport ticks are not exact engine-frame durations.
           Follow a stable sender period with a bounded phase error. For
           a genuine pause, changing cadence, or a missed beat outside the
           lock range, measure exactly from the last phase-corrected time. */
        double observed = (double)gap - p->phase;
        if (!p->period)
            p->period = gap;
        unsigned beats = (unsigned)fmin(3., fmax(1., round(observed / p->period)));
        double residual = observed - beats * p->period;
        bool steady = fabs(residual) <= fmin(5., fmax(2.75, .24 * p->period));
        double span = steady ? observed - .9 * residual : observed;
        if (span < 4. || span > 110.)
            return false;
        p->phase = span - observed;
        p->span[2] = p->span[1];
        p->span[1] = p->span[0];
        p->span[0] = span;
        p->period = steady ? fmax(5., fmin(55., p->period + .024 * residual / beats)) : gap;
        double v[3];
        for (int k = 0; k < 3; k++)
            v[k] = (f->point[k] - last->point[k]) / span;
        /* A scripted relocation or discontinuity is not a velocity. */
        if (ou_len(v) > (f->kind == OU_SEQUENCE ? 380. : f->kind == OU_FLIGHT ? 315. : 200.))
            return false;
    }
    if (!p->count) {
        p->floor = f->age;
        p->share = f->kind == OU_FLIGHT ? 1. : 0.;
    } else
        p->floor = fmin(f->age, p->floor + .03 * p->span[0]);
    if (p->count < 4)
        p->count++;
    for (unsigned j = p->count - 1; j > 0; j--)
        p->sample[j] = p->sample[j - 1];
    p->sample[0] = *f;
    p->seen = now;
    return true;
}

static inline unsigned ou_curve(const OUPath *p, double velocity[3], double accel[3]) {
    double dt[3], v[3][3], sum = 0., lo = 60., hi = 0.;
    for (unsigned j = 0; j < 3; j++) {
        dt[j] = p->span[j];
        lo = fmin(lo, dt[j]);
        hi = fmax(hi, dt[j]);
        sum += dt[j];
    }
    if (hi - lo <= 2.)
        for (int j = 0; j < 3; j++)
            dt[j] = sum / 3.;
    for (int j = 0; j < 3; j++)
        for (int k = 0; k < 3; k++)
            v[j][k] = (p->sample[j].point[k] - p->sample[j + 1].point[k]) / dt[j];
    double acc[3], jerk[3];
    for (int k = 0; k < 3; k++) {
        double a = 2. * (v[0][k] - v[1][k]) / (dt[0] + dt[1]);
        double b = 2. * (v[1][k] - v[2][k]) / (dt[1] + dt[2]);
        acc[k] = .5 * (a + b);
        jerk[k] = a - b;
    }
    bool curve =
        p->sample->kind == OU_SEQUENCE && ou_len(acc) < .6 && ou_len(jerk) < .12 && hi - lo <= 2.;
    for (int k = 0; k < 3; k++) {
        accel[k] = curve ? acc[k] : 0.;
        velocity[k] = v[0][k] + .5 * dt[0] * accel[k];
    }
    return curve ? 2 : 1;
}

static inline OUResult ou_step(OUPath *p, OUFrame f, uint64_t now, double dt,
                               const double position[3], const double prior_motion[3]) {
    OUResult r = {0};
    bool fresh = !p->count || p->sample->serial != f.serial;
    if (!(dt > .0 && dt <= 42.) || !ou_push(p, &f, now)) {
        *p = (OUPath){0};
        return r;
    }
    bool held = dt < 4.;
    if (!held) {
        p->nominal = dt;
        p->full = now;
    }
    if (p->count < 4 || !p->full || now < p->full || now - p->full > 175
        || !(ou_len(prior_motion) <= 25000.))
        return r;
    if (held)
        dt = p->nominal;
    /* The native animation can accelerate into a traversal before the
       source history does. Respect that uncertainty at BOTH ends. */
    if (f.kind == OU_SEQUENCE && ou_len(prior_motion) > 400. * dt)
        return r;
    double direct[3];
    for (int k = 0; k < 3; k++)
        direct[k] = f.point[k] - position[k];
    if (fresh)
        p->aligned = f.age <= 2 && ou_len(direct) <= 12.;
    if (p->aligned && !held)
        return r;
    bool large = f.kind == OU_SEQUENCE, ac = f.kind == OU_FLIGHT;
    double vel[3], acc[3];
    r.model = ou_curve(p, vel, acc);
    double reserve = large ? fmax(0., p->floor - 85.) : fmin(p->floor, fmax(20., p->floor - 41.));
    double lead = fmin(large ? 115. : 88., fmax(0., f.age - p->phase - reserve));
    for (int k = 0; k < 3; k++)
        r.offset[k] = lead * (vel[k] + .5 * lead * acc[k]);
    if (ac)
        r.offset[1] = fmin(1800., fmax(-1800., r.offset[1]));
    ou_clip(r.offset, large ? 24500. : 7200.);
    double mag = ou_len(vel) * dt;
    if (mag >= 15. && !held) {
        double ratio = 0.;
        for (int k = 0; k < 3; k++)
            ratio += prior_motion[k] * vel[k] * dt / (mag * mag);
        double missing = fmin(1., fmax(0., (1. - ratio - .15) / .85));
        p->share += dt / ((ac ? 16. : 75.) + dt) * (missing - p->share);
    }
    double gain = dt / (dt + (large ? 24. : ac ? 39. : 71.));
    double debt[3];
    p->recent = fmax(mag / dt, p->recent * 125. / (125. + dt));
    for (int k = 0; k < 3; k++)
        debt[k] = gain * (direct[k] + r.offset[k]);
    if (ac)
        ou_clip(debt, dt * fmin(55., 10. + .22 * p->recent));
    double bias[3];
    for (int k = 0; k < 3; k++)
        bias[k] = (1. - p->share) * vel[k] * dt - prior_motion[k];
    /* Ascending local inertia may outlive the corresponding sender
       boost. A projection along the new velocity cannot account for it.
       Keep directional feedback, bound one-frame impulse surprises. */
    ou_clip(bias, dt * 50.);
    for (int k = 0; k < 3; k++) {
        double speed = vel[k] + (lead + .5 * dt) * acc[k];
        double feed = held ? speed * dt : p->share * speed * dt + (ac ? bias[k] : 0.);
        r.credit[k] = debt[k];
        r.desired[k] = speed * dt;
        r.step[k] = debt[k] + feed;
    }
    if (!(ou_len(r.step) < 35000.))
        return (OUResult){0};
    return r;
}

/* Motion policy: When AC6 already integrated a native displacement, pay
   only the outstanding movement in this same simulation step. */
static inline bool ou_complete(const OUResult *guide, const double motion[3], double total[3]) {
    if (!guide->model || !(ou_len(motion) < 25000.))
        return false;
    double difference[3];
    for (int k = 0; k < 3; k++)
        difference[k] = guide->desired[k] - motion[k];
    double moving = ou_len(guide->desired);
    double weight =
        fmax(0., fmin(1., (ou_len(difference) - .1 * moving) / fmax(10., .55 * moving)));
    for (int k = 0; k < 3; k++)
        total[k] = guide->credit[k] + motion[k] + weight * difference[k];
    return ou_len(total) < 35000.;
}
#endif
