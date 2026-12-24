#ifndef TANDEM_PILOT_DECK
#define TANDEM_PILOT_DECK
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

/* Optional pilot-pose suffix. A coarse surface class and a part index
   are only a consistency check; never select a game object with them.
   passage belongs to one sender, not to the map. */
typedef struct {
    int32_t origin[3];         /* mm in current cell */
    int16_t speed[3], heading; /* decimetres/s, yaw x 10000 */
    uint16_t surface, passage;
} CDeck;

_Static_assert(sizeof(CDeck) == 24, "pilot reference frame");

static inline bool deck_valid(const CDeck *s) {
    if (!s->surface)
        return !memcmp(s, &(CDeck){0}, sizeof(*s));
    if (!s->passage || (s->surface >> 12 != 2 && s->surface >> 12 != 6) || s->heading < -31416
        || s->heading > 31416)
        return false;
    double v = 0;
    for (int j = 0; j < 3; j++) {
        if (s->origin[j] < -250000000 || s->origin[j] > 250000000)
            return false;
        v += (double)s->speed[j] * s->speed[j];
    }
    return v >= 25 && v <= 6400. * 6400.;
}

/* A passage is a continuous translation, not the lifetime of the mesh.
   A turn, reversal or restart cannot carry the old signed error. */
static inline bool deck_aligned(const CDeck *a, const CDeck *b) {
    double ab = 0, aa = 0, bb = 0;
    for (int j = 0; j < 3; j++) {
        double x = a->speed[j], y = b->speed[j];
        ab += x * y;
        aa += x * x;
        bb += y * y;
    }
    return aa > 0 && bb > 0 && ab >= .993 * sqrt(aa * bb);
}

static inline bool deck_same(const CDeck *a, const CDeck *b) {
    return a->surface && a->surface == b->surface && a->passage == b->passage && deck_aligned(a, b)
           && fabs(remainder(((double)a->heading - b->heading) * .0001, 6.28318530718)) < .018;
}

static inline CDeck deck_blend(const CDeck *a, const CDeck *b, double f, double extrap) {
    if (!deck_same(a, b))
        return (CDeck){0};
    CDeck d = *a;
    for (int j = 0; j < 3; j++) {
        d.speed[j] = (int16_t)lround((1. - f) * a->speed[j] + f * b->speed[j]);
        d.origin[j] = (int32_t)lround((1. - f) * a->origin[j] + f * b->origin[j]
                                      + 100. * d.speed[j] * extrap);
    }
    return deck_valid(&d) ? d : (CDeck){0};
}
#endif
