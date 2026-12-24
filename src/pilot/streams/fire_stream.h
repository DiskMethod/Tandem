#ifndef TANDEM_PRIVATE_FIRE_STREAM_H
#define TANDEM_PRIVATE_FIRE_STREAM_H
/* NR2: only physically observed starter discharges, not trigger presses,
   graph states, arbitrary projectiles or hits. No target handles, engine
   identifiers, ammo writes or raw game messages. Positions are relative
   to the pilot, not the current local cell; rifle and ports 1..4 only. */
#include "pilot/streams/stream.h"
#include <math.h>
#include <stddef.h>

enum { NR_SHOTS = 8, NR_RIFLE = 1, NR_RACK = 2, NR_LAST_PORT = 5, NR_NONE = 0, NR_POINT = 1 };

typedef struct {
    uint32_t serial;
    uint16_t age;
    uint8_t mount, aim;
    uint32_t series;
    int16_t muzzle[3], ahead[3], up[3];
    uint16_t spare;
    int32_t point[3];
} NrShot;

typedef struct {
    NrShot record[NR_SHOTS];
} NrSalvo;

_Static_assert(sizeof(NrShot) == 44 && offsetof(NrShot, series) == 8
                   && offsetof(NrShot, muzzle) == 12 && offsetof(NrShot, point) == 32
                   && sizeof(NrSalvo) == 352,
               "NR2 layout");

typedef struct {
    uint32_t mount, aim, series;
    float pose[12], point[4];
} NrGeometry;

static inline bool nr_shot_ok(const NrShot *v) {
    if (!v || !v->serial || !v->series || v->series > 1048575 || v->spare || v->mount < NR_RIFLE
        || v->mount > NR_LAST_PORT || v->aim > NR_POINT
        || (v->mount != NR_RIFLE && v->aim != NR_POINT))
        return false;
    int64_t offset = 0, forward = 0, up = 0, dot = 0, distance = 0;
    for (unsigned j = 0; j < 3; j++) {
        int64_t a = v->ahead[j], b = v->up[j], d = v->point[j], r = v->muzzle[j];
        if (a == INT16_MIN || b == INT16_MIN || d > 15000000 || d < -15000000)
            return false;
        forward += a * a;
        up += b * b;
        dot += a * b;
        offset += r * r;
        distance += d * d;
    }
    return offset >= 1000LL * 1000 && offset <= 24000LL * 24000 && forward >= 1072000000
           && forward <= 1075000000 && up >= 1072000000 && up <= 1075000000 && dot >= -2000000
           && dot <= 2000000
           && (v->aim ? distance >= 1000LL * 1000 && distance <= 15000000LL * 15000000
                      : distance == 0);
}

static inline bool nr_salvo_ok(const NrSalvo *s, bool active, uint64_t tick) {
    bool empty = false;
    uint16_t age = NR_HISTORY;
    uint32_t last = 0;
    for (unsigned i = 0; i < NR_SHOTS; i++) {
        const NrShot *v = &s->record[i];
        if (!v->serial) {
            if (memcmp(v, &(NrShot){0}, sizeof(*v)))
                return false;
            empty = true;
        } else {
            if (!active || empty || !nr_shot_ok(v) || (last && v->serial < last) || v->age > age
                || v->age > tick)
                return false;
            last = v->serial;
            age = v->age;
        }
    }
    return true;
}

/* Convert only a physically observed pose with an orthogonal right-handed
   muzzle basis. Do not construct a firing direction from player rotation. */
static inline bool nr_measure_shot(const NrGeometry *g, const int32_t actor[3], NrShot *v) {
    if (!g || !actor || !v || g->mount > NR_LAST_PORT || g->aim > NR_POINT)
        return false;
    NrShot shot = {
        .serial = 1, .mount = (uint8_t)g->mount, .aim = (uint8_t)g->aim, .series = g->series};
    for (unsigned j = 0; j < 3; j++) {
        int k = (j + 1) % 3, l = (j + 2) % 3;
        double a = g->pose[4 * j + 2], up = g->pose[4 * j + 1],
               r = 1000. * g->pose[4 * j + 3] - actor[j];
        double cross = (double)g->pose[k * 4 + 1] * g->pose[l * 4 + 2]
                       - (double)g->pose[l * 4 + 1] * g->pose[k * 4 + 2];
        if (!(fabs(a) <= 1.00001 && fabs(up) <= 1.00001 && fabs(r) <= 24000
              && fabs(cross - g->pose[j * 4]) < .002))
            return false;
        shot.muzzle[j] = (int16_t)lround(r);
        shot.ahead[j] = (int16_t)lround(a * 32767);
        shot.up[j] = (int16_t)lround(up * 32767);
        if (g->aim) {
            double d = 1000. * g->point[j] - actor[j];
            if (!(fabs(d) <= 15000000))
                return false;
            shot.point[j] = (int32_t)lround(d);
        }
    }
    if (!nr_shot_ok(&shot))
        return false;
    *v = shot;
    return true;
}

static inline bool nr_place_shot(const NrShot *s, const int32_t actor[3], NrGeometry *out) {
    if (!actor || !out || !nr_shot_ok(s))
        return false;
    NrGeometry g = {.mount = s->mount, .aim = s->aim, .series = s->series};
    double f[3], u[3], dot = 0, n = 0, sum = 0;
    for (unsigned j = 0; j < 3; j++) {
        f[j] = s->ahead[j] / 32767.;
        u[j] = s->up[j] / 32767.;
        dot += u[j] * f[j];
        n += f[j] * f[j];
    }
    for (unsigned j = 0; j < 3; j++) {
        u[j] -= dot / n * f[j];
        sum += u[j] * u[j];
    }
    for (unsigned j = 0; j < 3; j++) {
        if (actor[j] < -100000000 || actor[j] > 100000000)
            return false;
        u[j] /= sqrt(sum);
        f[j] /= sqrt(n);
        g.pose[j * 4 + 1] = (float)u[j];
        g.pose[j * 4 + 2] = (float)f[j];
        g.pose[j * 4 + 3] = (float)((actor[j] + s->muzzle[j]) * .001);
        if (s->aim)
            g.point[j] = (float)((actor[j] + s->point[j]) * .001);
    }
    if (s->aim)
        g.point[3] = 1;
    for (unsigned j = 0; j < 3; j++) {
        unsigned k = (j + 1) % 3, l = (j + 2) % 3;
        g.pose[j * 4] = (float)(u[k] * f[l] - u[l] * f[k]);
    }
    *out = g;
    return true;
}

/* A discharge never travels independently from the exact observed
   attachment entry. One rifle and one shoulder release may coincide.
   An orphan or a stale repeat can never be reattached to a new trigger. */
static inline unsigned nr_release(unsigned lane) {
    return lane ? 4u : 2u; /* rack port row 7, rifle firing row 1 */
}

static inline bool nr_bound_shots(const NrSalvo *s, const NrWindow *w, bool active, uint64_t tick) {
    if (!nr_salvo_ok(s, active, tick))
        return false;
    unsigned prev = 0;
    for (unsigned i = 0; i < NR_SHOTS && s->record[i].serial; i++) {
        const NrShot *v = &s->record[i];
        unsigned lane = (v->mount != NR_RIFLE);
        if (i && v->serial == s->record[i - 1].serial && prev >= lane)
            return false;
        bool found = false;
        for (unsigned j = 0; j < NR_DEPTH; j++) {
            const NrEvent *e = &w->event[j];
            if (v->serial == e->serial && e->age == v->age
                && e->state[5 + lane] == nr_release(lane))
                found = true;
        }
        if (!found)
            return false;
        prev = lane;
    }
    return true;
}

typedef struct {
    NrShot at[NR_DEPTH][2];
} NrMuzzles;

static inline bool nr_match_shot(NrMuzzles *s, const NrShot *v) {
    if (!s || !nr_shot_ok(v))
        return false;
    NrShot *saved = &s->at[v->serial % NR_DEPTH][v->mount != NR_RIFLE];
    if (v->serial <= saved->serial)
        return false;
    *saved = *v;
    return true;
}

static inline void nr_fire_export(const NrMuzzles *m, const NrWindow *w, NrSalvo *s) {
    unsigned n = 0;
    memset(s, 0, sizeof(*s));
    for (unsigned j = 0; j < NR_DEPTH && w->event[j].serial; j++) {
        const NrEvent *e = &w->event[j];
        for (unsigned lane = 0; lane < 2 && n < NR_SHOTS; lane++) {
            const NrShot *v = &m->at[e->serial % NR_DEPTH][lane];
            if (v->serial != e->serial || e->state[5 + lane] != nr_release(lane))
                continue;
            s->record[n] = *v;
            s->record[n++].age = e->age;
        }
    }
}
#endif
