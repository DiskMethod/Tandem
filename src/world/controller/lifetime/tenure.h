#ifndef TANDEM_STATION_TENURE_H
#define TANDEM_STATION_TENURE_H

/* A controller seat is a local map ordinal, not an owner. Its
   next occupant may be another AC, another enemy or a replacement on
   restart. A failed scoped restore belongs to the native graph object
   that saw it. Withdrawing interest, refreshing a lease or seeing a new
   remote life is not a new native object. Only the serial campaign
   thread admits a new identity; workers only receive the ticket. */
typedef struct {
    uintptr_t actor, act;
    uint64_t handle, number;
} OJTenure;

static inline uint64_t oj_admit(OJTenure *last, const WRef *actor_ref) {
    if (!actor_ref->actor || !actor_ref->act || !actor_ref->handle
        || (uint32_t)actor_ref->handle == UINT32_MAX)
        return 0;
    if (last->handle == actor_ref->handle && last->actor == actor_ref->actor
        && last->act == actor_ref->act)
        return last->number;
    if (last->number == UINT64_MAX)
        return 0;
    *last = (OJTenure){actor_ref->actor, actor_ref->act, actor_ref->handle, last->number + 1};
    return last->number;
}

/* A late return from a previous occupant must not lift a later stop.
   Never repair a conflicting property by writing through an old pointer. */
static inline bool oj_allowed(const atomic_uint_fast64_t *stop, uint64_t ticket) {
    return ticket && atomic_load_explicit(stop, memory_order_acquire) < ticket;
}

static inline void oj_stop(atomic_uint_fast64_t *stop, uint64_t ticket) {
    uint_fast64_t prior = atomic_load_explicit(stop, memory_order_relaxed);
    while (prior < ticket
           && !atomic_compare_exchange_strong_explicit(stop, &prior, ticket, memory_order_release,
                                                       memory_order_relaxed)) {
    }
}
#endif
