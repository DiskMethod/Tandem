#ifndef TANDEM_STORY_REEL_READER_H
#define TANDEM_STORY_REEL_READER_H

/* These are AC6 menu / intermission movies, NOT the in-engine CSRemo
   player. Only a matching, independently requested local timeline can
   be deferred. No request, content, file or decoder handle crosses PCs. */
enum { REEL_IDLE, REEL_READY, REEL_GO, REEL_PLAY, REEL_DONE, REEL_OUT, REEL_BOTH, REEL_PASS };

enum {
    REEL_BACK = 64,
    REEL_MANAGER = 0x4f2ecf8,
    REEL_TASKS = 0x4f2edb0,
    REEL_START_MS = 19000,
    REEL_END_MS = 180000
};

typedef struct {
    uint32_t stamp;
    uint8_t code, seq, echo, phase;
} ReelWire;

_Static_assert(sizeof(ReelWire) == 8, "movie heartbeat");

typedef struct {
    HallWire owner;
    uint64_t token, armed, waiting, playing, finishing, closed, away, scheduled, probe, lost,
        return_due;
    bool notified;
} ReelWatch;

static const struct {
    uint32_t at;
    uint64_t word;
} reel_abi[] = {{0x16f3310, 0xc5280f04efa4c5e9ULL}, {0x16f3920, 0xb98020ec83485340ULL},
                {0x16f2ee0, 0xc30000016881b60fULL}, {0x16f3020, 0x48000000f8b6894cULL},
                {0x16f2643, 0x44436348c014ff42ULL}, {0x16f335f, 0x000178bf833050ffULL},
                {0x16f3934, 0x000000016881c766ULL}, {0x16ef67c, 0x48000000f08b8b48ULL},
                {0x3219e80, 0x4808518b48c28b44ULL}, {0x16f353d, 0xc6010000016987c6ULL}};

static bool reel_image(TandemRead read, uintptr_t image) {
    for (unsigned i = 0; i < sizeof reel_abi / sizeof *reel_abi; i++) {
        uint64_t bits;
        if (!GET(image, reel_abi[i].at, bits) || bits != reel_abi[i].word)
            return false;
    }
    return true;
}

static const ReelSpec *reel_spec(unsigned code) {
    unsigned row = code & 63;
    return code < 128 && row && row <= CONTRACTS ? reel_specs + row - 1 : NULL;
}

static uint32_t reel_id(unsigned code) {
    const ReelSpec *r = reel_spec(code);
    return !r ? 0 : (code & REEL_BACK) ? r->after : r->before;
}

static uint8_t reel_number(uint16_t mission, bool result) {
    for (unsigned i = 0; i < CONTRACTS; i++)
        if (reel_specs[i].mission == mission) {
            uint8_t code = (uint8_t)((result ? REEL_BACK : 0) + i + 1);
            return reel_id(code) ? code : 0;
        }
    return 0;
}

static bool reel_valid(const ReelWire *r) {
    if (!r->phase)
        return !r->code && !r->stamp && !r->seq && !r->echo;
    return r->phase <= REEL_PASS && r->stamp && r->seq && reel_id(r->code)
           && (r->echo || r->phase == REEL_READY || r->phase == REEL_PASS);
}

static inline bool reel_busy(const ReelWire *r) {
    return r->phase >= REEL_READY && r->phase <= REEL_OUT;
}

/* Inspect the single direct range for the local track. Do not follow aliases or indirect lookups.
 */
static bool reel_track(TandemRead read, uintptr_t library, uintptr_t track, uint8_t code) {
    const ReelSpec *r = reel_spec(code);
    uint32_t key = reel_id(code), count;
    uintptr_t header, directory, table, ranges;

    struct {
        uint32_t lo, hi;
        uintptr_t items;
    } group;

    struct {
        uint32_t key, external;
        uintptr_t track;
    } row;

    if (!r || !key || !valid(track))
        return false;
    unsigned slot = (code & REEL_BACK) ? r->end_group : r->start_group;
    return GET(library, 8, header) && GET(header, 0x18, count) && count
           && GET(header, 0x20, directory) && GET(directory, 0x10, table) && GET(table, 0, count)
           && count == TD_TRACK_GROUPS && slot < count && GET(table, 8, ranges)
           && GET(ranges, 16 * slot, group) && group.lo <= key && key <= group.hi
           && group.hi - group.lo < 299 && GET(group.items, 16 * (key - group.lo), row)
           && row.key == key && !row.external && row.track == track
           && story_ptr(read, library, 8, header) && story_ptr(read, directory, 0x10, table);
}

static bool reel_placement(TandemRead read, uintptr_t manager, uintptr_t item, uint8_t code) {
    /* Include the main screen and the preparation view's second screen only. Exclude title and shop
     * previews. */
    if (story_ptr(read, manager, 0x38, item) && story_ptr(read, manager, 0xf0, item))
        return true;
    return !(code & REEL_BACK) && story_ptr(read, manager, 0x78, item)
           && story_ptr(read, manager, 0x80, item);
}

/* Read-only liveness probe: a canceled task or decoder that disappears
   without executing the normal cleanup step can't keep a partner waiting.
   This can withdraw a wait, never create or confirm one. */
static bool reel_present(TandemRead read, uintptr_t image, uintptr_t item, uint8_t code) {
    uintptr_t manager, book, track;
    uint8_t active;
    return read && GET(image, REEL_MANAGER, manager)
           && story_ptr(read, manager, 0, image + 0x3b4a188)
           && reel_placement(read, manager, item, code)
           && story_ptr(read, item, 0, image + 0x3b4b438)
           && story_ptr(read, item, 8, image + REEL_TASKS) && GET(item, 0x168, active)
           && active == 1 && GET(item, 0xf8, track) && GET(manager, 0xe0, book)
           && reel_track(read, book, track, code);
}

static bool reel_local(TandemRead read, uintptr_t image, uintptr_t item, uint8_t code, bool end) {
    uint32_t step, next, error;
    uint8_t requested, stopped;
    uintptr_t manager, book, track, decoder;
    return read && atomic_load(&installed) && reel_id(code) && control_local(read, image)
           && story_ptr(read, item, 0, image + 0x3b4b438)
           && story_ptr(read, item, 8, image + REEL_TASKS) && GET(item, 0x40, step)
           && step == (end ? 1u : 4u) && GET(item, 0x44, next) && step == next
           && GET(item, 0x168, requested) && requested == 1 && GET(item, 0x169, stopped)
           && stopped == end && GET(item, 0x178, error) && !error && story_ptr(read, item, 0xa8, 0)
           && GET(item, 0xc0, decoder) && (end ? !decoder : valid(decoder))
           && GET(image, REEL_MANAGER, manager) && story_ptr(read, manager, 0, image + 0x3b4a188)
           && reel_placement(read, manager, item, code) && GET(manager, 0xe0, book)
           && GET(item, 0xf8, track) && reel_track(read, book, track, code)
           && story_ptr(read, item, 0xf8, track) && story_ptr(read, manager, 0xe0, book)
           && story_ptr(read, image, REEL_MANAGER, manager)
           && reel_placement(read, manager, item, code);
}

static void reel_disarm(void) {
    atomic_store(&control.reel.active, 0);
    atomic_store(&control.reel.expires, 0);
}

/* An update returning without advancing +44 and without setting +48
   yields to the normal next tick. Nothing sleeps on the decoder thread.
   Before play the setup job has retired. On completion its paired
   teardown job and decoder have both retired before the wait starts. */
static bool reel_defer(TandemRead read, uintptr_t image, uintptr_t item, bool end, uint64_t now) {
    ReelBridge *b = &control.reel;
    uint64_t token = atomic_load(&b->active);
    if (!token || now >= atomic_load(&b->expires) || token == atomic_load(&b->abandon))
        return false;
    if (end) {
        if (token != atomic_load(&b->played) || item != atomic_load(&b->owner)
            || token == atomic_load(&b->left))
            return false;
    } else if (token == atomic_load(&b->played))
        return false;
    if (!reel_local(read, image, item, (uint8_t)token, end)) {
        if (token == atomic_load(&b->ready) && item == atomic_load(&b->owner)
            && token == atomic_load(&b->active))
            atomic_store(&b->abandon, token);
        return false;
    }
    if (token != atomic_load(&b->active))
        return false;
    if (!end) {
        if (token != atomic_load(&b->ready)) {
            atomic_store(&b->owner, item);
            atomic_store(&b->start_at, now);
            atomic_store(&b->observed, now);
            atomic_store(&b->ready, token);
        }
        if (item != atomic_load(&b->owner))
            return false;
        if (token == atomic_load(&b->go) && now >= atomic_load(&b->go_at)) {
            atomic_store(&b->actual, now);
            atomic_store(&b->played, token);
            return false;
        }
    } else if (token != atomic_load(&b->done)) {
        atomic_store(&b->end_at, now);
        atomic_store(&b->observed, now);
        atomic_store(&b->done, token);
    } else if (token == atomic_load(&b->complete) && now >= atomic_load(&b->leave_at)) {
        atomic_store(&b->left_at, now);
        atomic_store(&b->left, token);
        return false;
    }
    uint64_t since = end ? atomic_load(&b->end_at) : atomic_load(&b->start_at);
    if (now < since || now - since >= (end ? REEL_END_MS : REEL_START_MS)) {
        atomic_store(&b->abandon, token);
        return false;
    }
    atomic_store(&b->observed, now);
    return token == atomic_load(&b->active) && now < atomic_load(&b->expires);
}

static void reel_play(uintptr_t item, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    if (reel_defer(atomic_load(&bridge.read), image, item, false, callback_now()))
        return;
    ((void (*)(uintptr_t, uintptr_t))(image + 0x16f3310))(item, context);
}

static void reel_retire(uintptr_t item, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    if (reel_defer(atomic_load(&bridge.read), image, item, true, callback_now()))
        return;
    ((void (*)(uintptr_t, uintptr_t))(image + 0x16f3920))(item, context);
}
#endif
