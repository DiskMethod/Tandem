#ifndef TANDEM_PAIR_POINTS_H
#define TANDEM_PAIR_POINTS_H
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <stddef.h>
#include "content/profile.h"

/* Campaign recovery protocol. Only PointWire is
   sent. A peer never selects a profile, supplies a path, sends file
   bytes, or executes a launcher operation on the other computer. */
enum { POINT_KIND = 95, POINT_MAGIC = 0x38504454, POINT_LIMIT = 5 };

enum {
    PR_REST = 1,
    PR_GARAGE = 2,
    PR_BOOKS = 4,
    PR_HOST = 8,
    PR_AWAY = 16,
    PR_WRITING = 32,
    PR_LIST = 64,
    PR_CAPPED_TURN = 128,
    PR_AFTER_CLEAR = 256,
    PR_CHAIN = 512
}; /* launcher-local observations, not transmitted */

enum {
    PW_REST = 1,
    PW_GARAGE = 2,
    PW_CAPTURE = 4,
    PW_LOCKED = 8,
    PW_READY = 16,
    PW_AWAY = 32,
    PW_LIST = 64,
    PW_DAMAGED = 128
};

/* 1-based proof in THIS packet's history. Never index the other pilot's
   rows by this number; only the complete 128-bit receipt is comparable. */
enum {
    PW_RECHECK = 256,
    PW_PROOF_SHIFT = 9,
    PW_PROOF = 7u << PW_PROOF_SHIFT,
    PW_STEADY = 1u << 12,
    PW_RETRACTED = 1u << 13
};

enum { PO_NONE, PO_VOTE, PO_CANCEL };

enum {
    P_WAIT,
    P_TITLE,
    P_SETTLE,
    P_SAVE,
    P_SAFE,
    P_DIFFER,
    P_NO_FILE,
    P_UNAVAILABLE,
    P_VOTE,
    P_INVITE,
    P_CONFLICT,
    P_LOCK,
    P_EXIT,
    P_BAD_COPY,
    P_BUSY,
    P_NO_JOURNAL,
    P_CHANGED,
    P_RECHECK,
    P_LOADED,
    P_ADVANCED,
    P_DAMAGED,
    P_UNPAIRED,
    P_RETRACTED
};

/* Private display states only. Neither the mailbox nor a peer can
   assert these. The launcher response ceiling remains P_RETRACTED. */
enum { P_LOCAL_QUIET = P_RETRACTED + 1, P_PEER_QUIET, P_REVIEW_INTERRUPTED };

/* The pilots may agree to miss a new backup. That is different from
   ignoring a conflict, a damaged copy or a restore already in progress. */
static inline bool point_blocks_sortie(unsigned code) {
    switch (code) {
        case P_DIFFER:
        case P_VOTE:
        case P_INVITE:
        case P_CONFLICT:
        case P_LOCK:
        case P_EXIT:
        case P_BAD_COPY:
        case P_RECHECK:
        case P_DAMAGED:
        case P_UNPAIRED:
        case P_RETRACTED:
        case P_REVIEW_INTERRUPTED:
            return true;
        default:
            return false;
    }
}

enum { PV_CHOOSE = 1, PV_CANCEL = 2, PV_PROTECTED = 4, PV_EXIT = 8, PV_CURRENT = 16 };

typedef struct {
    uint8_t b[16];
} PointID;

typedef struct {
    uint64_t cleared, locked, available;
    uint32_t chapter, cycle;
} PointBook;

typedef struct {
    uint64_t room, serial, echo;
    PointBook book;
    PointID salt, pending, history[POINT_LIMIT], choice;
    uint64_t ballot, ack;
    uint32_t magic, flags;
    uint64_t applied, partner; /* local/expected restore round, only with a proof row */
} PointWire;

typedef struct {
    uint32_t magic, flags;
    PointID session;
    uint8_t owner[32], partner[32];
    uint64_t room, serial, command;
    uint32_t action, leg; /* admitted automatic successor, local mailbox only */
    PointID target;
    PointBook book;
    PointWire peer;
    uint64_t credited;
    PointID campaign; /* local launcher binding, not in PointWire */
} PointRequest;

typedef struct {
    PointID id;
    uint32_t count;
    char when[16];
    uint16_t cycle;
    uint8_t last, pad;
} PointRow;

_Static_assert(sizeof(PointRow) == 40 && offsetof(PointRow, last) == 38, "display metadata");

typedef struct {
    uint32_t flags, count, current, listed; /* 1-based common row with a mission-list witness */
    PointID mine, other;
    PointRow rows[POINT_LIMIT];
} PointDisplay;

typedef struct {
    uint32_t magic, code;
    PointID session;
    uint64_t room, serial, command;
    PointWire wire;
    PointDisplay ui;
} PointResponse;

/* Private presentation only. These fields are never in the mailbox or
   wire packet. The controller decides when a status is stable to announce. */
enum { POINT_CAPTION = 160 };

typedef struct {
    PointDisplay ui;
    uint32_t code, advice;
    uint64_t saved_at;
    char title[POINT_LIMIT][POINT_CAPTION];
} PointPanel;

_Static_assert(sizeof(PointWire) == 224 && offsetof(PointWire, magic) == 200
                   && offsetof(PointWire, applied) == 208 && sizeof(PointRequest) == 416
                   && offsetof(PointRequest, campaign) == 400 && offsetof(PointRequest, peer) == 168
                   && offsetof(PointRequest, credited) == 392 && sizeof(PointResponse) == 520
                   && offsetof(PointResponse, ui) == 272 && offsetof(PointDisplay, rows) == 48,
               "paired recovery ABI");

static inline bool point_equal(PointID a, PointID b) {
    return !memcmp(a.b, b.b, sizeof a.b);
}

static inline bool point_empty(PointID a) {
    return point_equal(a, (PointID){0});
}

static inline int point_slot(const PointDisplay *v, PointID id) {
    if (!point_empty(id) && v && v->count <= POINT_LIMIT)
        for (unsigned i = 0; i < v->count; i++)
            if (point_equal(v->rows[i].id, id))
                return (int)i;
    return -1;
}

static inline bool point_wire(const PointWire *p, uint64_t room) {
    if (!p || !room || p->magic != POINT_MAGIC || p->room != room || !p->serial
        || (p->flags & ~(255u | PW_RECHECK | PW_PROOF | PW_STEADY | PW_RETRACTED)))
        return false;
    if ((p->flags & PW_RETRACTED)
        && (p->flags != (PW_REST | PW_GARAGE | PW_CAPTURE | PW_RETRACTED) || !point_empty(p->salt)
            || !point_empty(p->pending) || !point_empty(p->choice)))
        return false;
    unsigned proof = (p->flags & PW_PROOF) >> PW_PROOF_SHIFT;
    if (!proof ? (p->applied || p->partner)
               : (!p->applied || p->applied == p->partner
                  || (!p->partner && !(p->flags & PW_RECHECK))))
        return false;
    if ((p->flags & PW_STEADY) && (proof || (p->flags & PW_RECHECK) || point_empty(p->history[0])))
        return false;
    if ((proof || (p->flags & (PW_RECHECK | PW_STEADY)))
        && (!(p->flags & PW_CAPTURE) || (p->flags & PW_DAMAGED) || !point_empty(p->salt)
            || !point_empty(p->pending) || !point_empty(p->choice) || proof > POINT_LIMIT
            || (proof && point_empty(p->history[proof - 1]))))
        return false;
    if ((p->flags & PW_DAMAGED)
        && (!(p->flags & PW_CAPTURE) || !point_empty(p->salt) || !point_empty(p->pending)
            || !point_empty(p->choice)))
        return false;
    if ((p->flags & PW_LIST) && (!(p->flags & PW_CAPTURE) || !p->book.available))
        return false;
    if ((p->flags & PW_AWAY) && (p->flags & PW_REST))
        return false;
    if ((p->flags & PW_GARAGE) && !(p->flags & PW_REST))
        return false;
    if ((p->flags & PW_CAPTURE) && !(p->flags & PW_GARAGE))
        return false;
    if (!(p->flags & PW_CAPTURE) && !point_empty(p->salt))
        return false;
    if ((p->flags & PW_READY) && !(p->flags & PW_LOCKED))
        return false;
    if ((p->flags & PW_LOCKED) && !p->ack)
        return false;
    const PointBook *book = &p->book;
    if (book->cycle > 10000
        || ((book->cleared | book->locked | book->available) & ~TD_PROGRESS_MASK)
        || (book->available & (book->cleared | book->locked)))
        return false;
    if ((p->flags & PW_GARAGE)
            ? (!book->cycle || !(book->available | book->cleared))
            : !!(book->available | book->cleared | book->locked | book->chapter | book->cycle))
        return false;
    bool selected = false;
    for (unsigned i = 0; i < POINT_LIMIT; i++) {
        if (point_empty(p->history[i]))
            continue;
        if (point_equal(p->history[i], p->pending))
            return false;
        for (unsigned j = 0; j < i; j++)
            if (point_equal(p->history[i], p->history[j]))
                return false;
        if (point_equal(p->history[i], p->choice))
            selected = true;
    }
    return point_empty(p->choice) ? !(p->ballot | p->ack)
                                  : (selected && p->ballot && (p->flags & PW_REST));
}
#endif
