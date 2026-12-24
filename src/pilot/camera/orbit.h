#ifndef TANDEM_SPECTATOR_ORBIT_H
#define TANDEM_SPECTATOR_ORBIT_H

/* A camera is a frame and an offset, not 12 unrelated numbers. Extract
   a proper rotation by removing a possible reflection of the right row;
   restore the original handedness after interpolation. Quaternion order
   here is xyz,w and the three basis vectors are stored as rows. */
typedef struct {
    double v[4];
} SpectatorRotation;

static bool rotation_unit(SpectatorRotation *q) {
    double square = 0.;
    for (unsigned i = 0; i < 4; i++)
        square += q->v[i] * q->v[i];
    if (!(square > .25 && square < 2.))
        return false;
    double scale = 1. / sqrt(square);
    for (unsigned i = 0; i < 4; i++)
        q->v[i] *= scale;
    return true;
}

static bool rotation_of(const ViewPose *v, int sign, SpectatorRotation *out) {
    double m[3][3];
    for (unsigned i = 0; i < 3; i++)
        for (unsigned j = 0; j < 3; j++)
            m[i][j] = v->v[i][j] * (i ? 1. : sign);
    double trace = m[0][0] + m[1][1] + m[2][2], *q = out->v;
    if (trace > 0.) {
        double s = 2. * sqrt(1. + trace);
        q[3] = .25 * s;
        for (unsigned i = 0; i < 3; i++) {
            unsigned j = (i + 1) % 3, k = (i + 2) % 3;
            q[i] = (m[k][j] - m[j][k]) / s;
        }
    } else {
        unsigned i = m[0][0] > m[1][1] ? 0 : 1;
        if (m[2][2] > m[i][i])
            i = 2;
        unsigned j = (i + 1) % 3, k = (i + 2) % 3;
        double s = 2. * sqrt(1. + m[i][i] - m[j][j] - m[k][k]);
        if (!(s > 0.))
            return false;
        q[i] = .25 * s;
        q[3] = (m[k][j] - m[j][k]) / s;
        q[j] = (m[j][i] + m[i][j]) / s;
        q[k] = (m[k][i] + m[i][k]) / s;
    }
    return rotation_unit(out);
}

static void rotation_rows(const SpectatorRotation *r, int sign, double m[3][3]) {
    const double *q = r->v;
    for (unsigned i = 0; i < 3; i++) {
        unsigned j = (i + 1) % 3, k = (i + 2) % 3;
        double s = i ? 1. : sign;
        m[i][i] = s * (1. - 2. * (q[j] * q[j] + q[k] * q[k]));
        m[i][j] = s * 2. * (q[i] * q[j] - q[3] * q[k]);
        m[i][k] = s * 2. * (q[i] * q[k] + q[3] * q[j]);
    }
}

static bool rotation_between(SpectatorRotation a, SpectatorRotation b, double t,
                             SpectatorRotation *out) {
    double d = 0.;
    for (unsigned i = 0; i < 4; i++)
        d += a.v[i] * b.v[i];
    if (d < 0.) {
        d = -d;
        for (unsigned i = 0; i < 4; i++)
            b.v[i] = -b.v[i];
    }
    double x = 1. - t, y = t;
    if (d < .99999) {
        double arc = acos(d), s = sin(arc);
        x = sin(arc * (1. - t)) / s;
        y = sin(arc * t) / s;
    }
    for (unsigned i = 0; i < 4; i++)
        out->v[i] = x * a.v[i] + y * b.v[i];
    return rotation_unit(out);
}

/* The endpoint length is already bounded. Rounding three components
   separately can exceed the wire radius by less than one centimetre. */
static bool arm_round(const double in[3], int16_t arm[3]) {
    int64_t sum = 0;
    for (unsigned i = 0; i < 3; i++) {
        if (!(fabs(in[i]) <= 25000.001))
            return false;
        arm[i] = (int16_t)lround(in[i]);
        sum += (int64_t)arm[i] * arm[i];
    }
    for (unsigned k = 0; k < 2 && sum > 25000LL * 25000; k++) {
        unsigned j = 0;
        for (unsigned i = 1; i < 3; i++)
            if (abs(arm[i]) > abs(arm[j]))
                j = i;
        sum -= 2 * abs(arm[j]) - 1;
        arm[j] += (arm[j] > 0 ? -1 : 1);
    }
    return sum <= 25000LL * 25000;
}

/* Keep a stationary eye still during a pan. When the two camera arms
   agree more closely in their own view frames, move them with the AC6
   orbit instead. Blend only measured offsets, never extrapolate past
   the latest view or infer visibility through terrain. */
static ViewSample blend(const MovingLens *a, const MovingLens *b, uint64_t when) {
    if (when <= a->when || b->when <= a->when)
        return a->q;
    if (when >= b->when)
        return b->q;
    if (a->q.to != b->q.to || a->q.episode != b->q.episode)
        return a->q;
    ViewPose x = {0}, y = {0};
    if (!unpack(&a->q, &x) || !unpack(&b->q, &y) || handedness(&x) != handedness(&y))
        return a->q;
    int sign = handedness(&x);
    double t = (double)(when - a->when) / (b->when - a->when);
    SpectatorRotation qa, qb, q;
    if (!rotation_of(&x, sign, &qa) || !rotation_of(&y, sign, &qb)
        || !rotation_between(qa, qb, t, &q))
        return a->q;
    double left[3][3], right[3][3], mid[3][3];
    rotation_rows(&qa, sign, left);
    rotation_rows(&qb, sign, right);
    rotation_rows(&q, sign, mid);
    double local[3] = {0}, world[3], world_dot = 0., local_dot = 0.;
    ViewSample m = a->q;
    for (unsigned i = 0; i < 3; i++) {
        double u = 0., v = 0.;
        world_dot += (double)a->q.arm[i] * b->q.arm[i];
        world[i] = (1. - t) * a->q.arm[i] + t * b->q.arm[i];
        for (unsigned j = 0; j < 3; j++) {
            u += left[i][j] * a->q.arm[j];
            v += right[i][j] * b->q.arm[j];
            m.row[i][j] = (int16_t)lround(fmin(1., fmax(-1., mid[i][j])) * 32767.);
        }
        local_dot += u * v;
        for (unsigned j = 0; j < 3; j++)
            local[j] += ((1. - t) * u + t * v) * mid[i][j];
    }
    return arm_round(local_dot > world_dot + .001 ? local : world, m.arm) ? m : a->q;
}
#endif
