#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include "ui/paint.h"
#include "ui/version.h"
#include "ui/pointer.h"
#include "pilot/camera/spectator.h"

enum { HEAD, LEAD, OPTIONS, BODY, SMALL, CODE, NFONTS };

static struct {
    HDC dc;
    HBITMAP bitmap, old;
    HFONT font[NFONTS];
    uint32_t *bits;
    double scale;
    unsigned w, h;
    uint32_t stamp;
} art;

#define BG RGB(24, 28, 38)
#define CARD RGB(40, 45, 58)
#define ACTIVE RGB(219, 225, 233)
#define ICE RGB(230, 234, 240)
#define MUTE RGB(174, 184, 202)
#define FAINT RGB(83, 94, 111)
#define DIM RGB(128, 140, 158)
#define DARK RGB(23, 28, 38)
#define GOLD RGB(254, 201, 121)
#define LINK RGB(131, 216, 240)

static int px(int v) {
    return (int)lround(v * art.scale);
}

static void box(int x, int y, int right, int bottom, COLORREF ink) {
    RECT r = {px(x), px(y), px(right), px(bottom)};
    HBRUSH b = GetStockObject(DC_BRUSH);
    SetDCBrushColor(art.dc, ink);
    FillRect(art.dc, &r, b);
}

static void letters(int x, int y, int x2, int y2, const char *str, int face, COLORREF color,
                    UINT flags) {
    WCHAR temp[200] = {0};
    int n = MultiByteToWideChar(CP_UTF8, 0, str, -1, temp, 200);
    if (n <= 0)
        return;
    RECT r = {px(x), px(y), px(x2), px(y2)};
    HGDIOBJ old = SelectObject(art.dc, art.font[face]);
    SetTextColor(art.dc, color);
    DrawTextW(art.dc, temp, n - 1, &r, DT_NOPREFIX | DT_END_ELLIPSIS | flags);
    SelectObject(art.dc, old);
}

static void text(int x, int y, int right, int height, const char *label, int size, COLORREF color) {
    letters(x, y, right, y + height, label, size, color, DT_SINGLELINE | DT_VCENTER);
}

static void code(int x, int y, int end, int h, const char *s, COLORREF ink) {
    letters(x, y, end, y + h, s, CODE, ink, DT_SINGLELINE | DT_RIGHT | DT_VCENTER);
}

static void arrow(int x, int y, int direction, int altitude, COLORREF color) {
    double r = direction * .01745329252, s = sin(r), c = cos(r);
    static const int corner[][2] = {{0, -11}, {8, 8}, {0, 4}, {-8, 8}};
    POINT tips[4];
    for (unsigned i = 0; i < 4; i++) {
        int a = corner[i][0], b = corner[i][1];
        tips[i].x = px(x + (int)lround(c * a - s * b));
        tips[i].y = px(y + (int)lround(s * a + c * b));
    }
    HGDIOBJ pen = SelectObject(art.dc, GetStockObject(NULL_PEN));
    HGDIOBJ brush = SelectObject(art.dc, GetStockObject(DC_BRUSH));
    SetDCBrushColor(art.dc, color);
    Polygon(art.dc, tips, 4);
    SelectObject(art.dc, pen);
    SelectObject(art.dc, brush);
    if (altitude > 18 || altitude < -18) {
        int sign = altitude > 0 ? 1 : -1;
        for (int i = 0; i < 4; i++)
            box(x + 13 + i * 2, y - 4 + i * sign * 2, x + 16 + i * 2, y - 1 + i * sign * 2, color);
    }
}

static bool prepare(int w, int h, double scale) {
    if (!art.dc)
        art.dc = CreateCompatibleDC(NULL);
    if (!art.dc)
        return false;
    if (art.bitmap) {
        SelectObject(art.dc, art.old);
        DeleteObject(art.bitmap);
        art.bits = NULL;
    }
    for (unsigned i = 0; i < NFONTS; i++) {
        if (art.font[i])
            DeleteObject(art.font[i]);
        art.font[i] = NULL;
    }
    art.w = (unsigned)w;
    art.h = (unsigned)h;
    art.scale = scale;
    art.stamp = 0;
    BITMAPINFO descriptor = {0};
    descriptor.bmiHeader = (BITMAPINFOHEADER){.biSize = sizeof(BITMAPINFOHEADER),
                                              .biWidth = w,
                                              .biHeight = -h,
                                              .biPlanes = 1,
                                              .biBitCount = 32,
                                              .biCompression = BI_RGB};
    art.bitmap = CreateDIBSection(art.dc, &descriptor, DIB_RGB_COLORS, (void **)&art.bits, NULL, 0);
    if (!art.bitmap || !art.bits)
        return false;
    art.old = SelectObject(art.dc, art.bitmap);
    const int size[] = {25, 19, 20, 17, 15, 16};
    for (unsigned i = 0; i < NFONTS; i++) {
        art.font[i] = CreateFontW(-px(size[i]), 0, 0, 0, i == HEAD ? 500 : 400, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                                  i == CODE ? L"Consolas" : L"Arial");
        if (!art.font[i])
            return false;
    }
    SetBkMode(art.dc, TRANSPARENT);
    return true;
}

/* The marker is deliberately a small, high-contrast plate. Color is
   never the only signal: the symbol, AP line and DOWN state survive
   different paint schemes, bright skies and the HDR conversion. */
static void nameplate(const WingPanel *panel, int w, int h) {
    bool edge = panel->mark == MARK_OFFSCREEN;
    COLORREF accent = panel->down ? GOLD : LINK;
    box(0, 0, w, h, RGB(16, 24, 32));
    if (edge)
        arrow(17, 14, panel->angle, 0, accent);
    else {
        for (int i = 0; i < 6; i++) {
            box(8 + i, 10 + i, 11 + i, 14 + i, accent);
            box(20 - i, 10 + i, 23 - i, 14 + i, accent);
        }
        box(14, 16, 17, 20, accent);
    }
    int start = edge ? 34 : 29;
    char detail[24];
    if (panel->down)
        snprintf(detail, sizeof detail, "DOWN");
    else
        snprintf(detail, sizeof detail, "%u m", panel->range);
    if (panel->rear) {
        text(start, 0, start + 46, h - 3, "REAR", CODE, MUTE);
        start += 48;
    }
    if (!panel->small)
        text(start, 0, w - 68, h - 3, panel->callsign, BODY, ICE);
    code(w - 68, 0, w - 8, h - 3, detail, accent);
    box(0, h - 3, w, h, FAINT);
    if (panel->capacity && !panel->down) {
        unsigned n = panel->ap < panel->capacity ? panel->ap : panel->capacity;
        box(0, h - 3, (int)((uint64_t)n * w / panel->capacity), h,
            n <= panel->capacity / 4 ? GOLD : accent);
    }
}

static void telemetry(const WingPanel *panel, int w, int h) {
    COLORREF point = panel->down ? GOLD : ICE;
    int y = 35;
    box(0, 0, w, h, RGB(25, 30, 39));
    box(0, 0, w, 1, FAINT);
    box(0, h - 1, w, h, FAINT);
    if (panel->casualty) {
        box(0, 0, 2, h, GOLD);
        text(11, 0, w - 80, h, panel->head, CODE, GOLD);
        code(w - 80, 0, w - 10, h, panel->foot, MUTE);
        return;
    }
    if (!panel->capacity && !panel->connected && !*panel->callsign
        && !strcmp(panel->summary, "CO-OP") && !panel->warning) {
        text(15, 0, 124, h, "CO-OP", BODY, ICE);
        code(125, 0, w - 14, h, panel->hint, MUTE);
        return;
    }
    if (panel->bearing)
        arrow(20, 18, panel->angle, panel->altitude, point);
    text(panel->bearing ? 49 : 14, 0, w - 145, 35, panel->summary, LEAD, point);
    code(w - 145, 0, w - 14, 35, panel->capacity ? panel->head : panel->foot, MUTE);
    if (panel->capacity) {
        unsigned ap = panel->ap <= panel->capacity ? panel->ap : panel->capacity;
        COLORREF hp = panel->down || ap <= panel->capacity / 4 ? GOLD : ICE;
        char left[64], right[64];
        snprintf(left, sizeof(left), "AP %05u   ACS %u", ap, panel->impact);
        snprintf(right, sizeof(right), "%s", panel->compass);
        box(14, 34, w - 14, 37, FAINT);
        box(14, 34, 14 + (int)(ap * (uint64_t)(w - 28) / panel->capacity), 37, hp);
        text(14, 37, w - 175, 27, left, CODE, hp);
        code(w - 172, 37, w - 14, 27, right, MUTE);
        y = 65;
    }
    if (*panel->hint) {
        box(14, y, w - 14, y + 1, FAINT);
        letters(14, y + 6, w - 14, h - 4, panel->hint, BODY, panel->warning ? GOLD : ICE,
                DT_WORDBREAK);
    }
}

/* Keep the mission name independent from the two readiness columns.
   In particular, do not describe a highlighted row as a vote. */
static void selection(const WingPanel *panel, int w, int h) {
    const StoryOffer *o = &panel->offer;
    bool browsing = o->stage == CARD_LIST;
    const char *phase = browsing ? (o->cancelable ? "MISSION SELECTED" : "HIGHLIGHTED")
                        : o->stage == CARD_PROPOSED ? "MISSION SELECTED"
                        : o->stage == CARD_LAUNCH   ? "DEPLOYMENT"
                                                    : "MISSION ACCEPTED";
    /* The garage uses tone and line weight, not a colored status for
       every role. The right-hand instruction names the exact command
       in the panel. The system key opens F2; it does not cancel. */
    const COLORREF ground = RGB(24, 26, 29), band = RGB(44, 47, 50), rule = RGB(94, 98, 102),
                   paper = RGB(238, 239, 239), muted = RGB(184, 187, 190);
    box(0, 0, w, h, ground);
    box(0, 0, w, 26, band);
    box(0, 0, w, 1, rule);
    box(0, h - 1, w, h, rule);
    text(15, 1, 88, 25, o->replay ? "REPLAY" : "STORY", SMALL, muted);
    box(82, 7, 83, 20, rule);
    text(95, 1, w - 210, 25, phase, SMALL, paper);
    if (o->cancelable) {
        int split = w - 155;
        int left = split - (panel->pad ? 72 : 36);
        box(left, 5, split - 7, 22, paper);
        letters(left, 4, split - 7, 23, panel->pad ? "Hold R3" : "F2", SMALL, ground,
                DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        text(split, 1, w - 9, 25,
             o->stage <= CARD_PROPOSED ? "> Cancel selection" : "> Cancel sortie", SMALL, paper);
    }
    text(15, 26, w - 15, 31, o->name, strlen(o->name) > 37 ? OPTIONS : HEAD, paper);
    int line = 58;
    if (!browsing) {
        box(15, 57, w - 15, 58, rule);
        box(w / 2, 64, w / 2 + 1, 81, rule);
        for (unsigned p = 0; p < 2; p++) {
            int x = p ? w / 2 + 15 : 15, edge = p ? w - 15 : w / 2 - 15;
            bool ready = p ? o->partner_ready : o->ready;
            box(x, 68, x + 9, 77, ready ? paper : muted);
            if (!ready)
                box(x + 1, 69, x + 8, 76, ground);
            text(x + 18, 58, edge - 110, 29, p ? (panel->host ? "PARTNER" : "HOST") : "YOU", SMALL,
                 muted);
            letters(edge - 114, 58, edge, 87, p ? o->peer : o->mine, SMALL, ready ? paper : muted,
                    DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        }
        line = 87;
    }
    box(15, line, w - 15, line + 1, rule);
    letters(15, line + 7, w - 15, h - 4, panel->hint, BODY, paper, DT_WORDBREAK);
}

static void command_list(const WingPanel *panel, int w, int h) {
    box(0, 0, w, h, BG);
    /* Quiet rule, selection plate and the same restrained palette as
       the offline menu. No splash, logo, unnecessary badging or frame. */
    for (int x = 0; x < w; x += 7) {
        int tone = (w - x) * 31 / w;
        box(x, 0, x + 7, 44, RGB(28 + tone, 33 + tone, 44 + tone));
    }
    text(21, 0, w - 185, 44, panel->head, HEAD, ICE);
    code(w - 185, 1, w - 21, 21, TANDEM_LABEL, MUTE);
    code(w - 206, 21, w - 21, 21, panel->connected ? "2P  " TANDEM_BUILD : "1P  " TANDEM_BUILD,
         MUTE);
    box(0, 44, w, 45, FAINT);
    text(22, 45, panel->pages ? 426 : w - 20, 40, panel->summary, BODY, MUTE);
    if (panel->pages) {
        for (int i = 0; i < 2; i++) {
            int x = i ? 490 : 438;
            box(x, 48, x + 47, 82, CARD);
            letters(x, 48, x + 47, 82, i ? ">" : "<", OPTIONS, ICE,
                    DT_VCENTER | DT_CENTER | DT_SINGLELINE);
        }
    }
    for (unsigned i = 0; i < panel->rows; i++) {
        int y = UI_FIRST + (int)i * UI_ROW;
        bool off = !!(panel->disabled & (1u << i)), active = i == panel->selected && !off;
        COLORREF ink = active ? DARK : off ? DIM : ICE, sub = active ? RGB(50, 57, 72) : MUTE;
        box(UI_LEFT, y, w - UI_LEFT, y + UI_ITEM, active ? ACTIVE : CARD);
        if (i == panel->selected) {
            box(15, y, 17, y + 37, active ? ICE : MUTE);
            box(12, y, 17, y + 1, ICE);
            box(12, y + 36, 17, y + 37, ICE);
        }
        int left = 35;
        int brk = *panel->detail[i] ? w - 207 : w - 33;
        text(left, y, brk, 37, panel->label[i], OPTIONS, ink);
        code(w - 206, y, w - 34, 37, panel->detail[i], sub);
    }
    int y = 93 + 42 * (int)panel->rows;
    letters(22, y, w - 21, h - 40, panel->hint, BODY, panel->warning ? GOLD : ICE, DT_WORDBREAK);
    box(21, h - 36, w - 21, h - 35, FAINT);
    text(22, h - 35, w - 18, 34, panel->foot, SMALL, MUTE);
    if (panel->pointer) {
        /* Only for a hidden game cursor. Draw an outlined arrow on the
           panel, never move or unhide the operating-system pointer. */
        POINT p[] = {{0, 0}, {0, 18}, {5, 13}, {9, 21}, {12, 19}, {8, 11}, {15, 11}};
        for (unsigned j = 0; j < sizeof p / sizeof *p; j++) {
            p[j].x = px(panel->mx + (int)p[j].x);
            p[j].y = px(panel->my + (int)p[j].y);
        }
        HGDIOBJ pen = SelectObject(art.dc, GetStockObject(BLACK_PEN));
        HGDIOBJ brush = SelectObject(art.dc, GetStockObject(WHITE_BRUSH));
        Polygon(art.dc, p, 7);
        SelectObject(art.dc, brush);
        SelectObject(art.dc, pen);
    }
}

bool paint_panel(const WingPanel *panel, unsigned width, unsigned height, UiRaster *out) {
    if (!panel || !panel->revision || width < 512 || height < 320 || panel->rows > CO_ROWS
        || panel->hidden)
        return false;
    bool prompt = panel->compact && !panel->capacity && !panel->connected && !*panel->callsign
                  && !strcmp(panel->summary, "CO-OP") && !panel->warning;
    int w = panel->compact ? (prompt ? 298 : *panel->hint ? 454 : 402) : UI_W;
    int h = panel->compact ? 35 + (!prompt && *panel->hint ? 64 : 0) + (panel->capacity ? 30 : 0)
                           : ui_height(panel->rows);
    if (panel->compact && panel->casualty) {
        w = 228;
        h = 27;
    }
    if (panel->compact && panel->offer.stage) {
        w = 532;
        h = panel->offer.stage == CARD_LIST ? 113 : 142;
    }
    if (panel->compact && panel->mark) {
        w = (panel->small ? 102 : 202) + (panel->rear ? 48 : 0);
        h = 31;
    }
    double s =
        fmin(1.62, fmin((width - 40.) / w, fmin((height - 40.) / h, fmax(.83, height / 1050.))));
    int rw = (int)lround(w * s), rh = (int)lround(h * s);
    if (rw > UI_LIMIT_X || rh > UI_LIMIT_Y)
        return false;
    if (art.w != (unsigned)rw || art.h != (unsigned)rh || !art.bits) {
        if (!prepare(rw, rh, s))
            return false;
    }
    if (art.stamp != panel->revision) {
        if (panel->compact && panel->mark)
            nameplate(panel, w, h);
        else if (panel->compact && panel->offer.stage)
            selection(panel, w, h);
        else if (panel->compact)
            telemetry(panel, w, h);
        else
            command_list(panel, w, h);
        GdiFlush();
        art.stamp = panel->revision;
    }
    *out = (UiRaster){art.w, art.h, art.stamp, art.bits};
    return true;
}
