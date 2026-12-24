#ifndef TANDEM_LIBRARY_PORT_H
#define TANDEM_LIBRARY_PORT_H
#include <stdatomic.h>
#include "library/protocol.h"
#include "content/profile_choice.h"
#include "campaign/progress/capture.h"

/* Single producer (campaign coordinator) and single consumer (local
   storage worker). The ABI is existing value requests, not OS handles.
   Lifetime: configure once before either worker, then immutable identity.
   Busy means try on the next tick, not wait on a render or game thread. */
enum { TL_PORT_IDLE, TL_PORT_WAITING, TL_PORT_SERVED };

typedef struct {
    StoryCapture story;
    PointID campaign;
    uint64_t generation, sampled, since;
    uint32_t slot;
} TlReturn;

typedef struct {
    TDContentStamp trusted;
    PointID session;
    uint8_t member[32], local[32];
    atomic_uint phase;
    TlRequest request;
    TlResponse response;
    atomic_bool exchanging;
    atomic_uint_fast64_t sample_number;
    TlReturn latest;
} TlPort;

/* A one-value handoff. Contention drops a sample rather than stalling
   the coordinator (or keeping a previously valid one across a gap). */
static inline void tl_observe_return(TlPort *p, PointID id, uint32_t slot,
                                     const StoryCapture *story, uint64_t tick) {
    uint64_t next = atomic_fetch_add_explicit(&p->sample_number, 1, memory_order_acq_rel) + 1;
    if (!story || !tick || point_empty(id) || !slot || slot > 9999
        || atomic_exchange_explicit(&p->exchanging, true, memory_order_acquire))
        return;
    const TlReturn *last = &p->latest;
    bool same = last->since && last->generation + 1 == next && last->slot == slot
                && tick >= last->sampled && tick - last->sampled <= 750
                && point_equal(last->campaign, id) && story_same_capture(&last->story, story);
    p->latest = (TlReturn){*story, id, next, tick, same ? last->since : next, slot};
    atomic_store_explicit(&p->exchanging, false, memory_order_release);
}

static inline bool tl_read_return(TlPort *p, uint64_t now, TlReturn *r) {
    if (!p || !r || atomic_exchange_explicit(&p->exchanging, true, memory_order_acquire))
        return false;
    TlReturn copy = p->latest;
    uint64_t current = atomic_load_explicit(&p->sample_number, memory_order_acquire);
    atomic_store_explicit(&p->exchanging, false, memory_order_release);
    if (!current || current != copy.generation || !copy.sampled || now < copy.sampled
        || now - copy.sampled > 750)
        return false;
    *r = copy;
    return true;
}

static inline bool tl_submit(TlPort *p, const TlRequest *request) {
    if (!p || !request || !request->serial || !point_equal(request->session, p->session)
        || memcmp(request->owner, p->local, 32))
        return false;
    unsigned state = atomic_load_explicit(&p->phase, memory_order_acquire);
    if (state == TL_PORT_SERVED && p->response.serial < request->serial) {
        /* A late reply cannot be credited to the subsequent operation. */
        atomic_store_explicit(&p->phase, TL_PORT_IDLE, memory_order_release);
        state = TL_PORT_IDLE;
    }
    if (state != TL_PORT_IDLE)
        return false;
    p->request = *request;
    atomic_store_explicit(&p->phase, TL_PORT_WAITING, memory_order_release);
    return true;
}

static inline bool tl_collect(TlPort *p, TlResponse *reply) {
    if (!p || !reply || atomic_load_explicit(&p->phase, memory_order_acquire) != TL_PORT_SERVED)
        return false;
    *reply = p->response;
    atomic_store_explicit(&p->phase, TL_PORT_IDLE, memory_order_release);
    return true;
}
#endif
