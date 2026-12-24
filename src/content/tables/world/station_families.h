/* Eligible controller types. Each live actor is checked separately. */
#ifndef TANDEM_STATION_FAMILIES_H
#define TANDEM_STATION_FAMILIES_H
#include "content/gameplay.h"
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/frames.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/frames.inc"
#else
static const uint16_t or_frames[] = {
    2,    3,    27,   104,  375,  511,  512,  513,  591,  592,  593,  696,  771,  795,  881,  937,
    938,  1064, 1284, 1419, 1420, 1496, 1659, 1660, 1743, 1744, 1745, 1818, 1819, 1820, 1888, 1889,
    1890, 1935, 1936, 1937, 1938, 2018, 2019, 2020, 2036, 2129, 2214, 2238, 2239, 2240, 2241, 2242,
    2243, 2261, 2481, 2595, 2596, 2597, 2769, 2770, 2771, 2911, 2914, 3006, 3127, 3162, 3171,
};
#endif

static inline bool or_ac(unsigned i) {
    unsigned lo = 0, hi = W_COUNT(or_frames);
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (or_frames[m] < i)
            lo = m + 1;
        else
            hi = m;
    }
    return lo < W_COUNT(or_frames) && or_frames[lo] == i;
}
#endif
