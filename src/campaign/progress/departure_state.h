#ifndef TANDEM_DUO_DEPARTURE_H
#define TANDEM_DUO_DEPARTURE_H
#include <stdint.h>
#include <stdbool.h>

/* The installation, Steam friendship and campaign can all outlive the
   current attempt. Only a locally observed load can enter a new attempt.
   There is no join-in-progress state and no container for save data. */
enum { DUO_LOBBY, DUO_LOADING, DUO_READY, DUO_FLYING, DUO_RECOVER };

enum { DUO_INITIAL = 1, DUO_SORTIE, DUO_CHECKPOINT, DUO_RESTART, DUO_CHAIN, DUO_NATIVE };

enum { DUO_HICCUP = 950, DUO_GRACE = 10000 };

enum {
    DUO_IDLE,
    DUO_GARAGE,
    DUO_DESIGN,
    DUO_STORE,
    DUO_SELECT,
    DUO_BRIEFING,
    DUO_FLIGHT,
    DUO_FILM,
    DUO_RESULTS,
    DUO_BUFFERING,
    DUO_WAKING,
    DUO_GARAGE_GAP,
    DUO_LOAD_VIEW
};

static inline bool duo_motion_activity(unsigned n) {
    return n == DUO_BUFFERING || n == DUO_WAKING;
}

/* A vote authorizes a request, not a successful retry. Compare both
   prior generations, their authority and two real, settled arrivals.
   Native menu retries use the prior joint ticket. Voted retries use
   the ballot (they may be resolving a disagreement in the first place).
   Coordinates are for comparison only. Never use them for placement. */
typedef struct {
    uint64_t host, wing, ticket;
    uint32_t cell;
    int32_t point[3];
} DuoArrival;

typedef struct {
    uint64_t ticket; /* shared ballot or paired title entry, never a timestamp */
    uint32_t echo;   /* last received story sequence; proves both directions */
    uint8_t state, activity, kits, armed;
    DuoArrival arrival;
} DuoWire;

_Static_assert(sizeof(DuoWire) == 56, "duo departure wire");

typedef struct {
    uint64_t ticket, local, peer, handle, warm, proof, wake, stepped, stalled;
    uint64_t suspended, excluded; /* intermissions, never a motion receipt */
    uint32_t cell;
    bool armed, hold, remote, checking;
} DuoMotion;

static inline bool duo_verifying(const DuoMotion *q) {
    return q->wake || (q->armed && q->excluded && !q->hold);
}

typedef struct {
    uint64_t pending, before, local, other, about, confirmed, heard, hold, settled;
    DuoArrival anchor, voted, trial, spawn;
    uint64_t accepted_at, observe_at, trial_at, advanced_at;
    bool check_spawn, native_retry, blank;
    uint8_t mismatch;
    uint16_t target, mission;
    uint8_t mode;
    bool interrupted, eligible, exited, torn;
    uint32_t echoed;
} DuoDeparture;

static inline bool duo_ticket_ok(uint64_t ticket) {
    unsigned key = ticket & 255;
    return key >= DUO_INITIAL && key <= DUO_NATIVE && ticket >> 40 == 0
           && (key == DUO_INITIAL ? ticket == DUO_INITIAL : (ticket >> 8) != 0);
}

static inline bool duo_vote_load(uint64_t ticket) {
    return (ticket & 255) == DUO_CHECKPOINT || (ticket & 255) == DUO_RESTART;
}

static inline bool duo_retry_load(uint64_t ticket) {
    return duo_vote_load(ticket) || (ticket & 255) == DUO_NATIVE;
}

static inline uint64_t duo_native_ticket(uint64_t previous_host) {
    uint32_t round = (uint32_t)previous_host;
    return ((uint64_t)(round ? round : 1) << 8) | DUO_NATIVE;
}

static inline uint64_t duo_vote_ticket(uint32_t vote, bool checkpoint) {
    return ((uint64_t)vote << 8) | (checkpoint ? DUO_CHECKPOINT : DUO_RESTART);
}

static inline bool duo_pair(const DuoArrival *arrival, const DuoArrival *b) {
    return arrival->ticket && arrival->ticket == b->ticket && arrival->host == b->host
           && arrival->wing == b->wing;
}

static inline bool duo_spawn_equal(const DuoArrival *arrival, const DuoArrival *b) {
    if (!duo_pair(arrival, b) || !arrival->cell || arrival->cell != b->cell)
        return false;
    int64_t square = 0;
    for (unsigned j = 0; j < 3; j++) {
        int64_t delta = (int64_t)arrival->point[j] - b->point[j];
        if (delta < -12000 || delta > 12000)
            return false;
        square += delta * delta;
    }
    return square <= 12000 * 12000;
}

/* Diagnostic codes 2 and 3 require two measurements from the SAME
   restart. A different ticket by itself says nothing about geography. */
enum { RETRY_NO_CONFLICT, RETRY_ORIGIN, RETRY_CELL, RETRY_LOCATION };

static inline unsigned duo_spawn_conflict(const DuoWire *a, const DuoWire *b) {
    if (!duo_retry_load(a->ticket) || a->ticket != b->ticket || !a->arrival.cell
        || !b->arrival.cell)
        return RETRY_NO_CONFLICT;
    if (!duo_pair(&a->arrival, &b->arrival))
        return RETRY_ORIGIN;
    if (a->arrival.cell != b->arrival.cell)
        return RETRY_CELL;
    return duo_spawn_equal(&a->arrival, &b->arrival) ? RETRY_NO_CONFLICT : RETRY_LOCATION;
}

static inline bool duo_wire_ok(const DuoWire *m) {
    if (m->state > DUO_RECOVER || m->activity > DUO_LOAD_VIEW || m->kits > 100 || m->armed > 1
        || (m->armed && m->state != DUO_LOBBY)
        || (duo_motion_activity(m->activity) && m->state != DUO_FLYING))
        return false;
    const DuoArrival *arrival = &m->arrival;
    if (duo_retry_load(m->ticket)) {
        if (!duo_ticket_ok(arrival->ticket) || !arrival->host || !arrival->wing
            || arrival->cell == UINT32_MAX)
            return false;
        if (duo_vote_load(m->ticket) ? arrival->ticket != m->ticket
                                     : duo_native_ticket(arrival->host) != m->ticket)
            return false;
        for (unsigned j = 0; j < 3; j++)
            if (arrival->point[j] < -100000000 || arrival->point[j] > 100000000
                || (!arrival->cell && arrival->point[j]))
                return false;
        if (!arrival->cell && (m->state == DUO_READY || m->state == DUO_FLYING))
            return false;
    } else if (arrival->ticket || arrival->host || arrival->wing || arrival->cell
               || arrival->point[0] || arrival->point[1] || arrival->point[2])
        return false;
    if (m->state == DUO_LOBBY)
        return !m->ticket;
    if (m->state == DUO_RECOVER && !m->ticket)
        return true;
    return duo_ticket_ok(m->ticket);
}

static inline void duo_expect(DuoDeparture *departure, uint64_t before, uint16_t mission,
                              uint32_t vote, unsigned kind) {
    departure->pending = ((uint64_t)vote << 8) | kind;
    departure->voted = (DuoArrival){0};
    departure->before = before;
    departure->target = mission;
    departure->accepted_at = 0;
}

/* An observation is healthy only if the peer advances its echo as well
   as sending new frames. Record a long gap before updating either clock,
   even if a stalled desktop wakes with a receive queue full of data. */
static inline uint64_t duo_silence(const DuoDeparture *departure, uint64_t now) {
    uint64_t then = departure->confirmed && departure->confirmed < departure->heard
                        ? departure->confirmed
                        : departure->heard;
    return then && now >= then ? now - then : 0;
}

static inline void duo_observe(DuoDeparture *departure, DuoWire *m, const DuoWire *p, uint32_t seq,
                               uint64_t sent_at, uint64_t now) {
    if (duo_silence(departure, now) >= DUO_GRACE && m->state == DUO_FLYING)
        departure->interrupted = true;
    m->echo = seq;
    departure->heard = now;
    if (p->echo && sent_at && sent_at <= now && sent_at >= departure->confirmed
        && (!departure->echoed || (int32_t)(p->echo - departure->echoed) > 0)) {
        if (sent_at > departure->confirmed)
            departure->advanced_at = now; /* traffic pacing only */
        departure->echoed = p->echo;
        departure->confirmed = sent_at;
    }
}

static inline void duo_load(DuoDeparture *departure, DuoWire *m, uint64_t epoch, uint16_t id,
                            uint64_t now) {
    m->armed = 0;
    m->arrival = (DuoArrival){0};
    departure->local = epoch;
    departure->other = 0;
    departure->mission = id;
    departure->about = now;
    departure->settled = 0;
    departure->interrupted = false;
    departure->exited = false;
    if (departure->pending && epoch != departure->before
        && (!departure->target || departure->target == id)) {
        m->ticket = departure->pending;
        m->state = DUO_LOADING;
        if ((m->ticket & 255) == DUO_NATIVE)
            m->arrival = departure->anchor;
        else if (duo_vote_load(m->ticket)) {
            if (departure->voted.ticket == m->ticket && departure->voted.host
                && departure->voted.wing)
                m->arrival = departure->voted;
            else {
                m->ticket = 0;
                m->state = DUO_RECOVER;
            }
        }
    } else {
        m->ticket = 0;
        m->state = DUO_RECOVER;
    }
    departure->check_spawn = duo_retry_load(m->ticket);
    departure->native_retry = departure->check_spawn && departure->anchor.ticket && departure->torn;
    departure->mismatch = 0;
    departure->accepted_at = departure->observe_at = departure->trial_at = 0;
    departure->voted = departure->trial = departure->spawn = (DuoArrival){0};
    departure->pending = 0;
    departure->target = 0;
    departure->eligible = false;
    departure->torn = false;
}

static inline bool duo_exchange(DuoDeparture *departure, DuoWire *m, const DuoWire *p,
                                uint64_t peer_epoch, bool same, bool matching, bool clear,
                                uint64_t now) {
    uint64_t gap = duo_silence(departure, now);
    if (m->state == DUO_LOBBY)
        return false;
    if (m->state == DUO_FLYING && departure->pending && departure->before == departure->local)
        return false;
    if (m->state == DUO_FLYING
        && (departure->interrupted || gap >= DUO_GRACE
            || (peer_epoch && peer_epoch != departure->other && !departure->pending)))
        m->state = DUO_RECOVER;
    if (m->state == DUO_RECOVER || !departure->confirmed || gap >= DUO_HICCUP)
        return false;
    /* During a retry the other copy can still be showing its old pause.
       Its previous ticket must not revoke our authorized new load. */
    if (!same || !peer_epoch || !clear)
        return false;
    if (duo_retry_load(m->ticket)) {
        if (m->ticket != p->ticket || !duo_spawn_equal(&m->arrival, &p->arrival)) {
            if (m->state == DUO_FLYING)
                m->state = DUO_RECOVER;
            return false;
        }
        /* One side may retry a second time before the other acknowledged
           READY. Neither was admitted, so go back to checking the spawn. */
        if (m->state == DUO_READY && peer_epoch != departure->other) {
            departure->other = 0;
            m->state = DUO_LOADING;
        }
    }
    if (p->state == DUO_RECOVER && (!p->ticket || p->ticket == m->ticket)) {
        if (!departure->pending)
            m->state = DUO_RECOVER;
        return false;
    }
    if (!matching || !p->ticket || p->ticket != m->ticket)
        return false;
    if (m->state == DUO_LOADING) {
        m->state = DUO_READY;
        departure->other = peer_epoch;
    }
    if (departure->other != peer_epoch) {
        m->state = DUO_RECOVER;
        return false;
    }
    if (m->state == DUO_READY && (p->state == DUO_READY || p->state == DUO_FLYING)) {
        m->state = DUO_FLYING;
        departure->settled = now;
    }
    return m->state == DUO_FLYING && p->state == DUO_FLYING;
}
#endif
