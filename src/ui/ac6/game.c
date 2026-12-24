#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "runtime/dispatch.h"
#include "runtime/local_data.h"
#include "ui/ac6/list.h"
#include "ui/ac6/toast.h"
#include "ui/ac6/title.h"
#include "ui/ac6/contact.h"
#include "ui/ac6/observer.h"
#include "ui/ac6/anchors.h"
#include "ui/ac6/profile_anchors.h"

static void command_frame(uintptr_t v, float dt, uintptr_t input) {
    list_tick(v, MENU_VIEW);
    ((AcTick)(game.base + MENU_PAINT))(v, dt, input);
}

static void xml_frame(uintptr_t v, float dt, uintptr_t input) {
    list_tick(v, XML_VIEW);
    ((AcTick)(game.base + XML_PAINT))(v, dt, input);
}

static void on_confirm(uintptr_t v) {
    if (!gesture(v, false))
        ((void (*)(uintptr_t))(game.base + MENU_CONFIRM))(v);
}

static uint8_t can_back(uintptr_t v) {
    return child_back(v) ? 1 : ((uint8_t (*)(uintptr_t))(game.base + MENU_ALLOW_BACK))(v);
}

static void on_cancel(uintptr_t v) {
    if (!gesture(v, true))
        ((void (*)(uintptr_t))(game.base + MENU_CANCEL))(v);
}

static uint8_t close_pause(uintptr_t predicate, uintptr_t input) {
    uint8_t dismiss =
        ((uint8_t (*)(uintptr_t, uintptr_t))(game.base + PAUSE_CLOSE))(predicate, input);
    return pause_duplicate(predicate) ? 0 : dismiss;
}

static void on_pop(uintptr_t v, uintptr_t stack) {
    dispose_list(v);
    ((void (*)(uintptr_t, uintptr_t))(game.base + MENU_POP))(v, stack);
}

static uintptr_t deleting(uintptr_t v, unsigned flags) {
    dispose_list(v);
    return ((uintptr_t (*)(uintptr_t, unsigned))(game.base + MENU_DISPOSE))(v, flags);
}

static uintptr_t xml_deleting(uintptr_t v, unsigned flags) {
    dispose_list(v);
    return ((uintptr_t (*)(uintptr_t, unsigned))(game.base + XML_DISPOSE))(v, flags);
}

static void on_title(uintptr_t v, float dt, uintptr_t input) {
    if (routed_slot && routed_slot != AC_FOYER && !mounts[AC_TITLE].view
        && (atomic_load(&features) & AC_PROFILES)) {
        AcFrame frame;
        if (ac_frame(&frame) && frame.departed && !frame.profile.ticket
            && game.clock() < frame.until && profile_foyer(v, frame.departed))
            atomic_fetch_add(&ac_meter.foyers, 1);
    }
    ((AcTick)(game.base + TITLE_TICK))(v, dt, input);
    title_after(v);
}

static void on_notice(uintptr_t v, float dt, uintptr_t input) {
    toast_tick(v, dt, input, (AcTick)(game.base + TOAST_STEP));
}

static void on_hud(uintptr_t v, float dt, uintptr_t input) {
    /* Return exactly what was visible before the prior presentation.
       The stock update always sees its own controls, including any
       native hide that would otherwise go unnoticed on a covered HUD. */
    watch_surface(v, true);
    ((AcTick)(game.base + HUD_TICK))(v, dt, input);
    watch_surface(v, false);
    contact_after(v, dt);
}

typedef struct {
    uint32_t slot, method;
    void *callback;
} Binding;

static const Binding lists[] = {
    {0x3918388, PAUSE_CLOSE, (void *)close_pause},  {0x3905d00, MENU_DISPOSE, (void *)deleting},
    {0x39206b0, XML_DISPOSE, (void *)xml_deleting}, {0x3905d18, MENU_POP, (void *)on_pop},
    {0x39206c8, MENU_POP, (void *)on_pop},          {0x3905dc8, MENU_CANCEL, (void *)on_cancel},
    {0x3920778, MENU_CANCEL, (void *)on_cancel},    {0x3905dd0, MENU_ALLOW_BACK, (void *)can_back},
    {0x3920780, MENU_ALLOW_BACK, (void *)can_back}, {0x3905df8, MENU_CONFIRM, (void *)on_confirm},
    {0x39207a8, MENU_CONFIRM, (void *)on_confirm},  {0x3905d08, MENU_PAINT, (void *)command_frame},
    {0x39206b8, XML_PAINT, (void *)xml_frame}};
static const Binding titles[] = {{0x39f1818, TITLE_TICK, (void *)on_title}};
static const Binding notices[] = {{0x39c0b98, TOAST_STEP, (void *)on_notice}};
static const Binding contacts[] = {{0x39b16a8, HUD_TICK, (void *)on_hud}};

static bool anchor_match(const AcAnchor *a, size_t anchors) {
    for (size_t i = 0; i < anchors; i++) {
        uint64_t pair[2];
        if (!field(game.read, game.base, a[i].at, pair, sizeof pair) || pair[0] != a[i].lo
            || pair[1] != a[i].hi)
            return false;
    }
    return true;
}

static bool attach(const Binding *b, size_t count, const AcAnchor *a, size_t anchors) {
    if (!anchor_match(a, anchors))
        return false;
    for (size_t i = 0; i < count; i++)
        if (!matches(game.base, b[i].slot, game.base + b[i].method))
            return false;
    for (size_t i = 0; i < count; i++) {
        if (campaign_slot(game.base, b[i].slot, b[i].method, b[i].callback, true))
            continue;
        while (i) {
            --i;
            campaign_slot(game.base, b[i].slot, b[i].method, b[i].callback, false);
        }
        return false;
    }
    return true;
}

static uint64_t millis(void) {
    return GetTickCount64();
}

#define COUNT_OF(a) (sizeof(a) / sizeof *(a))

unsigned ac_install(uintptr_t image, TandemRead read) {
    if (!image || !read)
        return 0;
    if (game.base)
        return game.base == image ? atomic_load(&features) : 0;
    library_title = true;
    game = (AcRetail){.base = image,
                      .read = read,
                      .clock = millis,
                      .writable = campaign_local_data,
                      .init = (void *)(image + ROW_INIT),
                      .finish = (void *)(image + ROW_END),
                      .push = (void *)(image + ROW_PUSH),
                      .release = (void *)(image + LIST_END),
                      .bind = (void *)(image + LIST_SHOW),
                      .help = (void *)(image + LIST_HELP),
                      .reserve = (void *)(image + LIST_RESERVE),
                      .assign = (void *)(image + TEXT_ASSIGN)};
    widgets = (AcWidgets){.child = (void *)(image + UI_CHILD),
                          .valid = (void *)(image + UI_VALID),
                          .text = (void *)(image + UI_TEXT),
                          .clear = (void *)(image + UI_CLEAR),
                          .done = (void *)(image + UI_DONE),
                          .app = (void *)(image + TITLE_FORMAT),
                          .dispose = (void *)(image + CLEAR_PAIR)};
    hud_ops = (AcHud){.tree = (void *)(image + HUD_TREE),
                      .enter = (void *)(image + HUD_ENTER),
                      .leave = (void *)(image + HUD_LEAVE),
                      .show = (void *)(image + HUD_SHOW),
                      .hide = (void *)(image + HUD_HIDE),
                      .init = (void *)(image + HUD_TEXT_INIT),
                      .attributes = (void *)(image + HUD_ICON_INIT),
                      .icon = (void *)(image + HUD_ICON_SET),
                      .frames = (void *)(image + HUD_FRAMES),
                      .step = (void *)(image + HUD_STEP),
                      .project = camera_marker};
    unsigned ok = 0;
    if (anchor_match(profiles_abi, COUNT_OF(profiles_abi))
        && matches(image + AC_STOCK_CONTINUE, 0x10, image + 0x10c3540)
        && matches(image + AC_STOCK_NEW, 0x10, image + 0x10c37b0)) {
        profile_api = (AcProfileApi){.assign = (void *)(image + AC_STRING_SET),
                                     .create = (void *)(image + AC_FILE_CREATE),
                                     .clear_directory = (void *)(image + AC_CLEAR_DIRECTORY),
                                     .clear_summary = (void *)(image + AC_CLEAR_SUMMARY),
                                     .created = (void *)(image + AC_FILE_POLL),
                                     .load = (void *)(image + AC_DIRECTORY_SUBMIT),
                                     .directory = (void *)(image + AC_DIRECTORY_POLL),
                                     .dispatch = (void *)(image + AC_RUN_COMMAND)};
        ok |= AC_PROFILES;
    }
    sight_ready = anchor_match(sights_abi, COUNT_OF(sights_abi));
    if (anchor_match(watch_abi, COUNT_OF(watch_abi)) && anchor_match(title_abi, COUNT_OF(title_abi))
        && fade_schema())
        watch_ops = (AcWatch){(void *)(image + FE_VISIBLE), (void *)(image + FE_VISIBILITY),
                              camera_presented};
    if (attach(lists, COUNT_OF(lists), list_abi, COUNT_OF(list_abi)))
        ok |= AC_LISTS;
    if (attach(notices, COUNT_OF(notices), toast_abi, COUNT_OF(toast_abi)))
        ok |= AC_TOAST;
    if (attach(titles, COUNT_OF(titles), title_abi, COUNT_OF(title_abi)))
        ok |= AC_VERSION;
    if (attach(contacts, COUNT_OF(contacts), contact_abi, COUNT_OF(contact_abi)))
        ok |= AC_CONTACT;
    atomic_store(&features, ok);
    return ok;
}
