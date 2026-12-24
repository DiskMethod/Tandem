#ifndef TANDEM_CAMPAIGN_GRAPH_H
#define TANDEM_CAMPAIGN_GRAPH_H
#include "pilot/pilot.h"
#include "pilot/streams/event_bus.h"

enum { CG_BODY, CG_PART, CG_MODEL, CG_MOUNT, CG_GROUPS };

enum {
    CG_PIECES = 46,
    CG_MODELS = 33,
    CG_MOUNTS = 11,
    CG_BANK = 1 + CG_PIECES + CG_MODELS * (1 + CG_MOUNTS),
    CG_LIST = 48,
    CG_QUEUE = 32,
    CG_TX = 4,
    CG_VISITS = 64
};

typedef struct {
    uint32_t ordinal; /* monotonic per observed entry, not a game row */
    uint32_t label;   /* matched against local authored state code */
    uint16_t state;
    uint8_t group, index, part, age4; /* periodic mount entry age, 4 ms units; never an edge */
    int16_t parameter;                /* normalized continuous direction, not an action ID */
} CAction;

_Static_assert(sizeof(CAction) == 16, "gesture wire");

enum { CG_PLAYOUT_MS = 360 };

typedef struct {
    uint32_t n;
    CAction change[CG_LIST];
} CPulse;

typedef struct {
    CPulse pulse;
    uint64_t due, at, sample;
    bool periodic;
} CQueued;

typedef struct {
    uint32_t mark;
    uint32_t count;
    int32_t row;
    uint32_t entry;
    uint64_t at;
    uint8_t edge;
    CAction sample;
} CCounter;

typedef struct {
    uint64_t reference, self_handle;
    uintptr_t self;
    CCounter tx[CG_BANK];
    CAction gait;
    uint64_t drift, last_probe, last_sample, view_from;
    uint32_t restored, episode;
    unsigned examined, diverged, realigned;
    unsigned body_reads, body_busy, body_delay;
    bool watching, frozen;
    uint32_t rx[CG_BANK], retired[CG_BANK];
    CQueued waiting[CG_QUEUE];
    CQueued unsent[CG_TX];
    CPulse staging;
    uint64_t staged_at;
    uint32_t staged_serial;
    unsigned count, serial, cursor, backlog, applied, refused, skipped, dropped;
    unsigned deferred, unstalled, unread, reposted, abandoned, uncertain, backpressure, aged_out;
} CGestures;

_Static_assert(CG_LIST <= 64 && CG_BANK <= UINT16_MAX, "bounded action scheduler");

static inline void cg_detach(CGestures *gestures) {
    memset(gestures->rx, 0, sizeof gestures->rx);
    memset(gestures->retired, 0, sizeof gestures->retired);
    gestures->count = gestures->cursor = gestures->staging.n = 0;
    gestures->gait = (CAction){0};
    gestures->drift = gestures->last_probe = gestures->last_sample = gestures->restored = 0;
    gestures->episode = 0;
    gestures->view_from = 0;
    gestures->watching = gestures->frozen = false;
    gestures->examined = gestures->diverged = gestures->realigned = 0;
    gestures->body_reads = gestures->body_busy = gestures->body_delay = 0;
}

/* Same seat, same gait and even the same map can survive a rescue.
   Only a different positive knockout number opens another opportunity.
   Toggling the camera or briefly losing it does not. */
static inline void cg_observe(CGestures *gestures, uint32_t episode, uint64_t now) {
    if (episode && episode != gestures->episode) {
        gestures->episode = episode;
        gestures->view_from = now;
        gestures->drift = gestures->last_probe = gestures->restored = 0;
    }
    if (!episode || !gestures->watching)
        gestures->drift = 0;
}

static inline int cg_lane(unsigned type, unsigned i, unsigned p) {
    if (type == CG_BODY && !i && !p)
        return 0;
    if (type == CG_PART && i < CG_PIECES && !p)
        return 1 + (int)i;
    if (i >= CG_MODELS || p >= CG_MOUNTS)
        return -1;
    int k = 1 + CG_PIECES + (int)i * (1 + CG_MOUNTS);
    if (type == CG_MODEL && !p)
        return k;
    return type == CG_MOUNT ? k + 1 + (int)p : -1;
}

static inline bool cg_validate(const void *body, size_t len) {
    if (!body || len < sizeof(uint32_t) || len > sizeof(CPulse))
        return false;
    const CPulse *p = body;
    if (!p->n || p->n > CG_LIST || len != sizeof(uint32_t) + sizeof(CAction) * p->n)
        return false;
    bool seen[CG_BANK] = {0};
    for (unsigned n = 0; n < p->n; n++) {
        const CAction *s = &p->change[n];
        int id = cg_lane(s->group, s->index, s->part);
        if (id < 0 || !s->ordinal || !s->label
            || (s->age4 && (s->group != CG_MOUNT || s->ordinal == 1)) || s->parameter == INT16_MIN
            || (id && s->parameter) || seen[id])
            return false;
        seen[id] = true;
    }
    return true;
}

void cg_capture(const Campaign *campaign, CGestures *gestures);
void cg_rebase(const Campaign *campaign, CGestures *gestures, const NrBus *bus);
bool cg_receive(const Campaign *campaign, CGestures *gestures, const TcHead *header,
                const void *packet, uint64_t due);
void cg_apply(const Campaign *campaign, CGestures *gestures, NrBus *bus, uint64_t generation);
#endif
