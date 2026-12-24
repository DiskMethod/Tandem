#ifndef TANDEM_STORY_CONTROLS_H
#define TANDEM_STORY_CONTROLS_H
#include "campaign/presentation/layers.h"

/* Only the owning game update touches MenuOwner. The coordinator posts expiring permissions, never
 * addresses. A pairing hold uses a separate pause ticket. */
typedef struct {
    uintptr_t type, action;
    uint64_t generation;
} PauseTicket;

typedef struct {
    _Atomic(uint64_t) active, expires, ready, go, played, done, complete, abandon;
    _Atomic(uint64_t) observed, start_at, end_at, go_at, actual, leave_at, left_at, left;
    _Atomic(uintptr_t) owner;
} ReelBridge;

typedef struct {
    _Atomic(uint64_t) armed, reached, observed, release, due, actual, passed, abandon;
} CineExit;

typedef struct {
    _Atomic(uint64_t) armed, deadline, sample, sampled_at, hold, until;
    _Atomic(uint64_t) pause_ack, pause_checked, step_time;
    _Atomic(uintptr_t) world, pilot;
    _Atomic(uint32_t) calls, stopped, native, loans, bypassed;
} ReadingBox;

typedef struct {
    _Atomic(uint64_t) lease, opened, first, last, checked, uncovered;
    _Atomic(unsigned) source, controller, samples;
} HangarReader;

typedef struct {
    HangarReader hangar;
    ReadingBox pages;
    _Atomic(uint64_t) lease, pause, resume, opened, closed, failed;
    _Atomic(uint64_t) retire, retire_until, retired, request;
    _Atomic(uint64_t) screen, manual, probe, skip, skipped;
    _Atomic(uintptr_t) actor, wait_actor;
    _Atomic(uint64_t) wait, wait_until, waiting, wait_failed;
    _Atomic(uint64_t) cue_until, cue_pending, cue_release, cue_seen, cue_passed, cue_at, cue_actual,
        cue_loading;
    _Atomic(uint32_t) cue_scope;
    CineExit tail;
    ReelBridge reel;
    _Atomic(unsigned) activity, held, observations;
    _Atomic(uint64_t) menu_turn;
} ControlBridge;

typedef struct {
    PauseTicket ticket;
    uintptr_t root, clip, pending_root;
    uint64_t pending_generation, pending_at, reopen;
    uint64_t owned, manual, acquired, barrier;
    uint64_t plain_turn, plain_generation;
    uint32_t serial;
    bool armed, visible;
} MenuOwner;

static ControlBridge control;
static MenuOwner owned;
static _Atomic(StoryMenuHandler) extra_menu;

void story_menu_handler(StoryMenuHandler after) {
    atomic_store(&extra_menu, after);
}

static void reading_disarm(void) {
    atomic_store(&control.pages.armed, 0);
    atomic_store(&control.pages.hold, 0);
    atomic_store(&control.pages.sample, 0);
    atomic_store(&control.pages.sampled_at, 0);
    atomic_store(&control.pages.step_time, 0);
    atomic_store(&control.pages.pause_ack, 0);
    atomic_store(&control.pages.pause_checked, 0);
}

static void release_controls(void) {
    reading_disarm();
    atomic_store(&control.resume, 0);
    atomic_store(&control.pause, 0);
    atomic_store(&control.skip, 0);
    atomic_store(&control.lease, 0);
    atomic_store(&control.activity, 0);
    atomic_store(&control.actor, 0);
    atomic_store(&control.probe, 0);
}

#ifdef STORY_TEST
static bool pause_open(uintptr_t image, PauseTicket *ticket);
static void pause_release(uintptr_t image, PauseTicket *ticket);
static bool can_skip(uintptr_t image, uintptr_t mgr, uint32_t id);
static void do_skip(uintptr_t image, uintptr_t mgr, uint32_t id);
#else
static bool pause_open(uintptr_t image, PauseTicket *ticket) {
    /* AC6 chooses the appropriate pause menu for the active mode. */
    return ((PauseTicket * (*)(PauseTicket *))(image + 0xdc2550))(ticket) == ticket;
}

static void pause_release(uintptr_t image, PauseTicket *ticket) {
    /* Forward the action with its generation so both sides of the call can verify the owner. A
     * stack reset would lose this check. */
    ((void (*)(PauseTicket *))(image + 0xdc04f0))(ticket);
}

static bool can_skip(uintptr_t image, uintptr_t mgr, uint32_t id) {
    typedef uint8_t (*Query)(uintptr_t, const uint32_t *);
    return ((Query)(image + 0x11dcf70))(mgr, &id) && !((Query)(image + 0x11dd6d0))(mgr, &id);
}

static void do_skip(uintptr_t image, uintptr_t mgr, uint32_t id) {
    /* Use the owning menu's action and exact ID rather than a wildcard. Its return byte does not
     * indicate success. */
    ((void (*)(uintptr_t, const uint32_t *))(image + 0x11dd7b0))(mgr, &id);
}
#endif

static bool control_local(TandemRead read, uintptr_t image) {
    uintptr_t session, first, last;
    uint32_t active, phase;
    return GET(image, AC6_SESSION_RVA, session) && GET(session, 8, active) && !active
           && GET(session, 0x10, phase) && !phase && GET(session, 0x68, first)
           && GET(session, 0x70, last) && first == last;
}

static bool current_ticket(TandemRead read, uintptr_t image, uintptr_t root, const PauseTicket *t) {
    return t->type == image + 0x386e0c8 && valid(t->action) && t->generation
           && story_ptr(read, root, 0x68, t->action) && story_ptr(read, root, 0x70, t->generation);
}

static bool no_children(TandemRead read, uintptr_t root) {
    return story_ptr(read, root, 0x78, 0) && story_ptr(read, root, 0x138, 0)
           && story_ptr(read, root, 0x180, 0) && story_ptr(read, root, 0x1e8, 0);
}

static bool menu_empty(TandemRead read, uintptr_t manager, uintptr_t root) {
    uint32_t pending;
    uint8_t reset;
    return GET(manager, 0xd0, pending) && !pending && GET(root, 0x140, reset) && !reset
           && story_ptr(read, root, 0x68, 0) && no_children(read, root);
}

static bool can_pause_here(TandemRead read, uintptr_t image, uintptr_t actor) {
    uintptr_t list, mgr, movie;
    uint32_t flags;
    return valid(actor) && GET(image, AC6_CHARS_RVA, list) && story_ptr(read, list, 0xa5a0, actor)
           && GET(image, STORY_MOVIE, mgr) && GET(mgr, 8, movie)
           && (!movie || (GET(movie, 0x150, flags) && !(flags & 0x100001)));
}

/* A skip must still be available on the same local scene and appearance. A matching movie key alone
 * can refer to an earlier playback. */
static uint64_t movie_owner(TandemRead read, uintptr_t image, MenuOwner *o, uint64_t now) {
    uintptr_t manager, scene, head, node, item, flow, state, tmp;
    uint32_t flags, id;
    uint8_t inhibited;
    uint64_t size;
    if (!GET(image, STORY_MOVIE, manager) || !GET(manager, 8, scene) || !GET(scene, 0x150, flags)
        || (flags & 3) != 3 || (flags & 0x1000) || !GET(scene, 0xb8, size) || !size
        || !GET(scene, 0xb0, head) || !GET(head, 0, node) || !GET(node, 0x10, item)
        || !story_ptr(read, item, 0, image + 0x3a3d098) || !GET(item, 0xb8, id) || !id
        || id == UINT32_MAX || !GET(item, 0x130, inhibited) || inhibited
        || !GET(image, AC6_FLOW_RVA, flow) || !GET(flow, 0xe88, state) || !valid(state)
        || !GET(image, 0x4e224f8, tmp) || !valid(tmp) || !story_ptr(read, manager, 8, scene)
        || !story_ptr(read, head, 0, node) || !story_ptr(read, node, 0x10, item)
        || !can_skip(image, manager, id)) {
        o->clip = 0;
        return 0;
    }
    if (o->clip != item) {
        if (!++o->serial)
            ++o->serial;
        o->clip = item;
    }
    uint64_t token = ((uint64_t)o->serial << 32) | id;
    if (atomic_load(&control.skip) == token && atomic_load(&control.skipped) != token
        && now < atomic_load(&control.lease) && story_ptr(read, manager, 8, scene)
        && story_ptr(read, head, 0, node) && story_ptr(read, node, 0x10, item)) {
        atomic_store(&control.skipped, token);
        do_skip(image, manager, id);
    }
    return token;
}

/* 01_MainMenu also names the death screen. A SYSTEM command and the
   matching activity-specific quit action distinguish a real pause.
   A subordinate dialog/Assembly never qualifies as a pause owner. */
static unsigned pause_row(TandemRead read, uintptr_t image, unsigned activity, uintptr_t rows,
                          uintptr_t tail) {
    uint32_t caption = activity == STORY_CAMPAIGN ? 120003u : 0;
    if (!caption || tail <= rows || (tail - rows) % 0x308 || (tail - rows) / 0x308 > 16)
        return UINT32_MAX;
    unsigned index = UINT32_MAX;
    bool system = false;
    for (unsigned i = 0; i < (tail - rows) / 0x308; i++) {
        uint32_t id;
        uintptr_t row = rows + 0x308 * i;
        if (!story_ptr(read, row, 0, image + STORY_ITEM) || !GET(row, 0x10, id))
            continue;
        if (id == 120001u)
            system = true;
        if (id != caption)
            continue;
        if (index != UINT32_MAX)
            return UINT32_MAX;
        index = i;
    }
    return system ? index : UINT32_MAX;
}

static void pause_view(TandemRead read, uintptr_t image, uintptr_t rows, uintptr_t tail,
                       uint64_t now, bool plain) {
    unsigned activity = atomic_load(&control.activity);
    if (!activity)
        activity = atomic_load(&control.held);
    if (pause_row(read, image, activity, rows, tail) == UINT32_MAX)
        return;
    atomic_store(&control.screen, now);
    /* A CO-OP child proves the parent exists, not that the plain
       pause owns input. Never retain the list or an action callback. */
    owned.plain_turn = plain ? atomic_load(&control.menu_turn) : 0;
    owned.plain_generation = plain ? owned.ticket.generation : 0;
}

/* The Back action can persist across Pause, System and confirmation dialogs. Require a current
 * ticket and independent evidence of the top-level pause list. This is not an empty menu. */
static bool pause_uncovered(TandemRead read, uintptr_t image, uintptr_t manager, uintptr_t root,
                            const MenuOwner *o) {
    uintptr_t predicate;
    uint8_t enabled, reset, top, options, question;
    uint32_t pending;
    if (!o->ticket.action || o->root != root || !current_ticket(read, image, root, &o->ticket)
        || !story_ptr(read, root, 8, manager) || !story_ptr(read, manager, 0x18, root)
        || !GET(manager, 0xd0, pending) || pending || !GET(root, 0x140, reset) || reset
        || !GET(root, 0x180, predicate) || !GET(manager, 0x70, top) || !GET(manager, 0x4f, options)
        || (options & 7) == 7 || !GET(manager, 0x76, question) || (question & 1))
        return false;
    /* A pause acquired by the scheduler can have no predicate and
       never present a list. Never adopt a new ticket on this path. */
    if (!predicate)
        return no_children(read, root)
               && (!(top & 1)
                   || ((top & 7) == 7 && o->plain_turn
                       && o->plain_turn == atomic_load(&control.menu_turn)
                       && o->plain_generation == o->ticket.generation));
    return (top & 7) == 7 && o->plain_turn && o->plain_turn == atomic_load(&control.menu_turn)
           && o->plain_generation == o->ticket.generation && GET(manager, 0x11, enabled) && enabled
           && story_ptr(read, image, STORY_DIALOG, manager)
           && story_ptr(read, root, 0, image + 0x3918238) && story_ptr(read, root, 0x78, 0)
           && story_ptr(read, root, 0x138, 0) && story_ptr(read, root, 0x1e8, 0)
           && story_ptr(read, o->ticket.action, 0, image + 0x3b3a0d8)
           && story_ptr(read, predicate, 0, image + 0x3918378) && control_local(read, image)
           && reading_layer(read, manager, "01_MainMenu")
           && !reading_layer(read, manager, "01_010_MessageBox")
           && !reading_layer(read, manager, "02_SystemTop")
           && !reading_layer(read, manager, "02_OptionSetting")
           && story_ptr(read, root, 0x180, predicate)
           && current_ticket(read, image, root, &o->ticket);
}

static void release_ticket(MenuOwner *o) {
    if (o->owned)
        atomic_store(&control.closed, o->owned);
    o->ticket = (PauseTicket){0};
    o->owned = o->root = o->manual = o->acquired = o->barrier = 0;
    atomic_store(&control.waiting, 0);
    o->visible = false;
    atomic_store(&control.manual, 0);
    atomic_store(&control.opened, 0);
    atomic_store(&control.held, 0);
}

/* Faster pilot waits on the game's ordinary local pause. A lease never
   lets one machine dismiss a prompt, a manually opened pause, or an action
   owned by another world. A failed native open is not retried every tick. */
static bool manage_departure(TandemRead read, uintptr_t image, uintptr_t manager, uintptr_t root,
                             MenuOwner *o, uint64_t now) {
    uint64_t grant = atomic_load(&control.wait);
    bool active = grant && now < atomic_load(&control.wait_until) && control_local(read, image);
    if (active && !o->barrier && o->owned && o->root == root
        && current_ticket(read, image, root, &o->ticket) && !atomic_load(&control.pause)) {
        /* The shared Esc pause already exists. Adopt the exact lease
           rather than closing and reopening it through a live frame. */
        o->barrier = grant;
        atomic_store(&control.waiting, grant);
        atomic_store(&control.closed, o->owned);
        o->owned = 0;
        atomic_store(&control.opened, 0);
    }
    if (o->barrier) {
        if (o->root != root || !current_ticket(read, image, root, &o->ticket)) {
            if (o->barrier == grant) {
                atomic_store(&control.wait_failed, grant);
                o->reopen = now + 85;
            }
            release_ticket(o);
        } else if ((!active || o->barrier != grant) && !atomic_load(&control.request)
                   && pause_uncovered(read, image, manager, root, o)) {
            pause_release(image, &o->ticket);
            release_ticket(o);
        }
        return true;
    }
    if (o->ticket.action || !active)
        return false;
    if ((atomic_load(&control.wait_failed) == grant && now < o->reopen)
        || !can_pause_here(read, image, atomic_load(&control.wait_actor))
        || !menu_empty(read, manager, root) || grant != atomic_load(&control.wait))
        return true;
    PauseTicket t = {0};
    if (pause_open(image, &t) && current_ticket(read, image, root, &t)) {
        o->ticket = t;
        o->root = root;
        o->barrier = grant;
        o->acquired = now;
        atomic_store(&control.held, STORY_CAMPAIGN);
        atomic_store(&control.waiting, grant);
        atomic_store(&control.wait_failed, 0);
    } else {
        atomic_store(&control.wait_failed, grant);
        o->reopen = now + 700;
    }
    return true;
}

/* AC6 consumes Esc/Start before painting a menu row. Observe the request on entry and verify that
 * one new ticket appeared on the same root. A generic dialog is not a pause. */
static void before_menu(TandemRead read, uintptr_t image, uintptr_t manager, uintptr_t root,
                        MenuOwner *o, uint64_t now) {
    o->pending_root = 0;
    uint32_t pending;
    uint8_t reset;
    uint64_t generation;
    if (o->ticket.action || now >= atomic_load(&control.lease)
        || atomic_load(&control.activity) != STORY_CAMPAIGN || !GET(manager, 0xd0, pending)
        || pending != 7 || !GET(root, 0x140, reset) || reset || !story_ptr(read, root, 0x68, 0)
        || !GET(root, 0x70, generation) || !control_local(read, image)
        || !can_pause_here(read, image, atomic_load(&control.actor)))
        return;
    o->pending_root = root;
    o->pending_generation = generation + 1;
    o->pending_at = now;
    atomic_fetch_or(&control.observations, 1u);
}

static bool after_request(TandemRead read, uintptr_t manager, uintptr_t root, MenuOwner *o,
                          uint64_t now) {
    uintptr_t expected = o->pending_root;
    o->pending_root = 0;
    if (!expected)
        return false;
    uint32_t code;
    uint64_t generation;
    bool consumed = expected == root && now >= o->pending_at && now - o->pending_at <= 850
                    && GET(manager, 0xd0, code) && !code && GET(root, 0x70, generation)
                    && generation && generation == o->pending_generation;
    atomic_fetch_or(&control.observations, consumed ? 2u : 8u);
    return consumed;
}

static void manage_menu(TandemRead read, uintptr_t image, uintptr_t manager, uintptr_t root,
                        MenuOwner *o, uint64_t now) {
    bool native = after_request(read, manager, root, o, now);
    if (manage_departure(read, image, manager, root, o, now))
        return;
    bool active = now < atomic_load(&control.lease) && control_local(read, image);
    unsigned kind = atomic_load(&control.activity);
    uint64_t want = active ? atomic_load(&control.pause) : 0, seen = atomic_load(&control.screen);
    bool current = seen && now >= seen && now - seen < 130;
    if (o->ticket.action) {
        if (o->root != root || !current_ticket(read, image, root, &o->ticket)) {
            atomic_fetch_or(&control.observations, 32u);
            release_ticket(o); /* local Escape or a real transition */
            return;
        }
        if (current)
            o->visible = true;
        if (!o->owned && want && o->manual && want != atomic_load(&control.closed)) {
            o->owned = want;
            atomic_store(&control.opened, want);
        }
        /* Resume is a request to this exact owner, never a stack pop.
           The game thread can wait through System or a question while
           the other PC keeps its independent map-stop vote. */
        bool resume = want && want == o->owned && atomic_load(&control.resume) == want;
        if (o->owned && (want != o->owned || resume)) {
            /* A queued return reuses this pause directly. Resuming
               first would open a frame of combat for the other pilot. */
            if (atomic_load(&control.request) || !pause_uncovered(read, image, manager, root, o)
                || (o->visible && !current)
                || (resume
                    && (atomic_load(&control.resume) != want
                        || atomic_load(&control.pause) != want)))
                return;
            pause_release(image, &o->ticket);
            release_ticket(o);
        } else if (!active && !o->owned && !atomic_load(&control.request))
            release_ticket(o);
        return;
    }
    if (!active) {
        o->armed = false;
        o->clip = 0;
        return;
    }
    if (!kind || !can_pause_here(read, image, atomic_load(&control.actor))) {
        o->armed = false;
        atomic_store(&control.probe, movie_owner(read, image, o, now));
        return;
    }
    atomic_store(&control.probe, 0);
    o->clip = 0;
    if (!menu_empty(read, manager, root)) {
        /* Only adopt a native pause seen opening in this live room,
           never an arbitrary pre-existing dialog. */
        if (!native && (!current || !o->armed || !no_children(read, root)))
            return;
        PauseTicket t = {.type = image + 0x386e0c8};
        if (!GET(root, 0x68, t.action) || !GET(root, 0x70, t.generation)
            || (native && t.generation != o->pending_generation)
            || !current_ticket(read, image, root, &t))
            return;
        o->ticket = t;
        o->root = root;
        o->acquired = now;
        o->manual = now;
        o->armed = false;
        o->visible = current;
        atomic_fetch_or(&control.observations, native ? 4u : 16u);
        atomic_store(&control.held, kind);
        atomic_store(&control.manual, now);
        return;
    }
    o->armed = true;
    if (!want || want == atomic_load(&control.resume) || want == atomic_load(&control.closed)
        || want == atomic_load(&control.failed) || want != atomic_load(&control.pause))
        return;
    PauseTicket t = {0};
    if (pause_open(image, &t) && current_ticket(read, image, root, &t)) {
        o->ticket = t;
        o->root = root;
        o->owned = want;
        o->acquired = now;
        o->armed = o->visible = false;
        atomic_store(&control.held, kind);
        atomic_store(&control.opened, want);
    } else
        atomic_store(&control.failed, want);
}

static bool menu_owner(TandemRead read, uintptr_t image, uintptr_t task, uintptr_t *manager,
                       uintptr_t *root) {
    return read && story_ptr(read, task, 0, image + 0x38f2e58)
           && story_ptr(read, task, 0x20, image + 0xcd4290) && GET(task, 0x18, *manager)
           && story_ptr(read, image, STORY_DIALOG, *manager) && GET(*manager, 0x18, *root)
           && story_ptr(read, *root, 8, *manager);
}

#include "campaign/selection/hangar.h"

static void menu_step(uintptr_t task, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    typedef void (*Step)(uintptr_t, uintptr_t);
    TandemRead read = atomic_load(&bridge.read);
    uintptr_t manager, root;
    if (atomic_load(&installed) && atomic_load(&control.activity) && !owned.ticket.action
        && menu_owner(read, image, task, &manager, &root))
        before_menu(read, image, manager, root, &owned, callback_now());
    /* Evidence from the prior CSMenuMan tick is not a permit for this
       one. The XML views report only while the stock update is running. */
    atomic_fetch_add(&control.menu_turn, 1);
    owned.plain_turn = owned.plain_generation = 0;
    atomic_store(&control.hangar.controller, 0);
    ((Step)(image + 0xcd1a20))(task, context);
    StoryMenuHandler after = atomic_load(&extra_menu);
    if (!atomic_load(&installed)
        || (!after && !owned.ticket.action && !atomic_load(&control.lease)
            && !atomic_load(&control.wait) && !atomic_load(&control.hangar.lease)))
        return;
    if (!menu_owner(read, image, task, &manager, &root)) {
        if (atomic_load(&control.hangar.lease))
            hangar_revoke();
        return;
    }
    manage_menu(read, image, manager, root, &owned, callback_now());
    hangar_sample(read, image, manager, root, callback_now());
    if (after)
        after(image, read, root);
}
#endif
