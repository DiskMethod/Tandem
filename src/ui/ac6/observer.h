#ifndef TANDEM_AC6_OBSERVER_H
#define TANDEM_AC6_OBSERVER_H
#include "ui/ac6/contact.h"
#include "ui/ac6/title.h"

/* The marker pool and the native HUD fade list are separate. AC6 can omit children, so look them up
 * by name rather than position. Do not change the camera, AP or mission state. */
enum {
    FE_ROOT = 0x4f0,
    FE_FADE = 0x22a70,
    FE_NAMES = 0x4cb8810,
    FE_VISIBLE = 0xc6a520,
    FE_VISIBILITY = 0xc6aab0,
    FE_PERSONAL = 17,
    FE_COUNT = 18
};

typedef struct {
    uint8_t (*visible)(uintptr_t);
    void (*display)(uintptr_t, uint8_t);
    bool (*following)(void);
} AcWatch;

static AcWatch watch_ops;

typedef struct {
    uintptr_t view, root, owner, rows, instance[FE_COUNT];
    unsigned count, personal, changed;
} AcFadeVisit;

/* Identity comparison only. All controls are reacquired under AC6's
   own UI lock; no prior pointer is ever a call target. */
static AcFadeVisit prior_fade, fade_names;
static uint64_t fade_retry;
static const unsigned fade_path[FE_COUNT] = {0x39aab58, 0x39aab60, 0x39aab68, 0x39aab80, 0x39aaba0,
                                             0x39aabc0, 0x39aabe0, 0x39aac00, 0x39aac18, 0x39aac30,
                                             0x39aac50, 0x39aac70, 0x39aac88, 0x39aaca8, 0x39aacb8,
                                             0x39aacc8, 0x39aacd8, 0x39aacf0};

static bool fade_schema(void) {
    for (unsigned i = 0; i < FE_COUNT; i++)
        if (!matches(game.base, FE_NAMES + 8 * i, game.base + fade_path[i]))
            return false;
    return true;
}

static bool fade_widget(uintptr_t part, uintptr_t *identity) {
    uintptr_t type;
    TandemRead read = game.read;
    return valid(part) && GET(part, 0, type)
           && (type == game.base + 0x39ab038 || type == game.base + 0x39ab060)
           && native_clip(part + 16, identity);
}

static bool fade_identify(AcFadeVisit *s) {
    const AcFadeVisit *old = &fade_names;
    if (s->view == old->view && s->owner == old->owner && s->root == old->root
        && s->rows == old->rows && s->count == old->count
        && !memcmp(s->instance, old->instance, sizeof s->instance)
        && (old->personal || game.clock() < fade_retry)) {
        s->personal = old->personal;
        return s->personal != 0;
    }
    /* Resolve the HUD roster on first use and when the root changes. Include boss gauges when
     * checking for overlap. */
    fade_names = *s;
    fade_retry = game.clock() + 500;
    unsigned matched = 0;
    for (unsigned name = 0; name < FE_COUNT; name++) {
        AcWidget handle = {0};
        uintptr_t id = 0, ref = (uintptr_t)&handle;
        AcWidget *w =
            widgets.child(s->view + FE_ROOT, &handle, (const char *)(game.base + fade_path[name]));
        bool ok = w == &handle && widgets.valid(ref) && native_clip(ref, &id);
        widgets.clear(ref + 0x28);
        widgets.done(ref);
        if (!ok)
            continue;
        for (unsigned i = 0; i < s->count; i++)
            if (s->instance[i] == id) {
                unsigned bit = 1u << i;
                if (matched & bit)
                    return false;
                matched |= bit;
                if (name < FE_PERSONAL)
                    s->personal |= bit;
            }
    }
    if (!s->personal || matched != (1u << s->count) - 1
        || !matches(s->view + FE_ROOT, 0x50, s->root))
        return false;
    fade_names = *s;
    return true;
}

static unsigned fade_visit(uintptr_t view, bool restore) {
    TandemRead read = game.read;
    AcFadeVisit seen = {.view = view};
    AcVector v;
    uintptr_t row[FE_COUNT];
    if (!matches(view, 0, game.base + HUD_VIEW) || !matches(view, 16, game.base + 0x39b1768)
        || !native_clip(view + FE_ROOT, &seen.root) || !GET(view, FE_FADE, seen.owner)
        || !GET(seen.owner, 0, v) || !valid(v.begin) || v.end < v.begin || v.limit < v.end
        || v.end - v.begin > sizeof row || (v.end - v.begin) % 8)
        return 0;
    unsigned n = (unsigned)((v.end - v.begin) / 8);
    if (!n || !field(read, v.begin, 0, row, n * sizeof *row))
        return 1 | (n << 1) | (29u << 6);
    seen.rows = v.begin;
    seen.count = n;
    if (restore
        && (seen.view != prior_fade.view || seen.root != prior_fade.root
            || seen.owner != prior_fade.owner || seen.rows != prior_fade.rows))
        return 0;
    for (unsigned i = 0; i < n; i++) {
        if (!fade_widget(row[i], seen.instance + i)) {
            if (restore)
                continue;
            return 1 | (n << 1) | ((i + 1) << 6);
        }
        for (unsigned j = 0; j < i; j++)
            if (seen.instance[j] == seen.instance[i])
                return 1 | (n << 1) | (31u << 6);
    }
    if (!restore && !fade_identify(&seen))
        return 1 | (n << 1) | (30u << 6);
    if (!matches(view, FE_FADE, seen.owner) || !matches(seen.owner, 8, v.begin)
        || !matches(seen.owner, 16, v.end))
        return 0;
    for (unsigned i = 0; i < n; i++) {
        unsigned bit = 1u << i;
        if (!seen.instance[i] || (!restore && !(seen.personal & bit))
            || (restore
                && (!(prior_fade.changed & bit) || prior_fade.instance[i] != seen.instance[i])))
            continue;
        uintptr_t item = row[i] + 16;
        if (!matches(v.begin, 8 * i, row[i]) || !matches(item, 0x50, seen.instance[i]))
            continue;
        /* Only visibility, never an animation/command, text, health
           value, targeting state or an entry in AC6's live list. */
        uint8_t visible = watch_ops.visible(item);
        if (visible == !restore) {
            watch_ops.display(item, restore);
            seen.changed |= bit;
        }
    }
    if (!restore)
        prior_fade = seen;
    return 1 | (n << 1);
}

#include "ui/ac6/sights.h"

static void watch_surface(uintptr_t view, bool restore) {
    if (!watch_ops.following)
        return;
    if (restore) {
        if (!prior_fade.changed && !sight_points.prior.changed && !sight_missiles.prior.changed
            && !sight_automatic.prior.changed)
            return;
    } else if (!watch_ops.following()) {
        fade_names = (AcFadeVisit){0};
        if (sight_points.names.view || sight_missiles.names.view || sight_automatic.names.view)
            sight_points = sight_missiles = sight_automatic = (AcSightCache){0};
        atomic_store(&ac_meter.watching, 0);
        return;
    }
    uintptr_t lock = local_game() ? hud_ops.tree() : 0;
    unsigned observation = 0;
    if (valid(lock)) {
        hud_ops.enter(lock + 16, UINT32_MAX);
        observation = fade_visit(view, restore);
        sight_visit(view, restore, &sight_points, SIGHT_POOL, SIGHT_FORMAT);
        sight_visit(view, restore, &sight_missiles, MULTI_POOL, MULTI_FORMAT);
        sight_visit(view, restore, &sight_automatic, AUTO_BODY, AUTO_NAME);
        hud_ops.leave(lock + 16);
    }
    if (restore) {
        prior_fade = (AcFadeVisit){0};
        sight_points.prior = sight_missiles.prior = sight_automatic.prior = (AcSights){0};
    } else
        atomic_store(&ac_meter.watching, observation);
}
#endif
