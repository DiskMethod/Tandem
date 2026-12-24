#ifndef TANDEM_NATIVE_CONTACT_H
#define TANDEM_NATIVE_CONTACT_H
#include "ui/ac6/retail.h"
#include "pilot/camera/spectator.h"
#include <math.h>

/* AC6's generic HUD marker pool. After the original update, borrow just
   one free display control. Keep it while valid, even if a higher slot
   becomes available. Never allocate a model or change the active list. */
enum {
    HUD_VIEW = 0x39b1698,
    HUD_TICK = 0xfe45a0,
    HUD_CONTROLS = 0x22a68,
    HUD_MOVIE = 0x38e6d40,
    HUD_POOL = 0x34d8,
    HUD_COUNT = 0x37e0,
    HUD_LIMIT = 32,
    HUD_LAST = HUD_POOL + 31 * 0x18,
    HUD_TREE = 0x15edd30,
    HUD_ENTER = 0x293cf80,
    HUD_LEAVE = 0x293cff0,
    HUD_SHOW = 0xc73680,
    HUD_HIDE = 0xc734c0,
    HUD_TEXT_INIT = 0x42d4a0,
    HUD_ICON_INIT = 0xc7be70,
    HUD_ICON_SET = 0xc6ddc0,
    HUD_FRAMES = 0x1611280,
    HUD_STEP = 0xfcf0a0,
    HUD_ICON_GROUP = 0x4fc44d0,
    HUD_ALLY = 103
};

typedef struct {
    int32_t frame, rect[4];
    uint32_t group;
    uint64_t reserved, metadata[6];
    int32_t id;
} AcIcon;

typedef struct {
    float x, y, radians;
} AcPointer;

typedef struct {
    uint8_t pad[0x30];
    AcText label;
    uint8_t gap[0x18];
    const AcPointer *position;
    const float *scale;
    const int32_t *distance;
} AcMarkerInput;

_Static_assert(offsetof(AcIcon, metadata) == 0x20 && offsetof(AcIcon, id) == 0x50
                   && offsetof(AcMarkerInput, position) == 0x88
                   && offsetof(AcMarkerInput, distance) == 0x98,
               "Game marker inputs");

typedef struct {
    uintptr_t (*tree)(void);
    uintptr_t (*enter)(uintptr_t, unsigned);
    uintptr_t (*leave)(uintptr_t);
    void (*show)(uintptr_t);
    void (*hide)(uintptr_t);
    void (*init)(AcText *);
    void (*attributes)(uint64_t *, uintptr_t);
    void (*icon)(uintptr_t, const AcIcon *);
    unsigned (*frames)(uintptr_t);
    void (*step)(uintptr_t, const AcMarkerInput *, float);
    unsigned (*project)(ContactMark *);
} AcHud;

static AcHud hud_ops;

/* Native controls use the 1920x1080 reference stage, not output pixels.
   An angle of one turn is the game's explicit "no arrow" sentinel.
   Use the final camera transform for each UI tick. In particular, the
   bearing must keep changing as the pilot rotates with the body still. */
static bool position_marker(AcPointer *p, const ContactMark *m, unsigned kind) {
    if (kind == MARK_VISIBLE) {
        if (!(m->u >= 0 && m->u <= 1 && m->v >= 0 && m->v <= 1))
            return false;
        float x = m->u * 1920.f, y = m->v * 1080.f - 28.f;
        if (x < 135.f)
            x = 135.f;
        if (x > 1785.f)
            x = 1785.f;
        if (y < 75.f)
            y = 75.f;
        if (y > 1005.f)
            y = 1005.f;
        if (x > 480 && x < 1440 && y < 186)
            y = 186;
        if ((x < 610 || x > 1310) && y > 817)
            y = 817;
        if (x > 785 && x < 1135 && y > 461 && y < 614)
            y = 461;
        *p = (AcPointer){x, y, 0x1.921fb6p+2f};
        return true;
    }
    if (kind != MARK_OFFSCREEN || m->angle < -180 || m->angle > 180)
        return false;
    float a = (float)m->angle * .017453292519943295f;
    float dx = sinf(a), dy = -cosf(a);
    float t = 1.f / fmaxf(fabsf(dx) / 789.f, fabsf(dy) / (dy < 0 ? 324.f : 234.f));
    *p = (AcPointer){960.f + dx * t, 540.f + dy * t, a};
    return true;
}

typedef struct {
    uintptr_t clip, model;
    uint64_t closing;
} AcHudSlot;

_Static_assert(sizeof(AcHudSlot) == 0x18, "generic marker slot");
_Static_assert(HUD_POOL + HUD_LIMIT * sizeof(AcHudSlot) <= HUD_COUNT, "HUD pool bounds");

static struct {
    AcAlly label;
    uint64_t context, edge_since;
    /* Values for identity comparison ONLY. Never dereference across ticks. */
    uintptr_t owner, clip, movie;
    bool edge, waiting;
} tracker;

static bool native_clip(uintptr_t w, uintptr_t *identity) {
    TandemRead read = game.read;

    struct {
        uintptr_t service;
        uint32_t kind, pad;
        uintptr_t instance;
    } info;

    if (!matches(w, 0, game.base + HUD_MOVIE) || !GET(w, 0x40, info) || (info.kind & 0x8f) != 10
        || !valid(info.service) || !valid(info.instance))
        return false;
    if (identity)
        *identity = info.instance;
    return true;
}

static bool ready_marker(uintptr_t m) {
    static const unsigned pieces[] = {0x10, 0x110, 0x1a8, 0x2c0, 0x3d8, 0x4a0};
    for (size_t i = 0; i < sizeof pieces / sizeof *pieces; i++)
        if (!native_clip(m + pieces[i], NULL))
            return false;
    return matches(m, 8, game.base + 0x38e0e10) && matches(m, 0x3d0, game.base + 0x38e0208)
           && hud_ops.frames(m + 0x3d8 + 0x28) == 104;
}

static void forget_marker(void) {
    if (tracker.owner)
        atomic_store(&ac_meter.contact_slot, 0);
    tracker.owner = tracker.clip = tracker.movie = 0;
    tracker.edge_since = 0;
    tracker.edge = false;
}

static bool unused_marker(const AcHudSlot *slot) {
    return valid(slot->clip) && !slot->model && !(slot->closing & 255);
}

/* An aliased control may actually be somebody else's mission marker.
   Don't even probe its icon, much less show or hide it. */
static bool unique_marker(const AcHudSlot *slots, unsigned index) {
    for (unsigned j = 0; j < HUD_LIMIT; j++)
        if (j != index && slots[j].clip == slots[index].clip)
            return false;
    return true;
}

static bool marker_owned_by_game(uintptr_t view, uintptr_t controls, unsigned index, uintptr_t clip,
                                 uintptr_t movie) {
    TandemRead read = game.read;
    AcHudSlot latest;
    uintptr_t live;
    uint64_t n;
    return !matches(view, HUD_CONTROLS, controls) || !GET(controls, HUD_COUNT, n) || n != HUD_LIMIT
           || !GET(controls, HUD_POOL + index * sizeof latest, latest) || latest.clip != clip
           || !unused_marker(&latest) || !native_clip(clip + 0x78, &live) || movie != live;
}

static void marker_frame(uintptr_t view, uint64_t now, unsigned kind, bool rear,
                         const AcPointer *location, float dt) {
    TandemRead read = game.read;
    uintptr_t controls, movie = 0;
    uint64_t n;
    AcHudSlot slots[HUD_LIMIT];
    if (!matches(view, 0, game.base + HUD_VIEW) || !GET(view, HUD_CONTROLS, controls)
        || !GET(controls, HUD_COUNT, n) || n != HUD_LIMIT || !GET(controls, HUD_POOL, slots)) {
        forget_marker();
        return;
    }
    unsigned index = HUD_LIMIT;
    if (tracker.owner == view) {
        for (unsigned i = 0; i < HUD_LIMIT; i++) {
            if (slots[i].clip != tracker.clip)
                continue;
            if (unused_marker(slots + i) && unique_marker(slots, i)
                && native_clip(slots[i].clip + 0x78, &movie) && movie == tracker.movie)
                index = i;
            break;
        }
    }
    /* When AC6 reclaims our slot, relinquish it without touching the
       game's new owner. Reacquire elsewhere on this very same UI tick. */
    if (index == HUD_LIMIT) {
        forget_marker();
        if (!kind) {
            tracker.waiting = false;
            return;
        }
        bool occupied = false;
        for (unsigned i = HUD_LIMIT; i--;) {
            if (!unused_marker(slots + i)) {
                if (slots[i].model || (slots[i].closing & 255))
                    occupied = true;
                continue;
            }
            uintptr_t clip = slots[i].clip;
            if (!unique_marker(slots, i) || !native_clip(clip + 0x78, &movie)
                || !ready_marker(clip))
                continue;
            index = i;
            break;
        }
        if (index == HUD_LIMIT) {
            if (occupied && !tracker.waiting)
                atomic_fetch_add(&ac_meter.occupied, 1);
            tracker.waiting = occupied;
            return;
        }
    }
    tracker.waiting = false;
    const uintptr_t m = slots[index].clip;
    if (marker_owned_by_game(view, controls, index, m, movie)) {
        forget_marker();
        return;
    }
    if (!kind) {
        hud_ops.hide(m + 8);
        forget_marker();
        return;
    }
    if (!tracker.owner) {
        AcIcon graphic = {.frame = HUD_ALLY, .id = -1};
        if (!GET(game.base, HUD_ICON_GROUP, graphic.group))
            return;
        hud_ops.attributes(graphic.metadata, 0);
        if (marker_owned_by_game(view, controls, index, m, movie))
            return;
        hud_ops.icon(m + 0x3d0, &graphic);
        hud_ops.show(m + 8);
        tracker.owner = view;
        tracker.clip = m;
        tracker.movie = movie;
        atomic_fetch_add(&ac_meter.contacts, 1);
    }
    bool edge = kind == MARK_OFFSCREEN;
    if (edge && !tracker.edge) {
        tracker.edge_since = now;
        atomic_fetch_add(&ac_meter.directions, 1);
    }
    tracker.edge = edge;
    const AcAlly *a = &tracker.label;
    bool small =
        edge && a->shorten && now >= tracker.edge_since && now - tracker.edge_since >= 2000;
    static const uint16_t empty[] = {0}, back[] = {'R', 'E', 'A', 'R', 0};
    const uint16_t *caption = small ? (rear ? back : empty) : (rear ? a->behind : a->name);
    size_t len = width(caption, AC_LABEL);
    /* Copy the text and presentation fields during the call. Never retain the stack span or change
     * the target model. */
    float scale = 1.f;
    int32_t distance[2] = {0, (int32_t)a->meters};
    AcMarkerInput in = {.position = location, .scale = &scale, .distance = distance};
    hud_ops.init(&in.label);
    if (len) {
        in.label.literal = NULL;
        in.label.wide.contents.data = caption;
        in.label.wide.length = len;
        in.label.wide.capacity = AC_LABEL - 1;
    }
    hud_ops.step(m, &in, dt);
    atomic_store(&ac_meter.contact_slot, index + 1);
    atomic_store(&ac_meter.contact_at, now);
}

static void contact_after(uintptr_t view, float dt) {
    if (!(atomic_load(&features) & AC_CONTACT))
        return;
    uint64_t now = game.clock(), previous = tracker.context;
    /* A concurrent publish can be skipped, never extend the old lease. */
    (void)ac_contact_sample(&tracker.label, &tracker.context);
    if (previous != tracker.context) {
        tracker.edge_since = 0;
        tracker.edge = false;
    }
    bool want = tracker.label.until > now && tracker.label.meters <= 250000 && tracker.label.name[0]
                && !tracker.label.name[AC_LABEL - 1] && !tracker.label.behind[AC_LABEL - 1];
    if (!want && !tracker.owner)
        return;
    ContactMark mark = {0};
    AcPointer p = {0};
    unsigned kind = want ? hud_ops.project(&mark) : MARK_ABSENT;
    if (!position_marker(&p, &mark, kind))
        kind = MARK_ABSENT;
    if (!kind && !tracker.owner)
        return;
    if (!local_game()) {
        forget_marker();
        return;
    }
    uintptr_t lock = hud_ops.tree();
    if (!valid(lock))
        return;
    hud_ops.enter(lock + 0x10, UINT32_MAX);
    marker_frame(view, now, kind, kind == MARK_OFFSCREEN && mark.rear, &p, dt);
    hud_ops.leave(lock + 0x10);
}
#endif
