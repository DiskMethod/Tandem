#ifndef STATION_CONTACT_COVERAGE_H
#define STATION_CONTACT_COVERAGE_H

/* The room/map lease protects the identity of the pilots and the local
   mapper. It does not say which *bodies* the replica has already applied.
   Read one published, dated body receipt independently. One engine writer;
   readers never wait. A torn tuple, canceled room or stale source is stock. */
typedef struct {
    _Atomic(uint64_t) sample;
    atomic_uint sequence, revision;
} WCBody;

static WCBody wc_body[W_MAX];

static inline uint64_t wc_now(void) {
#if defined(_WIN32) && !defined(WORLD_TEST)
    extern uint64_t campaign_millis(void);
    return campaign_millis(); /* same time base as the motion sample */
#else
    return w_clock();
#endif
}

static bool wc_matches(unsigned i, uint64_t handle) {
    if (i >= W_MAX || !handle)
        return false;
    const WCBody *b = wc_body + i;
    unsigned seq = atomic_load(&b->sequence);
    if ((seq & 1) || atomic_load(w_protected + i) != handle)
        return false;
    uint64_t when = atomic_load(&b->sample);
    unsigned rev = atomic_load(&b->revision);
    return w_recent(wc_now(), when, W_AUTH_MS) && rev == atomic_load(&w_revision)
           && atomic_load(&w_live_lease) && atomic_load(&b->sequence) == seq;
}

static void wc_write(unsigned i, uint64_t handle, uint64_t sample, unsigned revision) {
    WCBody *b = wc_body + i;
    unsigned seq = atomic_load(&b->sequence);
    atomic_store(&b->sequence, seq + 1u);
    atomic_store(w_protected + i, handle);
    atomic_store(&b->sample, sample);
    atomic_store(&b->revision, revision);
    atomic_store(&b->sequence, seq + 2u);
}
#endif
