#ifndef TANDEM_MOMENT_H
#define TANDEM_MOMENT_H

#include "campaign/catalog.h"
#include "world/world.h"
#include "world/controller/lifetime/wait.h"
#include <stdatomic.h>

/* Each component is scoped to the matching table, contract, script area,
   ballot and two live actor epochs in StoryFrame. Neither addresses nor
   instructions cross the link. Registration ordinal zero is deliberately
   unused; saturate on overflow instead of accepting a previous receipt. */
typedef struct {
    uint8_t edge[MOMENT_LIMIT / 2], echo[MOMENT_LIMIT / 8], fresh[MOMENT_LIMIT / 8];
    /* Space reclaimed from unused ordinary input ordinals. Zero is
       absent. No lifetime truncation: out-of-range stays local. */
    uint16_t ending[CODA_TRACKS];
} MomentWire;

_Static_assert(MOMENT_LIMIT % 8 == 0 && sizeof(MomentWire) == 192, "moment frame");

enum {
    MOMENT_ORDINAL = 15,
    MOMENT_LOCAL = 16,
    MOMENT_REPAIR = 32,
    MOMENT_CAPTURE = 64,
    MOMENT_EMPTY = 128
};

#include "campaign/events/director.h"

typedef struct {
    _Atomic(uint64_t) occurrence, signal, started, observed, grant, until, finished, consumed,
        eligible;
    _Atomic(uint64_t) native_result, decision, decision_until;
    _Atomic(uint64_t) run_since;     /* F9 only: continuous polls, not completion */
    _Atomic(uintptr_t) owner, event; /* opaque equality only; never dereference */
} MomentNode;

typedef struct {
    _Atomic(uint64_t) armed, expires, clock;
    MomentNode sites[MOMENT_LIMIT];
} MomentReader;

enum { PASSAGE_CHANNEL = CODA_TRACKS - 1 };

typedef struct {
    uint64_t epoch, armed, since, cut;
    uint32_t life, sequence;
    uint8_t mask, confirmed, reported;
} PassageWork;

typedef struct {
    WorldTrail trail;
    uint64_t began, checked;
    uint16_t site;
} MomentTrail;

typedef struct {
    PassageWork passage;
    EdBoard director;
    uint64_t peer_at[MOMENT_LIMIT], reported[MOMENT_LIMIT];
    uint8_t remote[MOMENT_LIMIT], warned[MOMENT_LIMIT];
    uint32_t prior_life[CODA_TRACKS];
    uint8_t route_instance[CODA_TRACKS];
    MomentTrail pending[CODA_TRACKS];
    uint32_t following;
    uintptr_t clock;
    uint64_t live_clock, published, broken, pressure;
    unsigned cursor, crowded, deferred;
} MomentWork;

static const MomentSpan *moment_span(const Area *area) {
    return &moment_spans[area - areas];
}

static unsigned moment_edge(const MomentWire *w, unsigned i) {
    return (w->edge[i / 2] >> (4 * (i % 2))) & MOMENT_ORDINAL;
}

static bool moment_echo(const MomentWire *w, unsigned i) {
    return (w->echo[i / 8] >> (i % 8)) & 1;
}

/* The edge and its echo survive packet loss, but a repair also requires
   recent, locally witnessed provenance. Never reflect a repaired signal. */
static bool moment_fresh(const MomentWire *w, unsigned i) {
    return (w->fresh[i / 8] >> (i % 8)) & 1;
}

static void moment_publish(MomentWire *w, unsigned i, bool fresh) {
    unsigned bit = 1u << (i % 8);
    w->fresh[i / 8] = (uint8_t)((w->fresh[i / 8] & ~bit) | (fresh ? bit : 0));
}

static void moment_offer(MomentWire *w, unsigned i, unsigned n, bool confirm) {
    unsigned bit = 1u << (i % 8), shift = 4 * (i % 2);
    if (moment_edge(w, i) != n)
        moment_publish(w, i, false);
    w->edge[i / 2] = (uint8_t)((w->edge[i / 2] & ~(MOMENT_ORDINAL << shift)) | (n << shift));
    w->echo[i / 8] = (uint8_t)((w->echo[i / 8] & ~bit) | (confirm ? bit : 0));
}

static bool moment_lead(const MomentRule *rule, bool host) {
    return (host
            && (rule->lead == MOMENT_WAYPOINT || rule->lead == MOMENT_CODA
                || rule->lead == MOMENT_PAIR))
           || rule->lead == MOMENT_ALERT || rule->lead == MOMENT_STRIKE;
}

/* The route maps are disjoint from the coda and compound-actor maps.
   Channel numbers are per site, not per NPC: one helicopter can have
   several simultaneously registered movement tests. */
static unsigned waypoint_channel(const MomentSpan *s, unsigned site) {
    unsigned channel = 0;
    for (unsigned i = 0; i < site; i++)
        channel += moments[s->first + i].lead == MOMENT_WAYPOINT;
    return channel;
}

static bool moment_valid(const Area *area, const MomentWire *w, bool host) {
    unsigned count = area ? moment_span(area)->count : 0, exhibited = 0;
    const Passage *walk = passage_for(area);
    if (walk && w->ending[PASSAGE_CHANNEL]) {
        if (moment_edge(w, walk->arm) != 1 || !moment_echo(w, walk->arm)
            || !moment_fresh(w, walk->gate) || !moment_fresh(w, walk->echo))
            return false;
        exhibited |= 1u << PASSAGE_CHANNEL;
    }
    for (unsigned i = 0; i < MOMENT_LIMIT; i++) {
        unsigned n = moment_edge(w, i);
        if ((i >= count && n) || (!n && moment_echo(w, i)))
            return false;
        if (!moment_fresh(w, i))
            continue;
        if (!n)
            return false;
        const MomentRule *rule = &moments[moment_span(area)->first + i];
        if (passage_site(walk, i)) {
            if (n != 1 || !w->ending[PASSAGE_CHANNEL] || rule->kind != MOMENT_EFFECT
                || rule->subject != walk->controller || rule->lead)
                return false;
            continue;
        }
        if (!moment_lead(rule, host))
            return false;
        if (rule->lead == MOMENT_WAYPOINT) {
            unsigned j = waypoint_channel(moment_span(area), i);
            if (j >= PASSAGE_CHANNEL || !w->ending[j])
                return false;
            exhibited |= 1u << j;
        }
        if (phase_actor(rule)) {
            const PhaseChord *g = phase_chord(area, rule);
            if (n != 1 || !g || g->channel >= PASSAGE_CHANNEL || !w->ending[g->channel])
                return false;
            exhibited |= 1u << g->channel;
        }
        if (rule->lead == MOMENT_CODA) {
            if (n != 1 || !i || rule->slot >= CODA_TRACKS || !w->ending[rule->slot]
                || moment_edge(w, i - 1) != 1 || !moment_echo(w, i - 1))
                return false;
            exhibited |= 1u << rule->slot;
        }
    }
    for (unsigned j = 0; j < CODA_TRACKS; j++)
        if (w->ending[j] && !(exhibited & (1u << j)))
            return false;
    return true;
}

/* Find only a full typed authored signature. Seconds remaining on a local
   elapsed-time node mutate, so a re-evaluation must match the very node
   whose initial duration we checked, below. There is at most one timer in
   each admitted delay's event slot. */
static int moment_find(const MomentSpan *s, const MomentRule *q, bool initial) {
    unsigned left = 0, right = s->count;
    while (left < right) {
        unsigned i = (left + right) / 2;
        const MomentRule *rule = &moments[s->first + i];
        if (rule->event < q->event || (rule->event == q->event && rule->slot < q->slot))
            left = i + 1;
        else
            right = i;
    }
    for (unsigned i = left; i < s->count; i++) {
        const MomentRule *r = &moments[s->first + i];
        if (r->event != q->event || r->slot != q->slot)
            break;
        if (r->kind == q->kind && r->test == q->test && r->subject == q->subject
            && r->value == q->value
            && ((!initial && r->kind == MOMENT_DELAY) || (r->kind == MOMENT_GROUP && !q->operand)
                || /* checked on list */
                r->operand == q->operand))
            return (int)i;
    }
    return -1;
}

/* A group count == N can last a single poll: another destruction makes
   it false even if neither destruction can be undone. A wait for ==0 AP
   on exactly N members is also a count, not a general AP comparison.
   Match the native group discriminator, no ratio, no threshold estimate,
   no singleton and no inferred crossing of a skipped value. */
#include "campaign/events/station_spent_reader.h"

static bool moment_component(const MomentRule *rule) {
    return rule->guard == (MOMENT_GUARD_AP | rule->subject) && rule->subject && rule->subject < 5000
           && (rule->kind == MOMENT_POINTS || rule->kind == MOMENT_HEALTH) && !rule->test
           && !rule->operand && !rule->lead && rule->value == 0x3f800000;
}

static bool moment_count_edge(const MomentRule *rule) {
    unsigned family = (rule->subject / 1000) % 10;
    if (family < 5 || family > 7 || rule->operand || rule->guard || rule->lead
        || rule->value < 0x3f800000u || rule->value > 0x43800000u)
        return false;
    unsigned shift = 150u - (rule->value >> 23);
    if (rule->value & ((1u << shift) - 1u))
        return false; /* integer 1..256 */
    if (rule->kind == MOMENT_BREAK || rule->kind == MOMENT_DEAD)
        return rule->test == 1;
    return (rule->kind == MOMENT_POINTS || rule->kind == MOMENT_HEALTH) && !rule->test;
}

static bool moment_transient(const MomentRule *rule) {
    return rule->kind == MOMENT_REGION || rule->kind == MOMENT_RANGE || rule->kind == MOMENT_EFFECT
           || rule->lead == MOMENT_PULSE || rule->lead == MOMENT_ALERT || moment_count_edge(rule)
           || phase_actor(rule) || rule->lead == MOMENT_TIMED_WAVE;
}

static bool moment_timed(const MomentRule *rule) {
    return rule->kind == MOMENT_CLOCK || rule->lead == MOMENT_DEADLINE;
}

static unsigned moment_window(const MomentRule *rule) {
    unsigned kind = rule->kind;
    if (moment_transient(rule))
        return 620;
    if (moment_timed(rule))
        return 3800;
    if (kind == MOMENT_GROUP || kind == MOMENT_DELAY)
        return 950;
    return 2200;
}
#endif
