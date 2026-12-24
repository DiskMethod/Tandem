#ifndef TANDEM_UI_FOCUS_H
#define TANDEM_UI_FOCUS_H
#include "runtime/dispatch.h"
#include "runtime/local_data.h"
/* CSPadStep::Update, not a Windows key, mouse or message hook. The game's
   own non-foreground branch requests neutral input with one byte. Its
   normal update consumes this request and resets it every frame. */
typedef void (*PadStep)(uintptr_t, uintptr_t);

enum {
    PAD_STEP = 0x4f2f380,
    PAD_UPDATE = 0x1707510,
    PAD_DEVICE = 0x4fe6ae0,
    PAD_WINDOW = 0x4f34778,
    PAD_TABLE = 0x4f2f370,
    PAD_TYPE = 0x3b4d798
};

static struct {
    uintptr_t image;
    TandemRead read;
    PadStep update;
    volatile LONG frames, misses, dx, dy;
    POINT after;
    bool following, installed;
} pad_focus;

static bool focus_identity(TandemRead read, uintptr_t image, uintptr_t step, HWND window,
                           uintptr_t *device) {
    uintptr_t type, table, owner, handle, input, again, session, keys;
    uint32_t active, phase;
    uint8_t flags[2];
    if (!window || !GET(step, 0, type) || type != image + PAD_TYPE || !GET(step, 0x10, table)
        || table != image + PAD_TABLE || !GET(image, PAD_WINDOW, owner) || !GET(owner, 8, handle)
        || handle != (uintptr_t)window || !GET(image, AC6_SESSION_RVA, session)
        || !GET(session, 8, active) || active || !GET(session, 0x10, phase) || phase
        || !GET(image, PAD_DEVICE, input) || !GET(input, 0x20, keys) || !valid(keys)
        || !GET(input, 0x158, flags) || flags[0] > 1 || flags[1] > 1
        || !GET(image, PAD_DEVICE, again) || again != input)
        return false;
    *device = input;
    return true;
}

static bool focus_request(uintptr_t step, HWND window) {
    uintptr_t d;
    if (!focus_identity(pad_focus.read, pad_focus.image, step, window, &d))
        return false;
    uint8_t *at = (uint8_t *)(d + 0x158);
    if (!campaign_local_data((uintptr_t)at, 1) || GetForegroundWindow() != window
        || !cockpit_editing())
        return false;
    *(volatile uint8_t *)at = 1;
    return true;
}

static void panel_pad_step(uintptr_t step, uintptr_t context) {
    POINT before;
    bool track = false;
    if (context && step && cockpit_editing()) {
        if (focus_request(step, GetForegroundWindow())) {
            InterlockedIncrement(&pad_focus.frames);
            track = GetCursorPos(&before) != 0;
            if (track && pad_focus.following) {
                /* AC6 can recenter its hidden cursor during the original
                   update. Measure only motion *between* two updates. */
                int64_t dx = (int64_t)before.x - pad_focus.after.x;
                int64_t dy = (int64_t)before.y - pad_focus.after.y;
                if (dx >= -4096 && dx <= 4096 && dy >= -4096 && dy <= 4096) {
                    InterlockedExchangeAdd(&pad_focus.dx, (LONG)dx);
                    InterlockedExchangeAdd(&pad_focus.dy, (LONG)dy);
                }
            }
        } else
            InterlockedIncrement(&pad_focus.misses);
    }
    pad_focus.update(step, context);
    pad_focus.following = track && GetCursorPos(&pad_focus.after) != 0;
}

bool cockpit_install(uintptr_t image, TandemRead read) {
    static const struct {
        unsigned rva;
        uint64_t signature;
    } probes[] = {{0x1707510, 0x74894808245c8948ULL}, {0x1707627, 0x48010000015880c6ULL},
                  {0x3232c70, 0x56415620246c8948ULL}, {0x3232ca1, 0x880000015881b60fULL},
                  {0x3232cae, 0xf300000158b18840ULL}, {0x322e71a, 0x0f0000000159b880ULL},
                  {0x322e899, 0x0f0000000159b880ULL}, {0x322e999, 0x740000000159b880ULL},
                  {0x3251c50, 0x8b4820ec83485340ULL}, {0x1da0dc, 0x480152d42d058d48ULL},
                  {0x1da0e3, 0x4804d55296058948ULL}};

    if (pad_focus.installed)
        return true;
    for (unsigned i = 0; i < sizeof probes / sizeof *probes; i++) {
        uint64_t word;
        if (!GET(image, probes[i].rva, word) || word != probes[i].signature)
            return false;
    }
    uintptr_t rows[6];
    if (!GET(image, PAD_TABLE, rows) || rows[0] != image + 0x17071f0 || rows[1] != image + 0x3b4cfe0
        || rows[2] != image + PAD_UPDATE || rows[3] != image + 0x3b4d010
        || rows[4] != image + 0x17071d0 || rows[5] != image + 0x3b4d040)
        return false;
    pad_focus.update = (PadStep)(image + PAD_UPDATE);
    pad_focus.image = image;
    pad_focus.read = read;
    pad_focus.installed = campaign_slot(image, PAD_STEP, PAD_UPDATE, (void *)panel_pad_step, true);
    return pad_focus.installed;
}
#endif
