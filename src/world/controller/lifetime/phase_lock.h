#ifndef TANDEM_STATION_PHASE_LOCK_H
#define TANDEM_STATION_PHASE_LOCK_H
#include <stdatomic.h>

typedef struct {
    unsigned usec, expected;
    uint32_t row;
    int32_t clip;
    uint64_t tick;
} OFRequest;

typedef struct {
    atomic_uint_fast64_t consumed;
    atomic_uint applied, restored, unsafe, rejected, added;
    atomic_uint_fast64_t disabled;
} OFMeter;

/* One locally observed part entry; on the receiving side "native" is
   the next expected LOCAL entry count, not the network sequence. */
typedef struct {
    uint64_t when;
    uint32_t lane, stamp, entry, native, life;
} OFMark;

/* signed time error is NOT permission to play an action. The caller
   must prove the native action already runs on both sides, with a matching
   instance. No event skipping, clock seeks or negative time. */
typedef struct {
    uint64_t at, source, observed, period;
    uint32_t token, spent;
    int32_t here, there;
    bool advancing;
} OFTracker;

enum { OF_LIMIT_US = 115000, OF_DEAD_MS = 3, OF_MAX_MS = 130 };

/* 'source' follows only the sender's monotone clock. 'age' estimates the
   age on the receiving machine. Never subtract unrelated system uptimes.
   Neither value can prolong a lease. */
static inline unsigned of_trim(OFTracker *state, uint64_t now, uint64_t source, unsigned age,
                               unsigned token, int32_t local, int32_t remote, unsigned frame_us) {
    if (!token || !now || !source || age > 115 || frame_us < 4000 || frame_us > 40000 || local < 0
        || remote < 0 || local > 1200 || remote > 1350)
        return 0;
    OFTracker prior = *state;
    if (now <= prior.at || source < prior.source)
        return 0;
    bool same = token == prior.token;
    bool fresh = source != prior.source;
    if (!fresh && (!same || remote != prior.there))
        return 0;
    uint64_t window = prior.period;
    unsigned spent = prior.spent;
    if (!window || now - window >= 1600) {
        window = now;
        spent = 0;
    }
    *state = (OFTracker){.at = now,
                         .source = source,
                         .token = token,
                         .here = local,
                         .there = remote,
                         .period = window,
                         .spent = spent,
                         .observed = fresh ? now : prior.observed};
    if (!same || now - prior.at > 65 || source - prior.source > 65 || spent >= OF_LIMIT_US)
        return 0;
    int local_step = local - prior.here, remote_step = remote - prior.there;
    int real = (int)(now - prior.at), transit = (int)(source - prior.source);
    /* Don't mistake a stopped, reset or time-dilated clock for network delay.
       Cover the intervals between slower source frames only after velocity
       has been observed. Never coast longer than 48 ms on a single sample. */
    if (fresh)
        state->advancing = remote_step > 0 && remote_step * 4 >= transit * 3 - 8
                           && remote_step * 4 <= transit * 5 + 8;
    else
        state->advancing = prior.advancing && now - prior.observed <= 48;
    int distance = remote - local + (int)age;
    if (!state->advancing || local_step <= 0 || distance <= OF_DEAD_MS || distance > OF_MAX_MS
        || local_step * 4 < real * 3 - 8 || local_step * 4 > real * 5 + 8)
        return 0;
    unsigned remaining = OF_LIMIT_US - spent;
    unsigned grant = (unsigned)(distance - OF_DEAD_MS) * 1000u;
    unsigned cap = frame_us * 15u / 100u;
    if (grant > cap)
        grant = cap;
    if (grant > remaining)
        grant = remaining;
    state->spent += grant;
    return grant;
}
#endif
