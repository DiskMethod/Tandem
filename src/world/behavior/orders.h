#ifndef TANDEM_WORLD_ORDERS_H
#define TANDEM_WORLD_ORDERS_H
#include "runtime/context.h"
#include <stdatomic.h>

/* Local-only typed orders. No subject, placement, verb, route ID,
   duration, actor identity or function pointer crosses the link. */
enum {
    WO_AI = 1,
    WO_END = 4,
    WO_SHOW = 5,
    WO_POINT = 18,
    WO_ALLOW = 29,
    WO_DEFAULT = 35,
    WO_PATROL = 49,
    WO_FADE = 1033
};

typedef struct {
    uint16_t placement, subject, verb, value;
    uint32_t duration; /* exact scalar bits: seconds for fade, radius for event point */
} WOrder;

typedef struct {
    uintptr_t bank, region, data, row;
    float target[8]; /* local point, rotation and radius, never transmitted */
} WPointSeal;

typedef struct {
    uintptr_t actor, slot, module, data, registration;
    uintptr_t control, command, policy, logic;
    uintptr_t cache, plan, steering, service;
    WPointSeal point;
    uint64_t handle;
    uint32_t observed, accepted;
    bool sampled;
} WOrderOwner;

typedef struct {
    const _Atomic(uint64_t) *live, *last;
    const _Atomic(unsigned) *writers;
    uint64_t token, serial;
} WOrderPermit;

static inline bool order_current(const WOrderPermit *p) {
    return p && p->live && p->last && p->writers && p->token && (p->serial >> 16) == p->token
           && (p->serial & 65535) && !atomic_load(p->writers) && atomic_load(p->live) == p->token
           && atomic_load(p->last) == p->serial;
}

enum WOrderStatus {
    WO_WAIT,
    WO_ABSENT,
    WO_LOADING,
    WO_UNBOUND,
    WO_DENIED,
    WO_RETIRED,
    WO_MATCH,
    WO_DIFFERENT,
    WO_SENT
};
/* Only story's live engine tick after a real local command. Passing
   NULL permit always means observe only. Receipt is a fresh read on a
   subsequent tick, NEVER just the return from a native setter. */
enum WOrderStatus world_order(const Campaign *campaign, const WOrder *order, WOrderOwner *owner,
                              const WOrderPermit *permit);
#endif
