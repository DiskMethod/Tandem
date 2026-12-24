#ifndef TANDEM_AC6_TITLE_H
#define TANDEM_AC6_TITLE_H
#include "ui/ac6/retail.h"
#include "ui/version.h"

/* The title's Info clip owns three native fields. Keep OnlineMode
   and RegulationVersion entirely under AC6's control. Use its freshly
   formatted AppVersion as the suffix, never an assumed game version.
   Resolved widget references live only for the current UI callback. */
enum {
    TITLE_VIEW = 0x39f1808,
    TITLE_TICK = 0x10bfeb0,
    TITLE_MODEL = 0x4f0,
    TITLE_INFO = 0x698,
    TITLE_APP = 0x39eef60,
    TITLE_FORMAT = 0xddddb0,
    UI_CHILD = 0xc928e0,
    UI_VALID = 0xc6a500,
    UI_TEXT = 0xc8cba0,
    UI_CLEAR = 0x160f3d0,
    UI_DONE = 0xc6a370,
    CLEAR_PAIR = 0xc82fd0
};

typedef struct {
    _Alignas(8) uint8_t bytes[0x60];
} AcWidget;

typedef struct {
    uint64_t id;
    AcText value, second;
} AcPair;

typedef struct {
    AcWidget *(*child)(uintptr_t, AcWidget *, const char *, ...);
    uint8_t (*valid)(uintptr_t);
    void (*text)(uintptr_t, const uint16_t *);
    void (*clear)(uintptr_t);
    void (*done)(uintptr_t);
    AcText *(*app)(uintptr_t, AcText *);
    void (*dispose)(AcPair *);
} AcWidgets;

static AcWidgets widgets;

static bool version_text(const AcText *app, uint16_t line[80]) {
    const uint16_t *text = app->literal;
    if (!text)
        text = app->wide.capacity > 7 ? app->wide.contents.data : app->wide.contents.small;
    if (!text)
        return false;
    uint16_t stock[48];
    size_t n = 0;
    while (n < 48) {
        if (!field(game.read, (uintptr_t)text, n * 2, &stock[n], sizeof stock[n]))
            return false;
        if (!stock[n])
            break;
        if (stock[n] < 32)
            return false;
        n++;
    }
    if (!n || n >= 48)
        return false;
    ac_text(line, 80, TANDEM_LABEL);
    size_t pos = width(line, 80);
    if (pos + 3 + n >= 80)
        return false;
    line[pos++] = ' ';
    line[pos++] = ' ';
    line[pos++] = ' ';
    memcpy(line + pos, stock, (n + 1) * sizeof(uint16_t));
    return true;
}

static bool stamp_title(uintptr_t view) {
    TandemRead read = game.read;
    uintptr_t info = view + TITLE_INFO, model;
    if (!matches(view, 0, game.base + TITLE_VIEW) || !GET(view, TITLE_MODEL, model) || !valid(model)
        || !matches(info, 0, game.base + 0x38e6d40) || !widgets.valid(info))
        return false;
    AcWidget ref = {0};
    AcWidget *target = widgets.child(info, &ref, (const char *)(game.base + TITLE_APP));
    bool ok = false;
    if (target == &ref && widgets.valid((uintptr_t)&ref)) {
        AcPair label = {0};
        uint16_t line[80];
        AcText *out = widgets.app(model, &label.value);
        if (out == &label.value && version_text(out, line)) {
            widgets.text((uintptr_t)&ref + 8, line);
            ok = true;
        }
        widgets.dispose(&label);
    }
    widgets.clear((uintptr_t)&ref + 0x28);
    widgets.done((uintptr_t)&ref);
    return ok;
}

static void title_after(uintptr_t view) {
    static uintptr_t owner;
    static uint64_t refresh;
    static unsigned last;
    unsigned opened = atomic_load(&ac_meter.mounted[AC_TITLE]);
    uint64_t now = game.clock();
    if (!opened || !mounts[AC_TITLE].view || !(atomic_load(&features) & AC_VERSION))
        return;
    if (owner == view && last == opened && now < refresh)
        return;
    owner = view;
    last = opened;
    /* A stock action or language reload can rebuild the Info clip.
       Derive from the model again, not from previously changed text. */
    bool ok = local_game() && stamp_title(view);
    if (ok)
        atomic_fetch_or(&ac_meter.seen, 128);
    refresh = now + (ok ? 2500 : 500);
}
#endif
