#ifndef TANDEM_MEETING_H
#define TANDEM_MEETING_H
#include <stdbool.h>
#include <stdint.h>

/* Only for coordinating presentation. Never use a remote clock to
   extend an authority lease, a live entity, a save or a deadline.
   HOLD already asks for the peer's time (FRAME header) and echoes
   our send instant. Select the shortest recent round trip. */
enum { SYNC_WINDOW = 16, SYNC_FRESH = 6000, SYNC_MAX_RTT = 480, SYNC_HORIZON = 700 };

typedef struct {
    uint64_t at;
    int64_t shift;
    uint32_t rtt;
} TcMoment;

typedef struct {
    uint64_t room, sent[4];
    TcMoment samples[SYNC_WINDOW];
    unsigned ask, next;
    uint32_t rtt_q8, echoes, total_ms, peak_ms;
    bool measured;
} TcClock;

static inline void tc_ask(TcClock *t, uint64_t room, uint64_t now) {
    if (!room || !now)
        return;
    if (room != t->room)
        *t = (TcClock){.room = room};
    t->sent[t->ask++ % 4] = now;
}

static inline bool tc_answer(TcClock *t, uint64_t room, uint64_t start, uint64_t remote,
                             uint64_t now) {
    if (!room || t->room != room || !start || !remote || start > now || now - start >= 5000
        || now > (uint64_t)INT64_MAX / 2 || remote > (uint64_t)INT64_MAX / 2)
        return false;
    unsigned i = 0;
    while (i < 4 && t->sent[i] != start)
        i++;
    if (i == 4)
        return false;
    t->sent[i] = 0;
    uint32_t elapsed = (uint32_t)(now - start);
    /* Report even a slow matched response. Keep submillisecond precision
       through the EWMA: repeated integer division masked small changes.
       Outliers remain ineligible for presentation, as before. */
    t->rtt_q8 = t->measured ? (7 * t->rtt_q8 + elapsed * 256 + 4) / 8 : elapsed * 256;
    t->measured = true;
    t->echoes++;
    t->total_ms += elapsed;
    if (t->peak_ms < elapsed)
        t->peak_ms = elapsed;
    if (elapsed > SYNC_MAX_RTT)
        return false;
    int64_t delta = (int64_t)remote - (int64_t)(start + elapsed / 2);
    t->samples[t->next++ % SYNC_WINDOW] = (TcMoment){now, delta, elapsed};
    return true;
}

static inline bool tc_time_ok(TcMoment m, uint64_t now) {
    return m.at && now >= m.at && now - m.at <= SYNC_FRESH && m.rtt <= SYNC_MAX_RTT;
}

static inline TcMoment tc_clock(const TcClock *t, uint64_t room, uint64_t now, bool host) {
    TcMoment best = {0};
    if (room && room == t->room)
        for (unsigned i = 0; i < SYNC_WINDOW; i++) {
            TcMoment m = t->samples[i];
            if (tc_time_ok(m, now)
                && (!best.at || m.rtt < best.rtt || (m.rtt == best.rtt && m.at > best.at)))
                best = m;
        }
    if (host)
        best.shift = 0;
    return best;
}

/* A wing advertises 1 on its own observed cue. The host returns the low
   16 bits of a near-future instant only after mutual echo. 0 means
   immediate. No received value can postpone a local release >700 ms. */
static inline uint16_t tc_presentation(TcMoment clock, uint64_t now) {
    if (!tc_time_ok(clock, now))
        return 0;
    unsigned lead = 120 + clock.rtt + clock.rtt / 2;
    uint16_t at = (uint16_t)(now + (lead > SYNC_HORIZON - 2 ? SYNC_HORIZON - 2 : lead));
    return at < 2 ? 2 : at;
}

static inline unsigned tc_remaining(TcMoment clock, uint64_t now, uint16_t at) {
    if (at < 2 || !tc_time_ok(clock, now))
        return 0;
    uint16_t left = (uint16_t)(at - (uint16_t)(now + (uint64_t)clock.shift));
    return left <= SYNC_HORIZON ? left : 0;
}

/* Diagnostics only. A late arrival releases immediately but its lateness
   must not masquerade as perfect sync in a two-sided report. */
static inline uint64_t tc_due(TcMoment clock, uint64_t now, uint16_t at, uint64_t local) {
    if (at < 2 || !tc_time_ok(clock, now))
        return 0;
    uint16_t elapsed = (uint16_t)((uint16_t)(now + (uint64_t)clock.shift) - at);
    if (elapsed <= 1500 && local > elapsed)
        return local - elapsed;
    unsigned wait = tc_remaining(clock, now, at);
    return wait ? local + wait : 0;
}

static inline int tc_slip(uint64_t dispatched, uint64_t expected) {
    return !expected || dispatched < expected || dispatched - expected > 5000
               ? -1
               : (int)(dispatched - expected);
}
#endif
