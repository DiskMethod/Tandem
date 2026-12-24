#ifndef TANDEM_RECIPIENTS_H
#define TANDEM_RECIPIENTS_H
#include <stdbool.h>
#include <string.h>
#include <stdint.h>
#include "content/overhauls/common/layout.h"

/* Cover every map slot in the selected profile, including helpers.
   Index by absolute PARTS index minus the start of this map's typed span.
   Do not put local seats, generations or addresses in the paired key. */
enum { TR_SEATS = TD_MAP_SEATS, TR_NAMED = 1, TR_COUNTED, TR_MEMBERS };

typedef struct {
    uint8_t scope[32]; /* locally bound effective map, mission, data, round */
    uint64_t occurrence;
    uint32_t number;
    uint8_t dispatch;
} TrQuery;

typedef struct {
    uint32_t part;
    uint16_t seat;
    bool helper, resident;
    uint64_t generation;
} TrOccupant;

typedef struct {
    TrQuery query;
    uint64_t local_attempt, sequence;
    uint32_t first, width, expected, count;
    const TrOccupant *members; /* local value copies only */
} TrSample;

typedef struct {
    TrQuery query;
    uint64_t parts[TR_SEATS / 64], helpers[TR_SEATS / 64];
} TrRecipient;

typedef struct {
    TrRecipient common;
    uint64_t attempt, sequence;
    uint32_t first, width, expected;
    uint64_t generations[TR_SEATS];
    uint16_t seats[TR_SEATS];
} TrBinding;

static inline bool tr_query(const TrQuery *a, const TrQuery *b) {
    return a->number == b->number && a->dispatch == b->dispatch && a->occurrence == b->occurrence
           && !memcmp(a->scope, b->scope, sizeof a->scope);
}

static inline bool tr_which(const TrRecipient *a, const TrRecipient *b) {
    return tr_query(&a->query, &b->query) && !memcmp(a->parts, b->parts, sizeof a->parts)
           && !memcmp(a->helpers, b->helpers, sizeof a->helpers);
}

static inline bool tr_complete(const TrSample *v, TrBinding *out) {
    if (!out)
        return false;
    *out = (TrBinding){0};
    if (!v || !v->members || !v->count || !v->local_attempt || !v->sequence || !v->query.occurrence
        || !v->query.number || v->query.number >= 10000 || v->query.dispatch < TR_NAMED
        || v->query.dispatch > TR_MEMBERS || !memcmp(v->query.scope, (uint8_t[32]){0}, 32)
        || !v->width || v->width > TR_SEATS || v->count > v->width || !v->expected
        || v->first > UINT32_MAX - (v->width - 1))
        return false;
    bool group =
        v->query.dispatch == TR_MEMBERS
        || (v->query.dispatch == TR_COUNTED && v->query.number >= 5000 && v->query.number < 8000);
    if (v->expected > v->width || v->count != (group ? v->expected : 1u))
        return false;
    bool taken[TR_SEATS] = {false};
    TrBinding r = {.common.query = v->query,
                   .attempt = v->local_attempt,
                   .sequence = v->sequence,
                   .first = v->first,
                   .width = v->width,
                   .expected = v->expected};
    for (unsigned i = 0; i < v->count; i++) {
        const TrOccupant *m = v->members + i;
        if (!m->generation || !m->resident || m->seat >= v->width || taken[m->seat]
            || m->part < v->first || m->part - v->first >= v->width)
            return false;
        unsigned row = m->part - v->first, index = row / 64;
        uint64_t mask = UINT64_C(1) << (row % 64);
        if (r.common.parts[index] & mask)
            return false;
        r.common.parts[index] |= mask;
        if (m->helper)
            r.common.helpers[index] |= mask;
        r.generations[row] = m->generation;
        r.seats[row] = m->seat;
        taken[m->seat] = true;
    }
    *out = r;
    return true;
}

static inline bool tr_stable(const TrSample *older, const TrSample *newer, TrBinding *out) {
    if (!out)
        return false;
    *out = (TrBinding){0};
    TrBinding a, b;
    if (!tr_complete(older, &a) || !tr_complete(newer, &b) || a.sequence + 1 != b.sequence
        || a.attempt != b.attempt || older->first != newer->first || older->width != newer->width
        || older->expected != newer->expected || !tr_which(&a.common, &b.common)
        || memcmp(a.seats, b.seats, sizeof a.seats)
        || memcmp(a.generations, b.generations, sizeof a.generations))
        return false;
    *out = b;
    return true;
}

/* A peer can corroborate a bound recipient, not decide the local selection.
   Recheck the local generation again at use. A helper is not a combatant. */
static inline bool tr_combat_seat(const TrBinding *old, const TrSample *check,
                                  const TrRecipient *peer, unsigned ordinal, uint16_t *out) {
    TrBinding b;
    if (!old || !peer || !out || ordinal >= TR_SEATS || !tr_complete(check, &b)
        || !tr_which(&old->common, peer) || !tr_which(&old->common, &b.common)
        || b.sequence != old->sequence + 1 || old->attempt != b.attempt || b.first != old->first
        || b.width != old->width || b.expected != old->expected
        || memcmp(b.generations, old->generations, sizeof b.generations)
        || memcmp(b.seats, old->seats, sizeof b.seats))
        return false;
    uint64_t mask = UINT64_C(1) << (ordinal % 64);
    if (!(b.common.parts[ordinal / 64] & mask) || (b.common.helpers[ordinal / 64] & mask))
        return false;
    *out = b.seats[ordinal];
    return true;
}
#endif
