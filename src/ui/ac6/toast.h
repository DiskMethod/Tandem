#ifndef TANDEM_AC6_TOAST_H
#define TANDEM_AC6_TOAST_H
#include "ui/ac6/retail.h"

/* 01_SystemToast. Bind only the view's model for the duration of
   its real Update. The producer, its queue and its timers are unchanged.
   If a stock message is starting, visible or clearing it always wins. */
typedef struct {
    uintptr_t type;
    AcText text;
    const uint8_t *visible;
    unsigned char rest[0x50];
} AcToastModel;

_Static_assert(offsetof(AcToastModel, visible) == 0x48 && sizeof(AcToastModel) == 0xa0,
               "1.9 system message layout");
typedef void (*AcTick)(uintptr_t, float, uintptr_t);

static struct {
    bool held, yield;
    uint64_t cooldown;
    _Atomic(uint64_t) prompt, first, sampled;
    uint16_t last[AC_LINE];
} toast;

static bool empty_stock(const AcToastModel *m) {
    TandemRead read = game.read;
    uint8_t visible;
    uint16_t unit;
    if (!GET((uintptr_t)m->visible, 0, visible) || visible)
        return false;
    if (m->text.literal)
        return GET((uintptr_t)m->text.literal, 0, unit) && !unit;
    if (m->text.wide.length || m->text.wide.capacity < 7)
        return false;
    if (m->text.wide.capacity == 7)
        return m->text.wide.contents.small[0] == 0;
    return GET((uintptr_t)m->text.wide.contents.data, 0, unit) && !unit;
}

static uint64_t supply_notice(uintptr_t view, float dt, uintptr_t input, AcTick original) {
    TandemRead read = game.read;
    uintptr_t manager, source;
    uint64_t now = game.clock();
    AcFrame frame;
    AcToastModel projection;
    if (!(atomic_load(&features) & AC_TOAST) || !matches(view, 0, game.base + TOAST_VIEW)
        || !GET(view, TOAST_MODEL, source) || !GET(game.base, MENU_MANAGER, manager)
        || !matches(manager, 0x6f8, source) || !GET(source, 0, projection)) {
        original(view, dt, input);
        return 0;
    }
    atomic_store(&ac_meter.toast_at, now);
    bool want = ac_frame(&frame) && !frame.suspended && now < frame.until && frame.notice[0];
    if (!empty_stock(&projection)) {
        if (want && !toast.yield)
            atomic_fetch_add(&ac_meter.yielded, 1);
        toast.yield = want;
        toast.held = false;
        toast.cooldown = now + 350;
        original(view, dt, input);
        return 0;
    }
    toast.yield = false;
    if (!want || now < toast.cooldown || !local_game()
        || !game.writable(view + TOAST_MODEL, sizeof source)
        || !matches(view, TOAST_MODEL, source)) {
        toast.held = false;
        original(view, dt, input);
        return 0;
    }
    size_t n = width(frame.notice, AC_LINE);
    if (!n || n == AC_LINE) {
        original(view, dt, input);
        return 0;
    }
    /* The game caches a copy of the text. Provide a bounded wide string valid only for the duration
     * of this call. */
    static const uint8_t yes = 1;
    projection.visible = &yes;
    projection.text.literal = NULL;
    projection.text.wide.contents.data = frame.notice;
    projection.text.wide.length = n;
    projection.text.wide.capacity = AC_LINE - 1;
    uintptr_t current = (uintptr_t)&projection;
    memcpy((void *)(view + TOAST_MODEL), &current, sizeof current);
    original(view, dt, input);
    memcpy((void *)(view + TOAST_MODEL), &source, sizeof source);
    /* The callback ran with this notice. A live resource, a stock
       message or a refresh of another notice cannot supply this ack. */
    if (frame.notice_key)
        atomic_store(&ac_meter.accepted_notice, frame.notice_key);
    if (!toast.held || memcmp(toast.last, frame.notice, sizeof toast.last)) {
        memcpy(toast.last, frame.notice, sizeof toast.last);
        atomic_fetch_add(&ac_meter.toasts, 1);
    }
    toast.held = true;
    return frame.notice_key ? frame.prompt : 0;
}

/* A queue receipt alone is insufficient for a decision. Forget the
   prompt on stock preemption, pause, expiry and changed presentation.
   A single late frame may never enable a rapid pair of presses. */
static void toast_tick(uintptr_t view, float dt, uintptr_t input, AcTick original) {
    uint64_t key = supply_notice(view, dt, input, original);
    if (!key) {
        atomic_store(&toast.prompt, 0);
        return;
    }
    uint64_t now = game.clock(), last = atomic_load(&toast.sampled);
    if (key != atomic_load(&toast.prompt) || now < last || now - last >= 800) {
        atomic_store(&toast.prompt, 0);
        atomic_store(&toast.first, now);
    }
    atomic_store(&toast.sampled, now);
    atomic_store(&toast.prompt, key);
}

bool ac_notice_current(uint64_t prompt) {
    if (!prompt || atomic_load(&toast.prompt) != prompt || !(atomic_load(&features) & AC_TOAST))
        return false;
    uint64_t now = game.clock(), start = atomic_load(&toast.first),
             last = atomic_load(&toast.sampled);
    return last >= start && last - start >= 400 && now >= last && now - last < 800
           && ac_prompt_active(prompt, now) && atomic_load(&toast.prompt) == prompt;
}
#endif
