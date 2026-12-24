#ifndef TANDEM_LIBRARY_PROTOCOL_H
#define TANDEM_LIBRARY_PROTOCOL_H
#include "recovery/protocol.h"
#include "network/session/duo.h"
#include "network/flow.h"
#include "content/gameplay.h"

/* Local campaign service ABI. Never send a LibraryCard
   to a peer or interpret the remote pilot's slot number on this PC. */
enum { TL_MAGIC = 0x314c4354, TL_PAGE = 5, TL_NAME = 17, TL_WING = 36 };

enum {
    TL_LIST = 1,
    TL_PRIOR,
    TL_CREATE,
    TL_LINK,
    TL_SELECT,
    TL_BOUND,
    TL_ENTERED,
    TL_ADVANCE,
    TL_RELEASE,
    TL_RENAME,
    TL_DELETE,
    TL_SWITCH,
    TL_SOURCES
};

enum {
    TL_OK,
    TL_UNAVAILABLE,
    TL_ACCOUNT,
    TL_WRONG,
    TL_NO_DUO,
    TL_NO_SAVE,
    TL_DAMAGED,
    TL_PENDING,
    TL_DIFFERENT,
    TL_NO_ORIGINAL
};

enum {
    TL_LEGACY = 1,
    TL_INITIALIZED = 2,
    TL_STARTED = 4,
    TL_EMPTY = 8,
    TL_MISSING = 16,
    TL_CURRENT = 32,
    TL_UNFINISHED = 64,
    TL_REPEATED = 128,
    TL_PARTIAL = 256,
    TL_FOREIGN = 512,
    TL_GARAGE_READY = 1024, /* Local TL_SELECT response only; never authorizes a sortie. */
    TL_SWITCHING = 2048,
    TL_CAN_COPY = 1u << 17,
    TL_GAMEPLAY_SHIFT = 12, /* In card flags: the required gameplay. */
    TL_ACTIVE_SHIFT = 12,   /* In list flags: the active gameplay. */
    TL_INSTALLED_SHIFT = 14

};

/* TL_ENTERED and TL_ADVANCE use page for the observed destination. */
enum { TL_PLACE_UNKNOWN, TL_AT_GARAGE, TL_IN_STORY };

typedef struct {
    uint32_t magic, op;
    PointID session;
    uint64_t serial;
    uint8_t owner[32];
    PointID id;
    uint8_t mate[32], partner[32];
    char name[TL_NAME], wing[TL_WING];
    uint8_t pad[3];
    uint32_t page, mission;
    PointBook book;
    PointID proof;
} TlRequest;

typedef struct {
    PointID id;
    uint8_t mate[32];
    uint32_t slot, flags, cycle, clears, mission;
    char name[TL_NAME], wing[TL_WING], when[12];
    uint8_t pad[3];
    PointID origin;
} TlCard;

enum {
    TL_LOAD_AGAIN = 1,
    TL_HOST_AGAIN,
    TL_RECOVER_AGAIN,
    TL_REOPEN_AGAIN,
    TL_CREATE_AGAIN,
    TL_JOIN_AGAIN
};

typedef struct {
    uint32_t target, op;
    PointID id;
    uint8_t mate[32];
    char name[TL_NAME];
    uint8_t pad[7];
} TlTransition;

typedef struct {
    uint32_t magic, code;
    PointID session;
    uint64_t serial;
    uint32_t flags, page, total, count;
    PointID last, history[POINT_LIMIT];
    TlCard selected, cards[TL_PAGE];
    TlTransition resume;
    TlCard start;
} TlResponse;

_Static_assert(sizeof(TlRequest) == 256 && offsetof(TlRequest, book) == 208 && sizeof(TlCard) == 152
                   && offsetof(TlCard, name) == 68 && sizeof(TlTransition) == 80
                   && sizeof(TlResponse) == 1288 && offsetof(TlResponse, resume) == 1056
                   && offsetof(TlResponse, selected) == 144,
               "library mailbox");

static inline bool tl_name(const char name[TL_NAME]) {
    unsigned n = 0;
    for (; n < TL_NAME && name[n]; n++) {
        unsigned c = (unsigned char)name[n];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-'))
            return false;
    }
    if (!n || n == TL_NAME || name[0] == ' ' || name[n - 1] == ' ')
        return false;
    for (; n < TL_NAME; n++)
        if (name[n])
            return false;
    return true;
}

static inline unsigned tl_gameplay(const TlCard *card) {
    return (card->flags >> TL_GAMEPLAY_SHIFT) & 3u;
}

static inline bool tl_installed(const TlResponse *shelf, unsigned id) {
    return id == TD_ORIGINAL
           || (id < TD_GAMEPLAYS && (shelf->flags & (1u << (TL_INSTALLED_SHIFT + id))));
}

static inline bool tl_card(const TlCard *card) {
    return !point_empty(card->id) && card->slot && card->slot <= 9999 && tl_name(card->name)
           && memcmp(card->mate, (uint8_t[32]){0}, 32) && card->wing[0] && !card->wing[TL_WING - 1]
           && !card->when[11]
           && !(card->flags
                & ~(255u | TL_FOREIGN | TL_GARAGE_READY | TL_CAN_COPY | (3u << TL_GAMEPLAY_SHIFT)))
           && tl_gameplay(card) < TD_GAMEPLAYS
           && (!(card->flags & TL_CAN_COPY)
               || (tl_gameplay(card) == TD_ORIGINAL && (card->flags & TL_STARTED)
                   && !(card->flags & (TL_UNFINISHED | TL_FOREIGN | TL_MISSING))))
           && (point_empty(card->origin)
               || (td_accepts_original(tl_gameplay(card)) && !point_equal(card->origin, card->id)
                   && (card->flags & TL_STARTED)))
           && (!tl_gameplay(card) || !(card->flags & (TL_LEGACY | TL_FOREIGN)))
           && (!(card->flags & TL_GARAGE_READY)
               || ((card->flags & TL_STARTED) && (card->clears || card->cycle > 1)
                   && !(card->flags & (TL_MISSING | TL_FOREIGN | TL_UNFINISHED))))
           && (!(card->flags & TL_STARTED) || (card->flags & TL_INITIALIZED))
           && (!(card->flags & TL_EMPTY)
               || !(card->flags & (TL_LEGACY | TL_STARTED | TL_INITIALIZED | TL_MISSING)))
           && (!(card->flags & TL_FOREIGN)
               || (!(card->flags & (TL_EMPTY | TL_CURRENT | TL_MISSING)) && !card->clears
                   && !card->cycle && !card->mission))
           && card->clears <= TD_COUNT_CONTRACTS && card->cycle <= 10000;
}

static inline bool tl_catalog(const TlResponse *p) {
    if (p->total > 9999 || p->count > TL_PAGE || p->page > 9999 / TL_PAGE
        || p->page * TL_PAGE + p->count > p->total || (!!p->count != !!p->total)
        || (p->flags
            & ~(TL_LEGACY | TL_PARTIAL | TL_SWITCHING | TL_CAN_COPY | (3u << TL_ACTIVE_SHIFT)
                | (6u << TL_INSTALLED_SHIFT)))
        || ((p->flags >> TL_ACTIVE_SHIFT) & 3u) != TD_GAMEPLAY || !tl_installed(p, TD_GAMEPLAY))
        return false;
    const TlTransition *next = &p->resume;
    if (next->op
        && (next->op > TL_JOIN_AGAIN || next->target != TD_GAMEPLAY
            || (next->op <= TL_REOPEN_AGAIN
                && (!tl_card(&p->start) || tl_gameplay(&p->start) != next->target
                    || !point_equal(next->id, p->start.id)))
            || (next->op == TL_CREATE_AGAIN
                && (!tl_name(next->name)
                    || (!point_empty(next->id)
                        && (!td_accepts_original(next->target) || !tl_card(&p->start)
                            || !(p->start.flags & TL_CAN_COPY)
                            || !point_equal(next->id, p->start.id)))))
            || (next->op == TL_JOIN_AGAIN && !memcmp(next->mate, (uint8_t[32]){0}, 32))))
        return false;
    if (!point_empty(p->last)
        && (!tl_card(&p->selected) || (p->selected.flags & TL_FOREIGN)
            || !(p->selected.flags & TL_STARTED) || !point_equal(p->last, p->selected.id)))
        return false;
    for (unsigned i = 0; i < p->count; i++)
        if (!tl_card(p->cards + i))
            return false;
    return true;
}

/* Two small, disjoint messages. Rendezvous is private to two pilots who
   independently selected an existing campaign. An unaccepted invitation
   never carries a local slot or a path. Gameplay pulses run only over
   the already ticket-checked session. */
enum { TL_NEW = 1, TL_ADOPT, TL_RESUME, TL_BROWSE };

enum {
    TL_YES = 1,
    TL_RECORDED = 2,
    TL_READY = 4,
    TL_OCCUPIED = 8,
    TL_PAIRED = 16,
    TL_REJECT = 32,
    TL_HISTORY = 64,
    TL_PLAYING = 128
};

enum { TL_HELLO = 0x31484c54, TL_PACKET = 9, TL_SIGNAL = 0x31534c54 };

typedef struct {
    uint32_t magic, version;
    PointID id;
    uint64_t nonce, echo, room;
    uint32_t opened, priority;
} TlHello;

typedef struct {
    uint32_t magic, mode;
    PointID id;
    char name[TL_NAME];
    uint8_t flags, armed, recover, pad[4];
    PointID history[POINT_LIMIT];
    TDContentStamp content;
    PointID origin; /* Shared Original campaign ID for a copy. Never a local slot. */
} TlSignal;

_Static_assert(sizeof(TlHello) == 56 && offsetof(TlSignal, content) == 128
                   && sizeof(TlSignal) == 208,
               "campaign invitation protocol");

static inline bool tl_hello_shape(const TlHello *m) {
    return m->magic == TL_HELLO && (m->version >> 8) == (TC_VERSION >> 8) && !point_empty(m->id)
           && m->room && m->nonce && m->nonce != m->room && m->echo != m->nonce && m->opened
           && m->priority <= 1;
}

static inline bool tl_hello(const TlHello *m) {
    return m->version == TC_VERSION && tl_hello_shape(m);
}

static inline bool tl_leads(const TlHello *ours, const TlHello *theirs, uint64_t me,
                            uint64_t peer) {
    if (ours->priority != theirs->priority)
        return ours->priority > theirs->priority;
    if (ours->opened != theirs->opened)
        return ours->opened < theirs->opened;
    return me < peer;
}

static inline bool tl_valid_signal(const TlSignal *s) {
    if (s->magic != TL_SIGNAL || s->mode < TL_NEW || s->mode > TL_RESUME || !tl_name(s->name)
        || point_empty(s->id) || memcmp(s->pad, (uint8_t[4]){0}, sizeof s->pad))
        return false;
    unsigned f = s->flags;
    bool copy = !point_empty(s->origin);
    if (copy
        && (s->mode != TL_NEW || point_equal(s->id, s->origin)
            || ((f & TL_HISTORY) && (point_empty(s->history[0]) || !point_empty(s->history[1])))))
        return false;
    if (s->armed > 1 || s->recover > 1 || (s->armed && !(f & TL_PAIRED))
        || (s->recover && s->mode != TL_RESUME) || ((f & TL_PLAYING) && !(f & TL_PAIRED))
        || ((f & (TL_PAIRED | TL_OCCUPIED)) && !(f & TL_READY))
        || ((f & TL_READY) && !(f & TL_RECORDED)) || ((f & TL_RECORDED) && !(f & TL_YES))
        || ((f & TL_HISTORY) && ((s->mode != TL_ADOPT && !copy) || !(f & TL_YES))))
        return false;
    for (unsigned i = 0; i < POINT_LIMIT; i++)
        if (!point_empty(s->history[i])
            && (!(f & TL_HISTORY) || (i && point_empty(s->history[i - 1]))))
            return false;
    return true;
}

static inline bool tl_same_choice(const TlSignal *a, const TlSignal *b) {
    /* A returning pilot may have set a different local display name.
       Creation still requires both pilots to agree to the original name. */
    return !point_empty(a->id) && point_equal(a->id, b->id) && a->mode == b->mode
           && point_equal(a->origin, b->origin)
           && (a->mode == TL_RESUME || !memcmp(a->name, b->name, TL_NAME));
}

/* Equality of two unknown stamps is not compatibility with THIS executable. */
static inline bool tl_same(const TlSignal *a, const TlSignal *b) {
    return tl_same_choice(a, b) && td_compatibility(&a->content) == TD_COMPATIBLE
           && td_compatibility(&b->content) == TD_COMPATIBLE;
}

static inline bool tl_prior_joint(const PointID *ours, const PointID *theirs, PointID *proof) {
    *proof = (PointID){0};
    if (point_empty(ours[0]) || point_empty(theirs[0]))
        return point_empty(ours[0]) && point_empty(theirs[0]);
    for (unsigned i = 0; i < POINT_LIMIT && !point_empty(ours[i]); i++)
        for (unsigned j = 0; j < POINT_LIMIT && !point_empty(theirs[j]); j++)
            if (point_equal(ours[i], theirs[j])) {
                *proof = ours[i];
                return true;
            }
    return false;
}
#endif
