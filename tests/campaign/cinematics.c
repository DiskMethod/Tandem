/* Synthetic probes and different host/wing clock origins. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "network/meeting.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static void wrap(void) {
    for (unsigned i = 0; i < 65536; i++) {
        uint64_t a = 131072u + i;
        uint64_t b = a + 76780;
        TcMoment host = {a, 0, 79}, wing = {b, -76780, 79};
        uint16_t stamp = tc_presentation(host, a);
        assert(stamp > 1);
        unsigned wait = tc_remaining(host, a, stamp);
        assert(wait >= 238 && wait <= 240);
        uint64_t due = tc_due(wing, b + wait + 24, stamp, b + wait + 24);
        assert(tc_slip(b + wait + 24, due) == 24 && tc_slip(due - 1, due) == -1);
        assert(tc_slip(a + wait, tc_due(host, a, stamp, a)) == 0);
        for (unsigned j = 0; j <= 320; j += 16) {
            assert(tc_remaining(wing, b + j, stamp) == (j < wait ? wait - j : 0));
        }
        assert(!tc_remaining(host, a, (uint16_t)(a + 1000)));
        assert(!tc_remaining(wing, b + 9000, stamp));
    }
    puts("every 16-bit wrap position at different system uptimes; late, far-future and stale "
         "grants ignored.");
}

static void probes(void) {
    TcClock t = {0};
    tc_ask(&t, 4, 1000);
    assert(!tc_answer(&t, 3, 1000, 30, 1100));
    assert(!tc_answer(&t, 4, 1001, 30, 1100));
    assert(!tc_answer(&t, 4, 1000, 30, 999));
    assert(!tc_answer(&t, 4, 1000, 0, 1099));
    assert(!tc_answer(&t, 4, 1000, UINT64_MAX, 1099));
    assert(!tc_answer(&t, 4, 1000, 2000, 9999));
    assert(tc_answer(&t, 4, 1000, 30, 1050));
    assert(!tc_answer(&t, 4, 1000, 30, 1050));
    tc_ask(&t, 4, 1500);
    assert(tc_answer(&t, 4, 1500, 900, 1850));
    TcMoment best = tc_clock(&t, 4, 2000, false);
    assert(best.at == 1050 && best.shift == -995);
    assert(!tc_clock(&t, 4, 2000, true).shift);
    assert(!tc_clock(&t, 9, 2000, false).at);
    assert(!tc_clock(&t, 4, 9970, false).at);
    tc_ask(&t, 7, 2050);
    assert(!tc_clock(&t, 4, 2060, false).at && !tc_clock(&t, 7, 2060, false).at);
    assert(tc_answer(&t, 7, 2050, 84020, 2130));
    assert(tc_clock(&t, 7, 2190, false).shift == 81930);
    puts("solicited echoes only, stable shortest sample, high-latency fallback, old peer and "
         "expired clocks rejected.");
}

static void cadence(void) {
    unsigned worst = 0, aligned = 0;
    uint32_t seed = 322969u;
    for (unsigned i = 0; i < 640; i++) {
        TcClock t = {0};
        uint64_t ahead = 76520 + i;
        for (unsigned k = 0; k < 18; k++) {
            uint64_t a = 15000 + k * 300 + i * 119;
            seed = 1664525u * seed + 1013904223u;
            unsigned out = 20 + seed % 137;
            seed = 1664525u * seed + 1013904223u;
            unsigned in = 20 + seed % 137;
            tc_ask(&t, 3, a + ahead);
            if (k % 9)
                assert(tc_answer(&t, 3, a + ahead, a + out, a + ahead + in + out));
        }
        uint64_t b = 21000 + ahead + i * 119;
        TcMoment m = tc_clock(&t, 3, b, false);
        assert(m.at);
        for (unsigned j = 0; j < 16; j++) {
            uint64_t now = 21000 + i * 119 + j;
            b = now + ahead;
            TcMoment host = {now, 0, 140};
            uint16_t at = tc_presentation(host, now);
            unsigned start = tc_remaining(host, now, at);
            unsigned lag = 25 + j * 9;
            unsigned target = lag + tc_remaining(m, b + lag, at);
            unsigned observed = (target + 15) / 16 * 16;
            unsigned delta = (unsigned)abs((int)observed - (int)start);
            if (delta > worst)
                worst = delta;
            if (delta <= 32)
                ++aligned;
        }
    }
    assert(worst <= 85 && aligned > 9300);
    printf("%u/10240 releases within 32 ms with jitter, loss and 16 ms polling; worst synthetic "
           "skew %u ms.\n",
           aligned, worst);
}

static void rtt(void) {
    TcClock t = {0};
    for (unsigned n = 0; n < 64; n++) {
        uint64_t now = 5000 + 300 * n;
        tc_ask(&t, 23, now);
        assert(tc_answer(&t, 23, now, now + 3, now + (n ? 10 : 4)));
        assert(!tc_answer(&t, 23, now, now + 3, now + 410));
    }
    assert((t.rtt_q8 + 128) / 256 == 10 && t.echoes == 64 && t.total_ms == 634 && t.peak_ms == 10);
    tc_ask(&t, 23, 25200);
    assert(!tc_answer(&t, 23, 25200, 25400, 25730) && t.peak_ms == 530 && t.next == 64);
    assert(!tc_answer(&t, 23, 25200, 25400, 25730) && t.echoes == 65);
    tc_ask(&t, 25, 29000);
    assert(!t.measured && !t.echoes && !t.peak_ms && !t.next);
    puts("small RTT growth detected, slow echoes measured but not scheduled, no repeat or stale "
         "room.");
}

int main(void) {
    wrap();
    probes();
    cadence();
    rtt();
    return 0;
}
