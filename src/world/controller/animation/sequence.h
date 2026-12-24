#ifndef TANDEM_STATION_SEQUENCE_H
#define TANDEM_STATION_SEQUENCE_H

/* Host polling cannot reliably see a one-engine-tick pulse. Remember the
   last actual graph entry across polls, scoped to THIS local incarnation.
   A same-row re-entry is a new choice. The queue's pending ordinal is not
   a commit. No counter from a peer is ever used to address local memory. */
typedef struct {
    uint64_t handle;
    unsigned revision, number;
    int32_t ordinal;
    uint64_t at;
    bool local;
} OGReceipt;

static inline bool og_recordable(bool pulse, bool prior, int32_t pending, int32_t before,
                                 int32_t after) {
    return pulse && after >= 0 && after < 4096 && (!prior || pending >= 0 || before != after);
}

static inline unsigned og_ticket(const OGReceipt *e, uint64_t handle, unsigned rev,
                                 int32_t ordinal) {
    return e->number && e->handle == handle && e->revision == rev && e->ordinal == ordinal
               ? e->number
               : 0;
}

static inline bool og_recent_choice(OGReceipt e, unsigned previous, uint64_t at) {
    /* At admission or while a script holds both AIs, AC6 may already
       have entered this exact action. Consume a local witness at most once,
       and only if it predates the identical instruction by <= 140ms. */
    return e.local && e.number && e.number != previous && at >= e.at && at - e.at <= 140;
}

static inline bool og_count(unsigned ticket, unsigned prior, bool pulse, bool last) {
    return ticket ? ticket != prior : (!last && pulse);
}
#endif
