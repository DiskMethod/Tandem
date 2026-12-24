/* Delay every member on one pilot. A successful streaming request is not proof of a resident actor.
 * Exercise the real scheduler with a simulated per-actor backend. */
#define FORMATION_TEST
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/radio.h"
#include "tests/campaign/fixture/waves.h"

typedef struct {
    uint64_t appears, due[WAVE_FIELDS];
    unsigned wanted, requested;
    uint16_t verb[WAVE_FIELDS];
} OrderedBody;

static OrderedBody bodies[TD_COUNT_W_SLOTS];
static uint64_t began, latest, tick;
static unsigned delayed, calls, expected, checks, probes;
static uint64_t last_sample;

static bool available(const OrderedBody *b, unsigned field) {
    return !(b->wanted & (1u << field)) || (b->due[field] && clock_ms >= b->due[field]);
}

enum WOrderStatus world_order(const Campaign *c, const WOrder *o, WOrderOwner *owner,
                              const WOrderPermit *permit) {
    assert(c == &active->c && c->engine && o->placement < TD_COUNT_W_SLOTS && owner);
    unsigned side = (unsigned)(active - rigs), field = wave_field(o->verb);
    if (last_sample != c->now) {
        probes = 0;
        last_sample = c->now;
    }
    assert(++probes <= WAVE_BUDGET);
    OrderedBody *b = bodies + o->placement;
    unsigned bit = 1u << field;
    assert(b->verb[field] == o->verb && (b->wanted & bit));
    if (side != delayed)
        return WO_MATCH;
    if (clock_ms < b->appears)
        return WO_ABSENT;
    if (o->verb != WO_ALLOW && !available(b, wave_field(WO_ALLOW)))
        return WO_LOADING;
    if (o->verb != WO_DEFAULT && o->verb != WO_ALLOW && !available(b, wave_field(WO_DEFAULT)))
        return WO_LOADING;
    if ((o->verb == WO_AI || o->verb == WO_PATROL || o->verb == WO_POINT)
        && !available(b, wave_field(WO_SHOW)))
        return WO_LOADING;
    if (available(b, field)) {
        if (!(b->requested & bit)) {
            b->requested |= bit;
            ++checks;
            latest = clock_ms - began;
        }
        return WO_MATCH;
    }
    if (b->due[field])
        return WO_LOADING;
    if (!owner->sampled) {
        owner->sampled = 1;
        return WO_DIFFERENT;
    }
    if (!order_current(permit))
        return WO_DIFFERENT;
    assert(tick != clock_ms); /* global one-request-per-tick ceiling */
    tick = clock_ms;
    b->due[field] = clock_ms + 80 + 20 * (o->placement % 7);
    ++calls;
    return WO_SENT;
}

static unsigned formation(unsigned mission, unsigned first, unsigned end, unsigned seq,
                          unsigned late) {
    reset();
    tick = latest = last_sample = 0;
    checks = calls = expected = 0;
    const WaveSpan *s = wave_span(story_map(mission));
    memset(&line, 0, sizeof line);
    line.rng = 971u + seq * 1789u + late;
    for (unsigned side = 0; side < 2; side++) {
        Fixture *f = rigs + side;
        f->c.send = radio_send;
        f->c.epoch = 1;
        f->c.guest = &f->guest;
        f->c.synced = true;
        assert(tc_open(&line.flow[side], 3001u + seq * 31 + side, !side, clock_ms));
    }
    travel(4100, 0, 0);
    for (unsigned side = 0; side < 2; side++)
        enter(rigs + side, mission, 2 * seq + side);
    travel(2700, 0, 0);
    if (contract(mission)->group) {
        /* These runs use the direct load path rather than the sortie
         * picker. A matching map alone is not a vote for a branch. */
        assert(!admitted(0) && !admitted(1));
        travel(280, CAMPAIGN_CONFIRM, 0);
        assert(!admitted(0) && !admitted(1));
        travel(500, 0, CAMPAIGN_CONFIRM);
    }
    for (unsigned wait = 0; wait < 150 && (!admitted(0) || !admitted(1)); wait++)
        travel(20, 0, 0);
    if (!(admitted(0) && admitted(1))) {
        fprintf(stderr, "Unready in mission %u seq=%u after warmup (duo %u/%u)\n", mission, seq,
                rigs[0].cache.me.duo.state, rigs[1].cache.me.duo.state);
        return 1;
    }
    delayed = late;
    memset(bodies, 0, sizeof bodies);
    began = clock_ms;
    for (unsigned index = first; index < end; index++) {
        const WaveRule *r = wave_rules + index;
        if (r->begin == WAVE_VETO)
            continue;
        for (unsigned m = 0; m < r->count; m++) {
            unsigned seat = wave_arms[s->base + r->begin + m].placement;
            OrderedBody *b = bodies + seat;
            unsigned field = wave_field(r->verb);
            b->appears = began + 340 + 30 * ((seq + seat) % 9);
            if (!b->verb[field])
                ++expected;
            b->verb[field] = r->verb;
            b->wanted |= 1u << field;
        }
        /* Submit all eligible instructions of this fixture in the same tick.
         * Not an assertion that an authored event has no intervening waits. */
        wave_local(0, r, WT_NORMAL);
        wave_local(1, r, WT_NORMAL);
    }
    /* Independent 25 Hz and 62.5 Hz schedules, both lead orders. */
    for (unsigned dt = 8; dt <= 5600; dt += 8) {
        clock_ms += 8;
        if (!(dt % 16))
            radio_step(seq & 1, 0);
        if (!(dt % 40))
            radio_step(!(seq & 1), 0);
    }
    const WaveWork *lag = &rigs[delayed].cache.input.waves;
    const WaveWork *ok = &rigs[!delayed].cache.input.waves;
    assert(!ok->issued && ok->native == expected && lag->issued == calls && calls <= expected);
    if (checks != expected || lag->confirmed != checks || lag->expired || ok->expired) {
        fprintf(stderr,
                "%u event %u.%u seq=%u late=%u expected %u, calls %u, matched %u, "
                "confirmed %u, aged %u/%u, latest %llu ms\n",
                mission, wave_rules[first].event, wave_rules[first].slot, seq, delayed, expected,
                calls, checks, lag->confirmed, lag->expired, ok->expired,
                (unsigned long long)latest);
        return 1;
    }
    return 0;
}

static int largest_event(void) {
    /* Exercise the largest single registration with a fixed regression seed and deterministic
     * latency variation in both pilot orders. */
    const WaveRule *first = wave_find(5040, 3812, WO_FADE, 5711);
    const WaveRule *second = wave_find(5040, 3812, WO_ALLOW, 5711);
    assert(second == first + 1 && first->count == 23 && second->count == 23);
    unsigned offset = (unsigned)(first - wave_rules), worst = 0, peak = 0, missed = 0;
    for (unsigned n = 0; n <= 1024; n++) {
        unsigned seq = n ? 11000 + n : 13097;
        missed += formation(5040, offset, offset + 2, seq, (seq / 2) % 2);
        if (latest > peak) {
            peak = (unsigned)latest;
            worst = seq;
        }
        if (!n)
            printf("Earlier miss: %u fields confirmed in %u ms.\n", checks, peak);
    }
    printf("Largest burst: %u missed in 1025 runs, slowest %u ms (seed %u).\n", missed, peak,
           worst);
    return missed ? 1 : 0;
}

int main(int argc, char **argv) {
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "--soak") && strcmp(argv[1], "--peak")))
        return 2;
    unsigned repeats = argc == 1 ? 1 : 8;
    install_test();
    if (argc == 2 && !strcmp(argv[1], "--peak"))
        return largest_event();
    unsigned runs = 0, total = 0, failed = 0, peak = 0;
    for (unsigned batch = 0; batch < repeats; batch++)
        for (unsigned m = 0; m < CONTRACTS; m++) {
            const WaveSpan *s = wave_span(areas + contracts[m].area);
            for (unsigned first = s->first, end; first < s->first + s->count; first = end) {
                const WaveRule *start = wave_rules + first;
                unsigned count = 0;
                for (end = first; end < s->first + s->count; end++) {
                    const WaveRule *r = wave_rules + end;
                    if (r->event != start->event || r->slot != start->slot)
                        break;
                    if (r->begin != WAVE_VETO)
                        count += r->count;
                }
                if (!count)
                    continue;
                for (unsigned n = 0; n < 4; n++) {
                    failed += formation(contracts[m].id, first, end, runs, n / 2);
                    total += checks;
                    if (latest > peak)
                        peak = (unsigned)latest;
                    ++runs;
                }
            }
        }
    printf("Formation: %u two-machine cases, %u confirmed fields, latest %u ms; %u incomplete.\n",
           runs, total, peak, failed);
    assert(runs == 2284 * repeats && total == 8236 * repeats && !failed);
    return 0;
}
