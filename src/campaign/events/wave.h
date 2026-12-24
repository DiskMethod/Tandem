#ifndef TANDEM_STORY_WAVE_H
#define TANDEM_STORY_WAVE_H
#include "world/behavior/orders.h"

/* The catalog, one area's active tracking and one heartbeat have distinct
   bounds. A wider catalog does not enlarge ordinary story packets. */
enum {
    WAVE_PAGE = 192,
    WAVE_WORDS = WAVE_PAGE / 64,
    WAVE_FIELDS = 6,
    WAVE_LITERAL = 255,
    WAVE_VETO = 65535,
    WAVE_PACKET = 69,
    WAVE_LIMIT = TD_COUNT_WAVE_PEAK,
    WAVE_EXT = (WAVE_LIMIT - 1) / WAVE_PAGE,
    WAVE_STORAGE = WAVE_EXT ? WAVE_EXT : 1
};

typedef struct {
    uint16_t first, count;
    uint32_t base;
    uint16_t length, targets;
} WaveSpan;

typedef struct {
    uint16_t event;
    uint8_t slot, pc, length;
    uint16_t verb, subject, value;
    uint32_t duration;
    uint8_t source, route;
    uint32_t members;
    uint16_t count, begin;
} WaveRule;

typedef struct {
    uint16_t rule, placement;
    uint8_t target;
} WaveArm;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/waves.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/waves.inc"
#else
#include "content/tables/campaign/waves.inc"
#endif
_Static_assert(sizeof wave_spans / sizeof *wave_spans == AREAS, "campaign wave areas");
_Static_assert(sizeof wave_arms / sizeof *wave_arms == TD_COUNT_WAVE_ARMS,
               "local activation coverage");

typedef struct {
    uint64_t called[WAVE_WORDS], observed[WAVE_WORDS], echo[WAVE_WORDS];
} WaveWire;

_Static_assert(sizeof(WaveWire) == 72, "per-placement activation receipt");

typedef struct {
    /* One dispatch witness and timestamp per local action. The latest
       decision, rejection and body remain independent per recipient. */
    _Atomic(uint64_t) done[TD_COUNT_WAVE_AREA_RULES], at[TD_COUNT_WAVE_AREA_RULES];
    _Atomic(uint64_t) newest[TD_COUNT_WAVE_RECIPIENTS][WAVE_FIELDS];
    _Atomic(unsigned) writers;
    _Atomic(uint64_t) refused, overlaps;
} WaveReader;

typedef struct {
    WOrderOwner owner;
    uint64_t last, first, attempt, settled, requested;
    uint32_t echo;
    uint8_t matched, closed, why, met;
} WaveCheck;

/* Only a wider area sends this extra snapshot. No arbitrary addresses,
   actor identities or verbs on the wire: the table determines every bit. */
typedef struct {
    uint64_t room, host, wing, ticket, stamp;
    uint32_t table, scene, sequence;
    uint16_t mission;
    uint8_t count, version;
    uint64_t mask; /* only nonempty pages, in ascending bit order */
    WaveWire pages[WAVE_STORAGE];
} WaveExtension;

_Static_assert(WAVE_LIMIT > 0 && WAVE_EXT <= 13 && TD_COUNT_WAVE_RECIPIENTS <= 256
                   && offsetof(WaveExtension, pages) == 64 && sizeof(WaveExtension) <= 1000,
               "one additional wave snapshot maximum");

typedef struct {
    WaveWire local[WAVE_STORAGE], remote[WAVE_STORAGE];
    uint64_t received, source, last_nonempty;
    uint32_t sequence;
} WaveOverflow;

typedef struct {
    WaveOverflow extra;
    WaveCheck row[WAVE_LIMIT];
    unsigned cursor, dispatch, native, confirmed, issued, expired;
    uint64_t report, blocked;
} WaveWork;

static unsigned wave_field(unsigned verb) {
    switch (verb) {
        case WO_AI:
            return 1;
        case WO_ALLOW:
            return 2;
        case WO_DEFAULT:
            return 3;
        case WO_PATROL:
            return 4;
        case WO_POINT:
            return 5;
        default:
            return 0; /* fade and ordinary show share one visibility latch */
    }
}

static const WaveSpan *wave_span(const Area *area) {
    return sequence_area(area) ? wave_spans + (area - areas) : NULL;
}

static inline uint64_t wave_stamp(uint64_t token, unsigned i) {
    /* token = 32-bit attempt + 8-bit area. Keep the full receipt ordinal. */
    return (token << 16) | (i + 1u);
}

static inline unsigned wave_tail(const WaveSpan *s) {
    return s && s->length ? (s->length - 1u) / WAVE_PAGE : 0;
}

static bool wave_page_valid(const WaveWire *w, unsigned left) {
    for (unsigned j = 0; j < WAVE_WORDS; j++) {
        if ((left < 64 && (w->called[j] >> left)) || (w->observed[j] & ~w->called[j])
            || (w->echo[j] & ~w->observed[j]))
            return false;
        left = left >= 64 ? left - 64 : 0;
    }
    return true;
}

static bool wave_valid(const Area *area, const WaveWire *w) {
    const WaveSpan *s = wave_span(area);
    return wave_page_valid(w, s ? s->length : 0);
}
#endif
