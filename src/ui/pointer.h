#ifndef TANDEM_MENU_POINTER_H
#define TANDEM_MENU_POINTER_H
#include "ui/menu.h"

/* Paint and hit testing use the same logical coordinates. Present reports
   the actual blit rectangle, not the monitor size, DPI or AC6 resolution
   setting. No cursor warp and no assumption that the client starts at 0,0. */
enum {
    UI_W = 558,
    UI_LEFT = 21,
    UI_FIRST = 86,
    UI_ROW = 42,
    UI_ITEM = 37,
    UI_PREV = CO_ROWS,
    UI_NEXT = CO_ROWS + 1,
    UI_MISS = CO_ROWS + 2
};

typedef struct {
    unsigned layout, revision, surface_w, surface_h, x, y, w, h;
    uint64_t at;
} UiPlane;

typedef struct {
    unsigned layout, pressed;
    int x, y;
    bool visible, held, moved;
} UiPointer;

static inline int ui_height(unsigned rows) {
    return 93 + (int)rows * UI_ROW + 64 + 36;
}

static inline int ui_clamp(int x, int lim) {
    return x < 0 ? 0 : x >= lim ? lim - 1 : x;
}

static inline int ui_delta(int d) {
    return d < -4096 ? -4096 : d > 4096 ? 4096 : d;
}

static inline int ui_axis(int c, int client, unsigned extent, unsigned origin, unsigned span,
                          int units) {
    double p = ((double)c + .5) * extent / client;
    double v = (p - origin) * units / span;
    return v < 0 ? -1 : v >= units ? units : (int)v;
}

static inline unsigned ui_hit(const WingPanel *panel, int x, int y) {
    if (!panel->page || panel->compact || panel->hidden || panel->rows > CO_ROWS || x < UI_LEFT
        || x >= UI_W - UI_LEFT)
        return UI_MISS;
    if (panel->pages && y >= 48 && y < 82) {
        if (x >= 438 && x < 485)
            return UI_PREV;
        if (x >= 490 && x < UI_W - UI_LEFT)
            return UI_NEXT;
    }
    if (y < UI_FIRST)
        return UI_MISS;
    unsigned row = (unsigned)(y - UI_FIRST) / UI_ROW;
    if (row >= panel->rows || (y - UI_FIRST) % UI_ROW >= UI_ITEM || (panel->disabled & (1u << row)))
        return UI_MISS;
    return row;
}

/* Press and release must hit the same enabled option on the same list.
   A refresh of AP or the pointer itself does not change list identity. */
static inline unsigned ui_pointer(UiPointer *p, CoMenu *menu, const WingPanel *panel,
                                  const UiPlane *r, int width, int height, int x, int y,
                                  bool relative, int dx, int dy, bool held, bool nav) {
    if (!panel->page || panel->page != menu->page || panel->rows > CO_ROWS || !r->layout
        || r->layout != panel->layout || !r->w || !r->h || !r->surface_w || !r->surface_h
        || width < 1 || height < 1) {
        *p = (UiPointer){.held = held, .pressed = UI_MISS};
        return 0;
    }
    bool init = p->layout != r->layout;
    int h = ui_height(panel->rows);
    if (init) {
        p->layout = r->layout;
        p->pressed = UI_MISS;
        p->x = UI_W / 2;
        p->y = UI_FIRST + UI_ROW * (int)panel->selected + UI_ITEM / 2;
        p->visible = p->moved = false;
    }
    int old_x = p->x, old_y = p->y;
    if (relative) {
        p->x = ui_clamp(p->x + ui_delta(dx), UI_W);
        p->y = ui_clamp(p->y + ui_delta(dy), h);
    } else {
        p->x = ui_axis(x, width, r->surface_w, r->x, r->w, UI_W);
        p->y = ui_axis(y, height, r->surface_h, r->y, r->h, h);
    }
    bool change = !init && (p->x != old_x || p->y != old_y);
    p->moved = change || init;
    if (change && !nav)
        p->visible = relative;
    if (nav || !relative)
        p->visible = false;
    unsigned row = ui_hit(panel, p->x, p->y);
    if (!nav && row < CO_ROWS && (change || (!relative && init) || held))
        menu->cursor = row;
    if (nav || (relative && !p->visible))
        row = UI_MISS;
    unsigned result = 0;
    if (held && !p->held && !init)
        p->pressed = row;
    if (!held && p->held) {
        if (p->pressed == row && row != UI_MISS)
            result = row == UI_PREV ? NAV_PREV : row == UI_NEXT ? NAV_NEXT : NAV_FIRST << row;
        p->pressed = UI_MISS;
    }
    if (nav)
        p->pressed = UI_MISS;
    p->held = held;
    return result;
}
#endif
