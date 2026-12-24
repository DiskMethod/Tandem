#ifndef TANDEM_PAINT_H
#define TANDEM_PAINT_H
#include "ui/cockpit.h"

enum { UI_LIMIT_X = 920, UI_LIMIT_Y = 880 };

typedef struct {
    unsigned width, height, revision;
    const uint32_t *bgra;
} UiRaster;

bool paint_panel(const WingPanel *panel, unsigned width, unsigned height, UiRaster *image);
#endif
