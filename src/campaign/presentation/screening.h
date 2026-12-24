#ifndef TANDEM_SCREENING_H
#define TANDEM_SCREENING_H

/* AC6 owns the clip list and the player. The single outstanding ticket is
   published by the actual CSRemoIns Play_Init callback, not by the peer.
   No calls into movie code from the network or game coordinator. */
enum { CINE_NONE, CINE_WAIT, CINE_PLAY, CINE_DONE, CINE_PASS, CINE_TAIL, CINE_OUT };

enum {
    CINE_START_MS = 35000,
    CINE_LOAD_MS = 90000,
    CINE_END_MS = 180000,
    CINE_TRANSITION_MS = 6500
};

typedef struct {
    uint32_t id;
    uint16_t seq, echo;
    uint32_t phase;
} CineWire;

typedef struct {
    uint16_t scene, reel;
} ShowTimes;

_Static_assert(sizeof(CineWire) + sizeof(ShowTimes) == 16, "presentation framing");

/* During the garage map there is no active mission ID. Correlate a
   results scene with both prior lives, a briefing with the accepted
   ballot, and a launch reel only with that ballot's actual sortie. */
enum { HALL_NONE, HALL_AFTER, HALL_BRIEF, HALL_LAUNCH, HALL_RETIRE, HALL_UNPAIR };

typedef struct {
    uint64_t host, wing, ticket;
    uint16_t id;
    uint8_t mode, source;
    uint32_t reserved;
} HallWire;

static inline bool hall_equal(const HallWire *a, const HallWire *b) {
    return !memcmp(a, b, sizeof *a);
}

static inline bool hall_retiring(const HallWire *h) {
    return h->source == HALL_RETIRE || h->source == HALL_UNPAIR;
}

static inline bool hall_valid(const HallWire *h) {
    if (!h->source)
        return hall_equal(h, &(HallWire){0});
    if (h->reserved || !h->ticket || !contract(h->id)
        || (h->mode != MODE_STORY && h->mode != MODE_REPLAY))
        return false;
    if (h->source == HALL_AFTER || hall_retiring(h))
        return h->host && h->wing && duo_ticket_ok(h->ticket);
    return (h->source == HALL_BRIEF || h->source == HALL_LAUNCH) && !h->host && !h->wing
           && h->ticket <= UINT32_MAX;
}

typedef struct {
    uint64_t seen, waiting, ending, quiet, lag_since, scheduled;
    uint32_t scope, observed, other;
    uint64_t observed_at, tail_at, tail_due;
    uint64_t load_checked, other_loading;
    unsigned load_owner;
    bool held, started, tail_notified, lead_in;
} CineWatch;

typedef struct {
    uintptr_t item, front, scene;
    uint64_t token, at, last, tail_at;
    uint16_t seq;
    uint32_t scope;
    bool passed, finished;
} CineOwner;

static bool cine_handoff(const CineWire *a) {
    return a->phase == CINE_TAIL || a->phase == CINE_OUT;
}

static bool cine_valid(const CineWire *a) {
    if (!a->phase)
        return !a->seq && !a->id && !a->echo;
    return a->phase <= CINE_OUT && a->seq && a->id && a->id != UINT32_MAX
           && (!cine_handoff(a) || a->echo);
}

/* A wait leaves this step scheduled for the next local update. No sleeping or blocking the game
 * thread. */
static bool cine_defer(TandemRead read, uintptr_t image, CineOwner *o, uintptr_t item,
                       uint64_t now) {
    uintptr_t manager, scene, head, node;
    uint64_t size;
    uint32_t id, current, next, options, flags, scope = atomic_load(&control.cue_scope);
    if (!scope || now >= atomic_load(&control.cue_until) || !read || !atomic_load(&installed)
        || !control_local(read, image) || !story_ptr(read, item, 0, image + 0x3a3d098)
        || !story_ptr(read, item, 8, image + 0x4e17d50) || !GET(item, 0x40, current) || current != 1
        || !GET(item, 0x44, next) || next != 1 || !GET(item, 0xbc, options) || (options & 2)
        || !GET(item, 0xb8, id) || !id || id == UINT32_MAX || !GET(image, STORY_MOVIE, manager)
        || !GET(manager, 8, scene) || !GET(scene, 0x150, flags) || !(flags & 1)
        || !GET(scene, 0xb8, size) || !size || !GET(scene, 0xb0, head) || !GET(head, 0, node)
        || !story_ptr(read, node, 0x10, item) || !story_ptr(read, manager, 8, scene)
        || !story_ptr(read, head, 0, node) || scope != atomic_load(&control.cue_scope)) {
        if (o->item == item)
            o->passed = true;
        return false;
    }
    if (o->item != item || o->front != node || o->scene != scene || o->finished
        || (uint32_t)o->token != id || o->scope != scope || now < o->last || now - o->last > 2500) {
        if (!++o->seq)
            ++o->seq;
        o->token = ((uint64_t)o->seq << 32) | id;
        o->item = item;
        o->at = now;
        o->scope = scope;
        o->passed = false;
        o->front = node;
        o->scene = scene;
        o->finished = false;
        o->tail_at = 0;
    }
    o->last = now;
    if (o->passed)
        return false;
    unsigned limit = atomic_load(&control.cue_loading) == o->token ? CINE_LOAD_MS : CINE_START_MS;
    if ((atomic_load(&control.cue_release) == o->token && now >= atomic_load(&control.cue_at))
        || now - o->at >= limit) {
        o->passed = true;
        atomic_store(&control.cue_actual, now);
        atomic_store(&control.cue_passed, o->token);
        return false;
    }
    atomic_store(&control.cue_seen, now);
    atomic_store(&control.cue_pending, o->token);
    return true;
}

static CineOwner projector;

static void pilot_movie(uintptr_t item, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    if (cine_defer(atomic_load(&bridge.read), image, &projector, item, callback_now()))
        return;
    ((void (*)(uintptr_t, uintptr_t))(image + 0x11ed480))(item, context);
}

/* The scene is released in step four, before the final timer drains. Hold the same queued scene
 * that passed the shared start, not an unrelated occurrence with the same number. */
static bool cine_defer_finish(TandemRead read, uintptr_t image, CineOwner *o, uintptr_t item,
                              uint64_t now) {
    CineExit *t = &control.tail;
    uint64_t token = o->token;
    if (!token || item != o->item || !o->passed || o->finished)
        return false;
    uintptr_t manager, scene, head, node;
    uint64_t size;
    uint32_t current, next, id, flags, options, state;
    bool paired = token == atomic_load(&t->armed) && token == atomic_load(&control.cue_passed)
                  && token == atomic_load(&control.cue_release) && o->scope
                  && o->scope == atomic_load(&control.cue_scope);
    bool local = paired && read && atomic_load(&installed) && now < atomic_load(&control.cue_until)
                 && control_local(read, image) && story_ptr(read, item, 0, image + 0x3a3d098)
                 && story_ptr(read, item, 8, image + 0x4e17d50) && GET(item, 0x40, current)
                 && current == 4 && GET(item, 0x44, next) && next == 4 && GET(item, 0xb8, id)
                 && id == (uint32_t)token && GET(item, 0x120, state) && (state & 1)
                 && GET(item, 0xbc, options) && GET(image, STORY_MOVIE, manager)
                 && GET(manager, 8, scene) && scene == o->scene && GET(scene, 0x150, flags)
                 && (flags & 1) && (!(options & 2) || (flags & 0x1000))
                 && /* positive skip marker, not an unowned abort */
                 GET(scene, 0xb8, size) && size && GET(scene, 0xb0, head) && GET(head, 0, node)
                 && node == o->front && story_ptr(read, node, 0x10, item)
                 && story_ptr(read, manager, 8, scene) && story_ptr(read, head, 0, node)
                 && o->scope == atomic_load(&control.cue_scope) && token == atomic_load(&t->armed);
    bool expired = o->tail_at && (now < o->tail_at || now - o->tail_at >= CINE_END_MS);
    if (!local || expired) {
        o->finished = true;
        if (paired)
            atomic_store(&t->abandon, token);
        return false;
    }
    if (atomic_load(&t->release) == token && now >= atomic_load(&t->due)) {
        o->finished = true;
        atomic_store(&t->actual, now);
        atomic_store(&t->passed, token);
        return false;
    }
    if (!o->tail_at)
        o->tail_at = now;
    atomic_store(&t->observed, now);
    atomic_store(&t->reached, token);
    return true;
}

static void pilot_finish(uintptr_t item, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    if (cine_defer_finish(atomic_load(&bridge.read), image, &projector, item, callback_now()))
        return;
    ((void (*)(uintptr_t, uintptr_t))(image + 0x11ed250))(item, context);
}

static void tail_disarm(void) {
    CineExit *t = &control.tail;
    atomic_store(&t->armed, 0);
    atomic_store(&t->reached, 0);
    atomic_store(&t->observed, 0);
    atomic_store(&t->release, 0);
    atomic_store(&t->due, 0);
    atomic_store(&t->actual, 0);
    atomic_store(&t->passed, 0);
    atomic_store(&t->abandon, 0);
}

static void cine_disarm(void) {
    atomic_store(&control.cue_until, 0);
    atomic_store(&control.cue_scope, 0);
    atomic_store(&control.cue_pending, 0);
    atomic_store(&control.cue_loading, 0);
    atomic_store(&control.cue_seen, 0);
    atomic_store(&control.cue_release, 0);
    atomic_store(&control.cue_at, 0);
    atomic_store(&control.cue_actual, 0);
    atomic_store(&control.cue_passed, 0);
    tail_disarm();
}
#endif
