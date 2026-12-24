#ifndef TANDEM_TRANSPORT_OUTBOX_H
#define TANDEM_TRANSPORT_OUTBOX_H
#include "runtime/context.h"
#include "network/flow.h"
#include "pilot/movement/pose_wire.h"
#include "pilot/weapons/salvo.h"

/* Reliable events stay in FIFO order. Motion has a separate bounded queue:
   two recent pilot samples cover a 16 ms worker tick without replaying a
   backlog after a stall. Only the single consumer's pinned front payload
   can outlive the guard, so platform sends never block the game update. */
enum {
    TQ_DEPTH = 256,
    TQ_RESERVE = 32,
    TQ_INLINE = 2048,
    TQ_BULK = 32,
    TQ_LATEST = 2,
    TQ_VIEW = 80,
    TQ_HISTORY_MS = 24,
    TQ_SPRINT = 32
};

typedef struct {
    uint64_t room, epoch, at;
    uint32_t scene;
    int32_t mission;
    uint16_t len, kind;
    bool reliable;
} TcScope;

typedef struct {
    TcScope scope;
    _Alignas(16) uint8_t data[TQ_INLINE];
} TcEntry;

typedef struct {
    TcScope scope;
    _Alignas(16) uint8_t data[TQ_VIEW];
} TcLatest;

typedef struct {
    TcLatest first, last;
} TcPair;

typedef struct {
    TcScope scope;
    uint64_t peer;
    _Alignas(16) uint8_t data[TC_SMALL];
} TcSprint;

typedef struct {
    unsigned peak, wide, stalled, coalesced, stale, max_age;
} TcLoad;

typedef struct {
    TcEntry queue[TQ_DEPTH];
    _Alignas(16) uint8_t bulk[TQ_BULK][TC_LIMIT];
    TcPair latest[TQ_LATEST];
    TcSprint live[TQ_SPRINT];
    unsigned head, tail;
    unsigned in, out, allocated, freed;
    TcLoad load;
} TcOutbox;

_Static_assert(sizeof(CPose) <= TQ_VIEW && sizeof(CSalvo) <= TQ_INLINE && TC_SMALL <= TQ_INLINE
                   && TC_LIMIT >= TQ_INLINE,
               "outgoing payload tiers");
_Static_assert(sizeof(TcOutbox) <= 1100000, "outgoing storage budget");

static inline bool tc_push(TcOutbox *q, const Campaign *campaign, uint16_t kind, const void *data,
                           size_t len, bool reliable) {
    if (!campaign->linked || !campaign->room || !data || kind <= TC_HOLD
        || !tc_len(kind, len, reliable))
        return false;
    TcScope scope = {campaign->room,    campaign->epoch, campaign->now, campaign->scene,
                     campaign->mission, (uint16_t)len,   kind,          reliable};
    if (!reliable && campaign->peer_epoch && len <= TC_SMALL
        && (campaign->host ? (kind == TC_DRIVE || kind == TC_MOTION || kind == TC_ROSTER)
                           : kind == TC_DELIVERY)) {
        if (q->head - q->tail >= TQ_SPRINT) {
            ++q->tail;
            ++q->load.coalesced;
        }
        TcSprint *v = q->live + (q->head++ % TQ_SPRINT);
        v->scope = scope;
        v->peer = campaign->peer_epoch;
        memcpy(v->data, data, len);
        return true;
    }
    if (!reliable && len <= TQ_VIEW && (kind == CP_POSE || kind == CP_CAMERA)) {
        TcPair *p = &q->latest[kind == CP_CAMERA];
        const TcScope *s = &p->last.scope;
        if (s->len && s->room == scope.room && s->epoch == scope.epoch
            && s->mission == scope.mission && s->scene == scope.scene && scope.at > s->at
            && scope.at - s->at <= TQ_HISTORY_MS) {
            if (p->first.scope.len)
                q->load.coalesced++;
            p->first = p->last;
        } else if (s->len) {
            q->load.coalesced += 1u + !!p->first.scope.len;
            p->first.scope.len = 0;
        }
        p->last.scope = scope;
        memcpy(p->last.data, data, len);
        return true;
    }
    unsigned pending = q->in - q->out, big = q->allocated - q->freed;
    if (pending >= (reliable ? TQ_DEPTH : TQ_DEPTH - TQ_RESERVE)
        || (len > TQ_INLINE && big >= TQ_BULK))
        return false;
    TcEntry *e = &q->queue[q->in++ % TQ_DEPTH];
    e->scope = scope;
    if (len > TQ_INLINE) {
        memcpy(q->bulk[q->allocated++ % TQ_BULK], data, len);
        if (big + 1 > q->load.wide)
            q->load.wide = big + 1;
    } else
        memcpy(e->data, data, len);
    if (pending + 1 > q->load.peak)
        q->load.peak = pending + 1;
    return true;
}

static inline bool tc_usable(const Campaign *campaign, const TcScope *s, uint64_t now) {
    return campaign->linked && s->room == campaign->room && s->epoch == campaign->epoch
           && s->scene == campaign->scene && s->mission == campaign->mission && now >= s->at
           && now - s->at <= (s->reliable ? 1600u : 125u);
}

/* One producer and one consumer, copied while the ordinary guard is
   held. Do not pin a ring slot during a platform send. Skip frames
   that belong to a prior attempt even when our own scene hasn't moved. */
static inline bool tc_sprint(TcOutbox *q, const Campaign *campaign, TcSprint *out, uint64_t now,
                             unsigned *count) {
    while (*count && q->head != q->tail) {
        --*count;
        const TcSprint *v = q->live + (q->tail++ % TQ_SPRINT);
        if (campaign->host == (v->scope.kind == TC_DELIVERY) || campaign->peer_epoch != v->peer
            || !tc_usable(campaign, &v->scope, now)) {
            ++q->load.stale;
            continue;
        }
        *out = *v;
        if (now - v->scope.at > q->load.max_age)
            q->load.max_age = (unsigned)(now - v->scope.at);
        return true;
    }
    return false;
}

/* Copy before releasing the guard. The platform call must not keep a
   pointer to a slot that can be overwritten by the next game step. */
static inline unsigned tc_newest(TcOutbox *q, unsigned i, uint64_t now, TcLatest out[2]) {
    if (i >= TQ_LATEST || !q->latest[i].last.scope.len)
        return 0;
    TcPair *p = &q->latest[i];
    unsigned n = 0;
    if (p->first.scope.len) {
        if (now >= p->first.scope.at && now - p->first.scope.at <= TQ_HISTORY_MS)
            out[n++] = p->first;
        else
            q->load.coalesced++;
    }
    out[n++] = p->last;
    p->first.scope.len = p->last.scope.len = 0;
    return n;
}

/* Keep the consumer cursor fixed across a platform send. Producers
   cannot reuse the head or its independent large-payload slot. */
static inline const TcScope *tc_front(const TcOutbox *q, const uint8_t **data) {
    if (q->in == q->out)
        return NULL;
    const TcEntry *e = &q->queue[q->out % TQ_DEPTH];
    *data = e->scope.len > TQ_INLINE ? q->bulk[q->freed % TQ_BULK] : e->data;
    return &e->scope;
}

static inline bool tc_finish(TcOutbox *q, const TcScope *s, uint64_t now, bool attempted, bool ok) {
    if (!ok && attempted && s->reliable && now >= s->at && now - s->at < 210) {
        q->load.stalled++;
        return false;
    }
    if (s->len > TQ_INLINE)
        q->freed++;
    q->out++;
    return true;
}
#endif
