#ifndef TANDEM_PILOT_STREAM_H
#define TANDEM_PILOT_STREAM_H
/* Action history for a matched loadout.
   A record says which observed states changed together at one pilot tick.
   A repeated state with a fresh entry is significant (e.g. a rifle burst).
   Age is relative to the sending frame; clocks are not shared. No native
   buffers, controller pointers, animation IDs, hit/damage or row numbers. */
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { NR_LANES = 7, NR_DEPTH = 8, NR_HISTORY = 220 };

typedef struct {
    uint32_t serial;
    uint16_t age;
    uint8_t state[NR_LANES], spare[3];
} NrEvent;

typedef struct {
    NrEvent event[NR_DEPTH];
} NrWindow;

_Static_assert(sizeof(NrEvent) == 16 && sizeof(NrWindow) == 128, "NR1 envelope");

/* Token zero means *no new observation*, including an unavailable mount.
   Nonzero tokens name locally validated states from the paired graph set.
   Within a lane entries use the following orders:
   body   rest, sight, brace, lunge, release
   arms   rest first, then the observed active branches (not all graph rows)
   mounts rest first, then attachment transitions, not arm transitions.
   These IDs apply only to the evidence-pinned opening LOADER 4. */
static inline unsigned nr_token_count(unsigned lane) {
    static const uint8_t count[NR_LANES] = {5, 7, 5, 5, 7, 2, 8};
    return lane < NR_LANES ? count[lane] : 0;
}

static inline int nr_local_row(unsigned lane, uint8_t token) {
    static const uint16_t code[NR_LANES][8] = {{1, 2, 114, 249, 252},     {2, 4, 7, 8, 9, 5, 6},
                                               {2, 5, 6, 7, 8},           {2, 3, 4, 5, 6},
                                               {0, 5, 1, 2, 3, 6, 7},     {0, 1},
                                               {2, 4, 5, 7, 8, 9, 10, 11}};
    if (!token || token > nr_token_count(lane))
        return -1;
    return code[lane][token - 1];
}

static inline uint8_t nr_token(unsigned lane, int row) {
    for (unsigned i = 1; i <= nr_token_count(lane); i++)
        if (nr_local_row(lane, (uint8_t)i) == row)
            return (uint8_t)i;
    return 0;
}

static inline bool nr_nonempty(const NrEvent *v) {
    for (unsigned i = 0; i < NR_LANES; i++)
        if (v->state[i])
            return true;
    return false;
}

static inline bool nr_window_valid(const NrWindow *w, bool active, uint64_t ms) {
    bool ended = false;
    uint16_t prior_age = NR_HISTORY;
    uint32_t prior = 0;
    for (unsigned n = 0; n < NR_DEPTH; n++) {
        const NrEvent *v = &w->event[n];
        if (!v->serial) {
            if (memcmp(v, &(NrEvent){0}, sizeof(*v)))
                return false;
            ended = true;
            continue;
        }
        if (ended || !active || !nr_nonempty(v) || (prior && v->serial != prior + 1) || v->age > ms
            || v->age > prior_age || v->spare[0] || v->spare[1] || v->spare[2])
            return false;
        for (unsigned i = 0; i < NR_LANES; i++)
            if (v->state[i] > nr_token_count(i))
                return false;
        prior_age = v->age;
        prior = v->serial;
    }
    return true;
}

typedef struct {
    struct {
        uint64_t at;
        NrEvent ev;
    } history[NR_DEPTH];

    uint32_t last, used;
} NrSource;

static inline bool nr_append(NrSource *s, const NrEvent *event, uint64_t now) {
    if (!nr_nonempty(event) || s->last == UINT32_MAX
        || (s->used && s->history[s->used - 1].at > now))
        return false;
    if (s->used == NR_DEPTH) {
        memmove(s->history, s->history + 1, (NR_DEPTH - 1) * sizeof(s->history[0]));
        --s->used;
    }
    unsigned i = s->used++;
    s->history[i].ev = *event;
    s->history[i].ev.serial = ++s->last;
    s->history[i].at = now;
    return true;
}

static inline void nr_broadcast(const NrSource *s, NrWindow *w, uint64_t now) {
    memset(w, 0, sizeof(*w));
    unsigned used = 0;
    for (unsigned i = 0; i < s->used; i++) {
        if (now < s->history[i].at || now - s->history[i].at > NR_HISTORY)
            continue;
        NrEvent *next = &w->event[used++];
        *next = s->history[i].ev;
        next->age = (uint16_t)(now - s->history[i].at);
    }
}
#endif
