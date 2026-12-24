#ifndef TANDEM_HANGAR_H
#define TANDEM_HANGAR_H
#include "campaign/presentation/layers.h"

/* A layer can still be in the tree behind Assembly, a result, or a
   confirmation dialog. Conversely, interactive 01_GarageTopMenu has
   resource index FFFF. Manager slot 40 is active in Pause, not proof
   of a garage. Require an input-eligible XML owner from the same stock
   update AND the corresponding named layer. Never issue navigation. */
enum {
    HANGAR_NAMED = 1,
    HANGAR_SUB = 2,
    HANGAR_MAIN = 4,
    HANGAR_LOADED = 8,
    HANGAR_LIVE = 16,
    HANGAR_CLEAR = 32,
    HANGAR_STABLE = 64,
    HANGAR_INPUT = 128
};

/* Two clocks: a frame may substantiate a request only during FRESH.
   An ordinary hitch can preserve the run of observations, but cannot
   generate a request, an echo, a vote, or any new positive evidence. */
enum { HANGAR_FRESH_MS = 240, HANGAR_RUN_MS = 850 };

enum HangarPhase { HANGAR_ABSENT, HANGAR_PRESENT, HANGAR_BETWEEN };

static void hangar_revoke(void) {
    HangarReader *h = &control.hangar;
    atomic_store(&h->opened, 0);
    atomic_store(&h->first, 0);
    atomic_store(&h->last, 0);
    atomic_store(&h->samples, 0);
    atomic_fetch_and(&h->source, ~(unsigned)(HANGAR_STABLE | HANGAR_INPUT));
}

static void hangar_clear(void) {
    HangarReader *h = &control.hangar;
    atomic_store(&h->lease, 0);
    hangar_revoke();
    atomic_store(&h->source, 0);
    atomic_store(&h->checked, 0);
    atomic_store(&h->uncovered, 0);
    atomic_store(&h->controller, 0);
}

static unsigned hangar_visible(TandemRead read, uintptr_t image, uintptr_t manager,
                               uintptr_t root) {
    uint8_t top, garage, enabled, reset, menu[99];
    uint32_t pending;
    if (!story_ptr(read, image, STORY_DIALOG, manager) || !story_ptr(read, manager, 0x18, root)
        || !story_ptr(read, root, 8, manager) || !GET(manager, 0x30, menu)
        || !GET(manager, 0x11, enabled) || !GET(manager, 0xd0, pending) || !GET(root, 0x140, reset)
        || !control_local(read, image))
        return 0;
    top = menu[0x40];
    garage = menu[0x4c];
    unsigned source = 0;
    if ((top & 1) && (top & 7) != 7)
        source |= HANGAR_MAIN;
    if ((garage & 1) && (garage & 7) != 7)
        source |= HANGAR_LOADED;
    if (enabled && !pending && !reset)
        source |= HANGAR_LIVE;
    if (reading_layer(read, manager, "01_GarageTopMenu"))
        source |= HANGAR_NAMED;
    if (reading_layer(read, manager, "01_GarageSubMenu"))
        source |= HANGAR_SUB;
    /* No title, loading, briefing, retry, modal help, message box,
       result, clip or presentation transition over a dormant garage. */
    if (!((menu[0] | menu[5] | menu[14] | menu[0x40] | menu[0x46] | menu[0x48] | menu[0x49]
           | menu[0x53] | menu[0x56] | menu[0x61] | menu[0x62])
          & 1)
        && !reading_layer(read, manager, "02_MissionResult")
        && !reading_layer(read, manager, "02_NpcArenaResult")
        && !reading_layer(read, manager, "02_ArchiveDialog")
        && story_ptr(read, image, STORY_DIALOG, manager) && story_ptr(read, manager, 0x18, root))
        source |= HANGAR_CLEAR;
    return source;
}

static void hangar_sample(TandemRead read, uintptr_t image, uintptr_t manager, uintptr_t root,
                          uint64_t now) {
    HangarReader *h = &control.hangar;
    uint64_t end = atomic_load(&h->lease), last = atomic_load(&h->checked);
    unsigned owner = atomic_exchange(&h->controller, 0);
    if (!end)
        return;
    if (now >= end) {
        hangar_revoke();
        atomic_store(&h->uncovered, 0);
        return;
    }
    bool single = owner == HANGAR_NAMED || owner == HANGAR_SUB;
    /* Revoke on the first covered frame. Don't stitch short, unrelated
       visits across a prompt into the 260 ms stabilization window. */
    if (!single)
        hangar_revoke();
    if (last && now >= last && now - last < 85)
        return;
    atomic_store(&h->checked, now);
    unsigned src = hangar_visible(read, image, manager, root);
    /* No result layer, transition, or modal over the rebased garage.
       Unlike opened, this scalar does NOT imply the menu takes input. */
    atomic_store(&h->uncovered,
                 (src & (HANGAR_LIVE | HANGAR_CLEAR | HANGAR_MAIN)) == (HANGAR_LIVE | HANGAR_CLEAR)
                     ? now
                     : 0);
    if (single && (src & owner))
        src |= HANGAR_INPUT;
    bool present =
        (src & HANGAR_INPUT) && !(src & HANGAR_MAIN) && (src & HANGAR_LIVE) && (src & HANGAR_CLEAR);
    uint64_t when = atomic_load(&h->first), prior = atomic_load(&h->last);
    unsigned samples = atomic_load(&h->samples);
    if (!present || !prior || now < prior || now - prior >= HANGAR_RUN_MS) {
        when = present ? now : 0;
        samples = 0;
    }
    if (present && samples < 3)
        samples++;
    bool stable = present && samples >= 3 && when && now >= when && now - when >= 260;
    if (now >= atomic_load(&h->lease))
        return;
    atomic_store(&h->samples, samples);
    atomic_store(&h->source, src | (stable ? HANGAR_STABLE : 0));
    atomic_store(&h->first, when);
    atomic_store(&h->last, present ? now : 0);
    atomic_store(&h->opened, stable ? now : 0);
}

static enum HangarPhase hangar_phase(void) {
    uint64_t t = atomic_load(&control.hangar.opened), now = callback_now();
    if (!t || now < t || now - t >= HANGAR_RUN_MS || now >= atomic_load(&control.hangar.lease))
        return HANGAR_ABSENT;
    return now - t < HANGAR_FRESH_MS ? HANGAR_PRESENT : HANGAR_BETWEEN;
}

static bool hangar_ready(void) {
    return hangar_phase() == HANGAR_PRESENT;
}

static bool hangar_uncovered(void) {
    uint64_t seen = atomic_load(&control.hangar.uncovered), now = callback_now();
    return seen && now >= seen && now - seen < HANGAR_FRESH_MS
           && now < atomic_load(&control.hangar.lease);
}
#endif
