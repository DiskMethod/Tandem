/* Input for the in-game command list. AC6's own input step neutralizes
   one frame at a time. No desktop window or background keyboard hook. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include "ui/menu.h"
#include "ui/squad.h"
#include "ui/library/name.h"
#include "pilot/camera/spectator.h"
#include "ui/pointer.h"
#include "ui/focus.h"

static struct {
    CoMenu menu;
    unsigned prior;
    uint64_t marked, notice_until, press, refresh;
    bool long_press, using_pad, awake;
    uint64_t repeat_until, closing, opened, release_limit;
    unsigned repeating;
    UiPointer mouse;
    MenuChoice choices[CO_ROWS];
    char note[160];
    WingPanel panel;
} ui;

static SquadUi squad;

void cockpit_native(unsigned available) {
    squad.features = available;
}

static SRWLOCK screen = SRWLOCK_INIT;
static UiPlane shown;
static volatile LONG64 capture;
typedef DWORD(WINAPI *GetPad)(DWORD, XINPUT_STATE *);

static bool down(unsigned v) {
    return (GetAsyncKeyState((int)v) & 0x8000) != 0;
}

static bool foreground(void) {
    HWND w = GetForegroundWindow();
    DWORD p = 0;
    return w && GetWindowThreadProcessId(w, &p) && p == GetCurrentProcessId() && !wing_overlay();
}

static unsigned controller(uint64_t now) {
    static GetPad get_pad;
    static uint64_t retry;
    if (!get_pad && now >= retry) {
        retry = now + 4000;
        const wchar_t *sources[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
        for (unsigned i = 0; i < 3; i++) {
            HMODULE h = GetModuleHandleW(sources[i]);
            if (!h)
                continue;
            FARPROC f = GetProcAddress(h, "XInputGetState");
            if (f) {
                memcpy(&get_pad, &f, sizeof(f));
                break;
            }
        }
    }
    unsigned keys = 0;
    XINPUT_STATE x;
    if (!get_pad || get_pad(0, &x) != ERROR_SUCCESS) {
        ui.long_press = false;
        ui.press = 0;
        return 0;
    }
    const XINPUT_GAMEPAD p = x.Gamepad;
    bool right = !!(p.wButtons & XINPUT_GAMEPAD_RIGHT_THUMB);
    bool left = !!(p.wButtons & XINPUT_GAMEPAD_LEFT_THUMB);
    if (right) {
        if (!ui.press)
            ui.press = now;
        if (!ui.long_press && now - ui.press >= 560) {
            keys |= NAV_OPEN;
            ui.long_press = true;
        }
    } else {
        if (ui.press && !ui.long_press && ui.menu.page)
            keys |= NAV_ACCEPT;
        ui.press = 0;
        ui.long_press = false;
        if (left && ui.menu.page)
            keys |= NAV_BACK;
    }
    if (ui.menu.page) {
        if (p.sThumbRY > 21000 || p.wButtons & XINPUT_GAMEPAD_DPAD_UP)
            keys |= NAV_UP;
        if (p.sThumbRY < -21000 || p.wButtons & XINPUT_GAMEPAD_DPAD_DOWN)
            keys |= NAV_DOWN;
        if (p.sThumbRX > 23500 || p.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT)
            keys |= NAV_NEXT;
        if (p.sThumbRX < -23500 || p.wButtons & XINPUT_GAMEPAD_DPAD_LEFT)
            keys |= NAV_PREV;
        if (p.wButtons & XINPUT_GAMEPAD_A)
            keys |= NAV_ACCEPT;
        if (p.wButtons & XINPUT_GAMEPAD_B)
            keys |= NAV_BACK;
    }
    return keys;
}

static unsigned mouse_input(const UiPlane *r, bool nav) {
    HWND w = GetForegroundWindow();
    POINT at;
    RECT area;
    CURSORINFO cursor = {.cbSize = sizeof cursor};
    int dx = (int)InterlockedExchange(&pad_focus.dx, 0);
    int dy = (int)InterlockedExchange(&pad_focus.dy, 0);
    if (!w || !GetCursorPos(&at) || !ScreenToClient(w, &at) || !GetClientRect(w, &area)
        || area.right < 1 || area.bottom < 1) {
        ui.mouse = (UiPointer){0};
        return 0;
    }
    bool relative =
        GetCursorInfo(&cursor) && !(cursor.flags & CURSOR_SHOWING) && pad_focus.installed;
    unsigned out = ui_pointer(&ui.mouse, &ui.menu, &ui.panel, r, area.right, area.bottom, at.x,
                              at.y, relative, dx, dy, down(VK_LBUTTON), nav);
    if (!nav && (out || ui.mouse.moved))
        ui.using_pad = false;
    return out;
}

static unsigned intent(uint64_t now, const UiPlane *r, bool visible) {
    if (!foreground()) {
        ui.prior = ~0u;
        ui.press = 0;
        ui.long_press = false;
        ui.awake = false;
        ui.mouse = (UiPointer){0};
        ui.repeating = 0;
        return 0;
    }
    unsigned keys = (down(VK_F2) || down(VK_HOME)) ? NAV_OPEN : 0;
    if (down(VK_F9))
        keys |= NAV_MARK;
    if (ui.menu.page) {
        if (down(VK_BACK) || down(VK_ESCAPE) || down(VK_RBUTTON))
            keys |= NAV_BACK;
        if (down(VK_PRIOR) || down(VK_LEFT))
            keys |= NAV_PREV;
        if (down(VK_NEXT) || down(VK_RIGHT))
            keys |= NAV_NEXT;
        if (down(VK_UP))
            keys |= NAV_UP;
        if (down(VK_DOWN))
            keys |= NAV_DOWN;
        if (down(VK_RETURN))
            keys |= NAV_ACCEPT;
        for (unsigned j = 0; j < CO_ROWS; j++)
            if (down('1' + j))
                keys |= NAV_FIRST << j;
    }
    if (keys & ~ui.prior)
        ui.using_pad = false;
    unsigned gamepad = controller(now);
    if (gamepad & ~ui.prior)
        ui.using_pad = true;
    keys |= gamepad;
    unsigned edge = keys & ~ui.prior;
    ui.prior = keys;
    if (!ui.awake) {
        ui.awake = true;
        return 0;
    }
    unsigned dir = keys & (NAV_UP | NAV_DOWN);
    if (dir != ui.repeating) {
        ui.repeating = dir;
        ui.repeat_until = now + 360;
    } else if ((dir == NAV_UP || dir == NAV_DOWN) && now >= ui.repeat_until) {
        edge |= dir;
        ui.repeat_until = now + 105;
    }
    if (ui.menu.page && visible)
        edge |= mouse_input(r, edge != 0);
    else {
        ui.mouse = (UiPointer){.held = down(VK_LBUTTON), .pressed = UI_MISS};
        InterlockedExchange(&pad_focus.dx, 0);
        InterlockedExchange(&pad_focus.dy, 0);
    }
    return edge;
}

void cockpit_note(const char *s, unsigned ms) {
    if (!s || !*s || !ms)
        return;
    snprintf(ui.note, sizeof(ui.note), "%s", s);
    ui.notice_until = GetTickCount64() + ms;
    ui.refresh = 0;
}

bool cockpit_friends(void) {
    return menu_friends(&ui.menu) || menu_friends(&squad.menu) || ui.menu.page == WING_DIRECTORY
           || squad.menu.page == WING_DIRECTORY;
}

bool cockpit_editing(void) {
    uint64_t until = (uint64_t)InterlockedCompareExchange64(&capture, 0, 0);
    return until && GetTickCount64() < until;
}

bool cockpit_copy(WingPanel *out) {
    if (!TryAcquireSRWLockShared(&screen))
        return false;
    *out = ui.panel;
    ReleaseSRWLockShared(&screen);
    if (!out->revision || out->hidden)
        return false;
    /* Coordinates can change at display rate without rebuilding a font
       cache, advancing a menu generation or re-uploading identical art. */
    if (!out->mark)
        return true;
    ContactMark mark;
    if (camera_marker(&mark) != out->mark)
        return false;
    if (out->mark == MARK_VISIBLE) {
        out->u = mark.u;
        out->v = mark.v;
    } else
        out->edge_angle = mark.angle;
    return true;
}

void cockpit_presented(const WingPanel *panel, unsigned surface_w, unsigned surface_h, unsigned x,
                       unsigned y, unsigned w, unsigned h) {
    if (!TryAcquireSRWLockExclusive(&screen))
        return;
    shown = (UiPlane){panel->layout,   panel->revision, surface_w, surface_h, x, y, w, h,
                      GetTickCount64()};
    ReleaseSRWLockExclusive(&screen);
}

static void publish(WingPanel *panel) {
    if (panel->compact && panel->mark) {
        /* Continuous pose, ACS, latency and compass changes don't alter
           a nameplate. In particular, moving the rear arrow a pixel
           doesn't allocate another GPU upload. */
        panel->bearing = false;
        panel->altitude = 0;
        panel->impact = 0;
        panel->latency = 0;
        panel->edge_angle = 0;
        if (panel->mark == MARK_VISIBLE)
            panel->angle = 0;
        memset(panel->compass, 0, sizeof panel->compass);
    }
    panel->revision = ui.panel.revision;
    panel->layout = ui.panel.layout;
    if (!panel->layout || panel->page != ui.panel.page || panel->rows != ui.panel.rows
        || panel->disabled != ui.panel.disabled || panel->pages != ui.panel.pages
        || panel->wait_ticket != ui.panel.wait_ticket || panel->skip_ticket != ui.panel.skip_ticket
        || panel->local_epoch != ui.panel.local_epoch || panel->peer_epoch != ui.panel.peer_epoch
        || !story_same_decision(&panel->decision, &ui.panel.decision)
        || !story_same_decision(&panel->checkpoint, &ui.panel.checkpoint)
        || panel->offer.ticket != ui.panel.offer.ticket
        || panel->offer.mission != ui.panel.offer.mission
        || panel->offer.stage != ui.panel.offer.stage
        || panel->offer.replay != ui.panel.offer.replay
        || panel->offer.cancelable != ui.panel.offer.cancelable
        || memcmp(panel->points, ui.panel.points, sizeof(panel->points))
        || memcmp(ui.choices, ui.menu.choice, sizeof(ui.choices))
        || memcmp(panel->label, ui.panel.label, sizeof panel->label)) {
        if (!++panel->layout)
            panel->layout = 1;
        memcpy(ui.choices, ui.menu.choice, sizeof ui.choices);
        ui.mouse.visible = false;
        panel->pointer = false;
    }
    if (!memcmp(panel, &ui.panel, sizeof(*panel)))
        return;
    if (!++panel->revision)
        panel->revision = 1;
    AcquireSRWLockExclusive(&screen);
    ui.panel = *panel;
    ReleaseSRWLockExclusive(&screen);
}

/* Read text only in the active campaign draft. AC6 still owns the
   ordinary Confirm, Back, mouse and controller actions. */
static bool type_campaign(bool blocked, uint64_t wall) {
    CampaignUi *p = &squad.campaigns;
    if (blocked || !squad.owner || squad.screen != AC_TITLE || p->page != LIB_DRAFT
        || squad.owner != squad.feedback.owner || !ts_fresh(wall, squad.feedback.menu_at, 450)
        || !foreground() || down(VK_CONTROL) || down(VK_MENU) || down(VK_LWIN) || down(VK_RWIN)) {
        p->keys = (CampaignKeys){0};
        return false;
    }
    uint64_t mask = 0;
    for (unsigned i = 0; campaign_keys[i]; i++) {
        unsigned k = (unsigned char)campaign_keys[i];
        if (k == '-' ? down(VK_OEM_MINUS) || down(VK_SUBTRACT)
                     : down(k) || (k >= '0' && k <= '9' && down(VK_NUMPAD0 + k - '0')))
            mask |= UINT64_C(1) << i;
    }
    campaign_name_input(p, mask, wall);
    /* A letter bound to navigation, Space or Backspace must only edit
       text. A deliberate confirm or cancel still wins on the same tick. */
    p->keys.typing =
        mask && !down(VK_RETURN) && !down(VK_ESCAPE) && !down(VK_LBUTTON) && !down(VK_RBUTTON);
    return p->keys.typing;
}

unsigned cockpit_tick(WingLink *link, const Campaign *campaign, const char *story,
                      const char *status) {
    unsigned before = ui.menu.page;
    uint64_t wall = GetTickCount64();
    menu_sessions(&ui.menu, link, campaign);
    AcquireSRWLockShared(&screen);
    UiPlane plane = shown;
    ReleaseSRWLockShared(&screen);
    bool shown_now = ui.panel.revision && !ui.panel.hidden && ui.panel.page == ui.menu.page
                     && plane.layout == ui.panel.layout && wall >= plane.at
                     && wall - plane.at < 350;
    unsigned k = intent(campaign->now, &plane, shown_now);
    bool mark = (k & NAV_MARK) != 0;
    if (!shown_now)
        k &= NAV_OPEN | NAV_BACK;
    unsigned response = menu_input(&ui.menu, link, campaign, &ui.panel, k);
    if (response == CAMPAIGN_MARK || (mark && !response)) {
        if (ui.marked && campaign->now - ui.marked < 350)
            response = 0;
        else {
            ui.marked = campaign->now;
            response = CAMPAIGN_MARK;
        }
    }
    if (before != ui.menu.page && campaign->report) {
        campaign->report("panel.page", before, ui.menu.page, ui.using_pad);
        if (!ui.menu.page)
            campaign->report("panel.capture", InterlockedCompareExchange(&pad_focus.frames, 0, 0),
                             InterlockedCompareExchange(&pad_focus.misses, 0, 0),
                             pad_focus.installed);
    }
    if (before && !ui.menu.page) {
        ui.closing = wall + 120;
        ui.release_limit = wall + 1500;
    }
    if (before != ui.menu.page && ui.menu.page)
        ui.opened = wall;
    if (!ui.menu.page && ui.awake && wall < ui.release_limit) {
        if (down(VK_RETURN) || down(VK_LBUTTON) || down(VK_RBUTTON) || down(VK_ESCAPE))
            ui.closing = wall + 85;
        else
            ui.release_limit = 0;
    }
    /* A confirming key or click must not also select a native menu item.
       Invisible/lost overlays expire rather than capturing indefinitely. */
    bool block = ui.awake && !wing_overlay()
                 && ((ui.menu.page && (shown_now || wall - ui.opened < 235)) || wall < ui.closing);
    bool typing = squad.features && type_campaign(block || before || ui.menu.page, wall);
    InterlockedExchange64(&capture, block || typing ? (LONG64)(wall + 225) : 0);
    const char *notice = ui.notice_until > wall ? ui.note : NULL;
    if (squad.features) {
        /* F9 is diagnostic, not a focus change. It must not drop a
           live badge for a frame or eject the pilot from CO-OP. */
        unsigned action =
            squad_tick(&squad, &ui.menu, link, campaign, wall, story, status, notice,
                       block || before || ui.menu.page || (response && response != CAMPAIGN_MARK));
        if (action && (!response || response == CAMPAIGN_MARK))
            response = action;
    }
    if (!k && !ui.mouse.moved && before == ui.menu.page && ui.refresh
        && campaign->now - ui.refresh < (ui.menu.page ? 70u : 42u))
        return response;
    ui.refresh = campaign->now;
    WingPanel panel;
    /* Only the fallback consumes this translation. In particular a
       receipt must never re-enter the native channel as untyped text. */
    const char *attention = squad_warning(campaign);
    if (attention)
        notice = attention;
    menu_draw(&ui.menu, link, campaign, story, status, notice, ui.using_pad, &panel);
    if (panel.page && ui.mouse.visible && !ui.using_pad && panel.page == before) {
        panel.pointer = true;
        panel.mx = ui.mouse.x;
        panel.my = ui.mouse.y;
    }
    if ((squad.features && !squad_compact(&squad, &panel, wall))
        || (link->library.enabled && link->library.title && !panel.page))
        panel.hidden = true;
    publish(&panel);
    return response;
}
