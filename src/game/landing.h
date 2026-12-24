#ifndef TANDEM_LANDING_H
#define TANDEM_LANDING_H
/* Each point is in millimetres relative to its own cell. The opening,
   retry and checkpoint pads have distinct arrival tolerances. */
#include <stdint.h>
static const int32_t landing_origin[3] = {117620, 208246, -12849};
static const int32_t landing_retry[3] = {117804, 208239, -12742};
static const int32_t landing_wing[3] = {101980, 211296, 6063};
static const int32_t landing_valley[3] = {-119930, -110540, 142049};
static const int32_t landing_right[3] = {-101014, -109895, 155387};
static const int32_t landing_checkpoint[3] = {1160070, 401459, -1393950};
static const int32_t landing_retry_right[3] = {1178986, 402105, -1380613};
static const int32_t landing_roof[3] = {-117000, 439031, 3797720};
static const int32_t landing_roof_left[3] = {-138720, 442121, 3796736};

static inline bool landing_near(const int32_t *p, const int32_t *anchor, double tolerance) {
    double d = 0;
    for (unsigned j = 0; j < 3; j++) {
        double a = (double)p[j] - anchor[j];
        d += a * a;
    }
    return d <= tolerance * tolerance;
}

/* Comparing the returned pad as well as testing for a match prevents
   pairing two different starting points, even inside a single mission. */
static inline const int32_t *landing_partner(const int32_t p[3]) {
    if (landing_near(p, landing_origin, 160) || landing_near(p, landing_retry, 120))
        return landing_wing;
    if (landing_near(p, landing_valley, 160))
        return landing_right;
    if (landing_near(p, landing_checkpoint, 160))
        return landing_retry_right;
    if (landing_near(p, landing_roof, 155))
        return landing_roof_left;
    return 0;
}
#endif
