#ifndef TANDEM_UI_PLACEMENT_H
#define TANDEM_UI_PLACEMENT_H
#include "ui/cockpit.h"
#include "pilot/camera/spectator.h"
#include <math.h>

/* Pixel coordinates on this back buffer, not the Windows desktop. Top
   right is AC6's COAM, lower corners are the pilot's own gauges. */
static inline void panel_anchor(const WingPanel *panel, unsigned sw, unsigned sh, unsigned w,
                                unsigned h, unsigned *left, unsigned *top) {
    int limit_x = (int)sw - (int)w, limit_y = (int)sh - (int)h;
    int x = limit_x / 2, y = limit_y / 2;
    if (panel->compact && panel->mark == MARK_VISIBLE) {
        int px = (int)lround(panel->u * sw), py = (int)lround(panel->v * sh);
        x = px - (int)w / 2;
        y = py - (int)h - (int)(sh / 120);
        /* Keep a clear patch around the center dot when a wingmate
           crosses the pilot's sights. No change to the aim solution. */
        int radius = (int)sh / 23;
        int center = (int)sh / 2, middle = (int)sw / 2;
        if (x < middle + radius && x + (int)w > middle - radius && y < center + radius
            && y + (int)h > center - radius)
            y = center - radius - (int)h;
    } else if (panel->compact && panel->mark == MARK_OFFSCREEN) {
        /* Clip the ray from the reticle to the safe rectangle for the
           tile's center. Leave the boss bar and local AP / weapons free.
           Do not use desktop resolution or the pilot's horizontal aim. */
        double a = panel->edge_angle * .017453292519943295;
        double r = sin(a), d = -cos(a);
        double ex = fmax(1., limit_x * .5 - 16);
        double ey = fmax(1., limit_y * .5 - (double)sh * (d < 0 ? .13 : .21));
        double reach = 1. / fmax(fabs(r) / ex, fabs(d) / ey);
        x = (int)lround(limit_x * .5 + r * reach);
        y = (int)lround(limit_y * .5 + d * reach);
    } else if (panel->compact && panel->casualty) {
        /* A single short radio-sized line on the flank. No overlap
           with the boss strip, reticle or either bottom gauge. */
        x = (int)sw / 32;
        y = (int)sh / 4;
    } else if (panel->compact) {
        /* Short co-op actions live between, not on top of, the two
           native corner clusters. Full controls appear only on request. */
        y = (int)sh / 32;
    }
    int margin = panel->mark ? 6 : 16;
    x = x < margin ? margin : x > limit_x - margin ? limit_x - margin : x;
    y = y < margin ? margin : y > limit_y - margin ? limit_y - margin : y;
    *left = (unsigned)(x > 0 ? x : 0);
    *top = (unsigned)(y > 0 ? y : 0);
}
#endif
