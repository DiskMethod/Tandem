#ifndef TANDEM_STORY_RADIO_H
#define TANDEM_STORY_RADIO_H
#include "content/tables/campaign/ownership_routes.h"

/* Authored *post-line* objective releases and exact same-channel waits. No
   audio samples, locale, transcript, event IDs, script arguments or
   recipient addresses on the wire. Both copies run their own speech. */
enum {
    RADIO_HUB = 0x4f348c8,
    RADIO_HOLD_MS = 1250,
    RADIO_LIFE_MS = 60000,
    RADIO_EXACT_MS = 14400,
    RADIO_CUE = 128,
    RADIO_STRIDE = 250
};

typedef struct {
    uint16_t ticket;
    uint8_t key, turn;
} RadioTx;

typedef struct {
    uint16_t echo;
    uint8_t phase, reason;
} RadioRx;

_Static_assert(sizeof(RadioTx) == 4 && sizeof(RadioRx) == 4, "radio receipts");

typedef struct {
    MilestoneNode node; /* One active speech owner, not one per script. */
    _Atomic(uint64_t) seq, turn[RADIO_LIMIT], born, subject, queued;
    _Atomic(uint64_t) accepted; /* local diagnostics, never used as permission */
    _Atomic(uint64_t) coupled;  /* extended only by a reciprocal, exact occurrence */
    _Atomic(uintptr_t) context;
    _Atomic(unsigned) identity;
} RadioReader;

typedef struct {
    uint64_t paired, reported, closed, order;
    uint16_t other;
    uint8_t facing;
} RadioWork;

static const RadioSpan *radio_span(const Area *area) {
    if (!area || !sequence_area(area))
        return NULL;
    const RadioSpan *s = &radio_spans[area - areas];
    return area->mst == s->mst && s->count && s->count <= RADIO_LIMIT ? s : NULL;
}

static const RadioRule *radio_rule(const Area *area, unsigned key) {
    const RadioSpan *s = radio_span(area);
    return s && key && key <= s->count ? radio_rules + s->first + key - 1 : NULL;
}

static unsigned radio_key(const Area *area, uint32_t line) {
    const RadioSpan *s = radio_span(area);
    if (!s || !line)
        return 0;
    unsigned lo = 0, hi = s->count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        const RadioRule *r = radio_rules + s->first + mid;
        if (r->line < line)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < s->count && radio_rules[s->first + lo].line == line ? lo + 1 : 0;
}

/* An introductory or closing sentence may have no corresponding event command. Match waits using
 * this visit's actual accepted cue order on both pilots. Never use these waits to infer a different
 * line or advance an event. */
static uint32_t radio_exact(const Area *area, RadioTx tx) {
    if (tx.key < RADIO_CUE || !tx.ticket || !tx.turn || tx.turn > RADIO_STRIDE || !radio_span(area))
        return 0;
    unsigned cue = (tx.key - RADIO_CUE) * RADIO_STRIDE + tx.turn - 1;
    if (!cue || cue >= 10000)
        return 0;
    uint32_t line = (10000u + area->mst) * 10000u + cue;
    return radio_key(area, line) ? 0 : line;
}

static RadioTx radio_cue(const Area *area, uint16_t ticket, uint32_t line) {
    unsigned cue = line % 10000;
    RadioTx tx = {ticket, (uint8_t)(RADIO_CUE + cue / RADIO_STRIDE),
                  (uint8_t)(1 + cue % RADIO_STRIDE)};
    return line && radio_exact(area, tx) == line ? tx : (RadioTx){0};
}

/* 27 distinct accepted lines converge on ten identical local
   continuations. Each is a single empty event signal, not a command
   to change a route or damage a character. Identity shared here is
   the next event's occurrence, not the line, speaker or subtitles.
   The channel reader still verifies
   the exact line that THIS installation actually accepted. */
static unsigned radio_family(const Area *area, unsigned key) {
    const RadioRule *r = radio_rule(area, key);
    if (!r)
        return 0;
    for (unsigned i = 0; i < sizeof radio_continuations / sizeof *radio_continuations; i++) {
        if (area->mst != radio_continuations[i].map || r->event != radio_continuations[i].event)
            continue;
        const RadioSpan *span = radio_span(area);
        for (unsigned j = 0; j < key; j++)
            if (radio_rules[span->first + j].event == r->event)
                return j + 1;
    }
    return key;
}

static bool radio_together(const Area *area, RadioTx local, RadioTx peer) {
    if (!local.ticket || !peer.ticket || !local.turn || local.turn != peer.turn)
        return false;
    if (local.key >= RADIO_CUE || peer.key >= RADIO_CUE)
        return local.ticket == peer.ticket && local.key == peer.key && radio_exact(area, local);
    unsigned id = radio_family(area, local.key);
    return id && id == radio_family(area, peer.key);
}

static bool radio_valid(const Area *area, RadioTx tx, RadioRx rx) {
    if (!tx.ticket)
        return !tx.key && !tx.turn && !rx.phase && !rx.echo && !rx.reason;
    if (!tx.turn || (!radio_rule(area, tx.key) && !radio_exact(area, tx)))
        return false;
    switch (rx.phase) {
        case MS_POLL:
            return !rx.reason;
        case MS_POSITIVE:
        case MS_ECHO:
            return rx.echo && !rx.reason;
        case MS_SHARED:
            return rx.echo && rx.reason == MS_PEER;
        case MS_NATIVE:
            return rx.reason >= MS_UNPAIRED && rx.reason <= MS_SKIPPED;
        default:
            return false;
    }
}
#endif
