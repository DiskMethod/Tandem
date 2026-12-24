#ifndef TANDEM_WORLD_POPULATION_H
#define TANDEM_WORLD_POPULATION_H

/* The catalog is immutable and identical on both machines. The working
   set is private, ordered by first use in this service incarnation. No
   heap, lock or eviction in callbacks. A delayed packet or a dormant
   member cannot lose its tombstone because another body loaded.

   Reserve the worst case as zero-initialized storage, but only initialize,
   iterate and retire the touched prefix. The compact indices are NEVER
   published. Only the serialized campaign worker owns these accessors;
   collision/render threads retain the existing atomic receipt path. */
static struct {
    WTrack own[W_MAX];
    WRemote peer[W_MAX];
} w_storage;

static inline unsigned w_resident(unsigned i) {
    /* Caller has already resolved a valid immutable catalog address. Each
       index can allocate once per service, so used cannot exceed W_MAX. */
    unsigned id = ws.resident[i];
    if (!id) {
        unsigned n = ws.used++;
        ws.source[n] = (uint16_t)i;
        ws.resident[i] = (uint16_t)(n + 1);
        return n;
    }
    return id - 1;
}

static inline WTrack *w_track(unsigned i) {
    return w_storage.own + w_resident(i);
}

static inline WRemote *w_remote(unsigned i) {
    return w_storage.peer + w_resident(i);
}

/* A diagnostic or a read-only eligibility poll must not enroll a body. */
static inline const WTrack *w_cached(unsigned i) {
    static const WTrack absent = {0};
    unsigned id = i < W_MAX ? ws.resident[i] : 0;
    return id ? w_storage.own + id - 1 : &absent;
}

static inline const WRemote *w_received(unsigned i) {
    static const WRemote absent = {0};
    unsigned id = i < W_MAX ? ws.resident[i] : 0;
    return id ? w_storage.peer + id - 1 : &absent;
}

static inline unsigned w_catalog_index(const WTrack *track) {
    return ws.source[track - w_storage.own];
}

static void w_clear_service(void) {
    /* All three production call sites have already disarmed the lease.
       Clear the touched prefix before recycling the directory. */
    for (unsigned n = 0; n < ws.used; n++) {
        unsigned i = ws.source[n];
        if (atomic_load(w_protected + i))
            wc_write(i, 0, 0, 0);
    }
    memset(w_storage.own, 0, ws.used * sizeof(*w_storage.own));
    memset(w_storage.peer, 0, ws.used * sizeof(*w_storage.peer));
    memset(&ws, 0, sizeof ws);
}
#endif
