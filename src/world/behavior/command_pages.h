#ifndef TANDEM_COMMAND_PAGES_H
#define TANDEM_COMMAND_PAGES_H

/* The selector, graph, attack and motion callbacks are independently
   scheduled by AC6. Neither moving an actor nor copying a planner
   receipt should hand its AI back to the local game for a frame.
   One campaign writer; readers never wait on a native actor update.

   The LOW half is the received serial. The high half is a local
   publication number, not a freshness observation. The two halves
   change as one. Zero withdraws permission without touching readers.
   A slot is writable only when it has zero readers and isn't current.
   An old reader may still hold the previous page across revocation. */
enum { OD_PAGES = 3, OD_WRITING = 1u << 30 };

_Static_assert(sizeof(((ODDock *)0)->pins) / sizeof(atomic_uint) == OD_PAGES
                   && sizeof(((ODDock *)0)->alternate) / sizeof(ODLease) + 1 == OD_PAGES,
               "command pages");

static inline uint32_t od_number(const ODDock *dock) {
    return (uint32_t)atomic_load_explicit(&dock->serial, memory_order_acquire);
}

static inline ODLease *od_page(ODDock *dock, unsigned index) {
    return index ? dock->alternate + index - 1 : &dock->lease;
}

static inline unsigned od_page_for(uint64_t ticket) {
    return (unsigned)(ticket >> 32) % OD_PAGES;
}

static bool od_post(ODDock *dock, const ODLease *lease) {
    uint_fast64_t prior = atomic_load_explicit(&dock->serial, memory_order_acquire);
    if (!lease->serial || lease->revision != atomic_load(&w_revision) || !atomic_load(&w_live_lease)
        || !atomic_load(&od.ready))
        return false;
    for (unsigned visit = 0; visit < OD_PAGES; visit++) {
        if (!++dock->publication)
            ++dock->publication;
        unsigned index = dock->publication % OD_PAGES;
        if (prior && index == od_page_for(prior))
            continue;
        unsigned empty = 0;
        if (!atomic_compare_exchange_strong_explicit(&dock->pins[index], &empty, OD_WRITING,
                                                     memory_order_acquire, memory_order_relaxed))
            continue;
        *od_page(dock, index) = *lease;
        atomic_store_explicit(&dock->pins[index], 0, memory_order_release);
        uint_fast64_t next = ((uint_fast64_t)dock->publication << 32) | lease->serial;
        if (lease->revision != atomic_load(&w_revision) || !atomic_load(&od.ready)
            || !atomic_load(&w_live_lease)
            || !atomic_compare_exchange_strong_explicit(&dock->serial, &prior, next,
                                                        memory_order_release, memory_order_relaxed))
            return false;
        if ((uint32_t)prior != lease->serial)
            atomic_fetch_add(&dock->issued, 1);
        return true;
    }
    atomic_fetch_add(&dock->conflict, 1);
    return false; /* do not disturb, refresh or extend the last page */
}

static bool od_load(ODDock *dock, ODLease *out) {
    if (!dock || !atomic_load_explicit(&od.ready, memory_order_acquire)
        || !atomic_load(&w_live_lease))
        return false;
    for (unsigned visit = 0; visit < 4; visit++) {
        uint_fast64_t token = atomic_load_explicit(&dock->serial, memory_order_acquire);
        if (!(uint32_t)token)
            return false;
        unsigned page = od_page_for(token);
        unsigned readers = atomic_load_explicit(&dock->pins[page], memory_order_relaxed);
        if (readers >= OD_WRITING - 1
            || !atomic_compare_exchange_strong_explicit(&dock->pins[page], &readers, readers + 1,
                                                        memory_order_acquire, memory_order_relaxed))
            continue;
        bool current = atomic_load_explicit(&dock->serial, memory_order_acquire) == token;
        if (current)
            *out = *od_page(dock, page);
        atomic_fetch_sub_explicit(&dock->pins[page], 1, memory_order_release);
        if (!current || atomic_load_explicit(&dock->serial, memory_order_acquire) != token)
            continue;
        return out->serial == (uint32_t)token && out->revision == atomic_load(&w_revision)
               && atomic_load(&od.ready) && atomic_load(&w_live_lease) && w_clock() < out->expires;
    }
    atomic_fetch_add(&dock->conflict, 1);
    return false;
}
#endif
