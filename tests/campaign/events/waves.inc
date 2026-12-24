#include "tests/campaign/fixture/waves.h"

static unsigned wave_projection_test(unsigned actions, unsigned negative) {
    reset();
    select_rig(0);
    unsigned count = 0, placements = 0, vetoes = 0, dynamic = 0;
    static const WaveWire none = {0};
    assert(wave_valid(NULL, &none));
    for (unsigned area = 0; area < AREAS; area++) {
        const Area *a = areas + area;
        const WaveSpan *s = wave_span(a);
        assert(s && s->length <= WAVE_LIMIT && s->targets <= s->length);
        for (unsigned i = s->first; i < s->first + s->count; i++) {
            const WaveRule *r = wave_rules + i;
            assert(r->pc < r->length && r->count && r->members + r->count <= sizeof wave_targets);
            uint64_t token = ((i + 5u) << 8) | (area + 1);
            bridge.active = token;
            bridge.expires = clock_ms + 900;
            wave_fixture(a, r, WT_NORMAL);
            if (r->begin == WAVE_VETO) {
                ++vetoes;
                continue;
            }
            ++count;
            if (r->source != WAVE_LITERAL)
                ++dynamic;
            for (unsigned u = 0; u < r->count; u++) {
                unsigned index = r->begin + u;
                assert(index < s->length);
                const WaveArm *arm = wave_arms + s->base + index;
                assert(arm->rule == i && arm->target == wave_targets[r->members + u]
                       && arm->target < s->targets && arm->placement < TD_COUNT_W_SLOTS);
                assert(bridge.waves.newest[arm->target][wave_field(r->verb)]
                       == ((token << 16) | (index + 1)));
                ++placements;
            }
            wave_fixture(a, r, WT_NORMAL); /* second activation cannot inherit first receipt */
            for (unsigned u = 0; u < r->count; u++)
                assert(!bridge.waves.newest[wave_targets[r->members + u]][wave_field(r->verb)]);
        }
        WaveWire wire = {0};
        for (unsigned i = 0; i <= s->length && i < WAVE_PAGE; i++) {
            uint64_t mask = UINT64_C(1) << (i % 64);
            wire.echo[i / 64] |= mask;
            assert(!wave_valid(a, &wire));
            wire.observed[i / 64] |= mask;
            assert(!wave_valid(a, &wire));
            wire.called[i / 64] |= mask;
            assert(wave_valid(a, &wire) == (i < s->length));
            assert(!wave_valid(NULL, &wire));
        }
    }
    assert(count == actions && placements == TD_COUNT_WAVE_ARMS && vetoes == negative);
    printf("Wave catalog: %u local actions (%u parameterized), %u placements and %u vetoes; "
           "repeated orders and malformed echoes rejected.\n",
           count, dynamic, placements, vetoes);
    return dynamic;
}

static void wave_catalog_test(void) {
    assert(TD_COUNT_WAVE_ARMS == 1942);
    unsigned dynamic = wave_projection_test(840, 837);
    assert(dynamic);
}

static void wave_flight(void) {
    flight(2140);
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.guest = &rigs[i].guest;
        rigs[i].c.synced = true;
    }
    spin(3);
    assert(admitted(0) && admitted(1));
}

static void wave_quiet_test(void) {
    /* No game-side request from a stalled peer. Sampling the same body
       during a brief delivery gap may keep local first-seen time, but
       a prior echo and a repeated sequence cannot recover authority. */
    const Area *area = story_map(2140);
    const WaveRule *patrol = wave_find(2140, 2720, WO_PATROL, 700);
    const unsigned i = patrol->begin, j = i / 64;
    uint64_t mask = UINT64_C(1) << (i % 64);
    unsigned seat = wave_arms[wave_span(area)->base + i].placement;
    for (unsigned side = 0; side < 2; side++) {
        wave_flight();
        wave_local(side, patrol, WT_NORMAL);
        select_rig(side);
        active->wave_state[seat] = WO_DIFFERENT;
        StoryFrame *p = &story.peer;
        WaveCheck *t = story.input.waves.row + i;
        p->waves.called[j] = p->waves.observed[j] = p->waves.echo[j] = mask;
        Campaign *c = &active->c;
        story.rx = c->now;
        callback_clock = c->now;
        p->seq = 1001;
        wave_tick(c, area);
        uint64_t local = t->first;
        assert(local && t->echo == 1001 && !active->wave_calls[seat]);
        c->now += 360;
        callback_clock = c->now;
        wave_tick(c, area);
        assert(t->first == local && !t->echo && !(story.me.waves.echo[j] & mask));
        for (unsigned n = 0; n < 2; n++) {
            c->now += 100;
            story.rx = c->now;
            callback_clock = c->now;
            p->seq = 1002;
            wave_tick(c, area);
            assert(t->first == local && t->echo == 1002 && !active->wave_calls[seat]);
        }
        c->now += 100;
        story.rx = c->now;
        callback_clock = c->now;
        p->seq = 1003;
        wave_tick(c, area);
        assert(active->wave_calls[seat] == 1 && !t->matched);
        c->now += 100;
        callback_clock = c->now;
        wave_tick(c, area);
        assert(t->matched && (story.me.waves.echo[j] & mask));
        c->engine = false;
        wave_tick(c, area);
        assert(!story.me.waves.called[j] && !story.me.waves.echo[j] && !t->first && !t->echo);
        c->engine = true;
        active->wave_state[seat] = WO_DIFFERENT;
        c->now += 120;
        story.rx = c->now;
        callback_clock = c->now;
        p->seq = 1004;
        wave_tick(c, area);
        assert(t->closed && active->wave_calls[seat] == 1);
    }
    puts("Wave authority: a gap revokes the echo, two fresh sequences restore it, no replay after "
         "a stall.");
}

static void wave_guard_test(void) {
    const WaveRule *show = wave_find(2140, 2600, WO_FADE, 5610);
    const WaveRule *patrol = wave_find(2140, 2703, WO_PATROL, 700);
    const WaveRule *next = wave_find(2140, 2720, WO_PATROL, 700);
    const WaveSpan *s = wave_span(story_map(2140));
    const WaveArm *group = wave_arms + s->base + show->begin;
    for (unsigned v = WT_MASK; v < WT_LAST; v++) {
        wave_flight();
        const WaveRule *r = show;
        if (v == WT_PAYLOAD) {
            for (unsigned j = 0; j < s->count; j++) {
                const WaveRule *test = wave_rules + s->first + j;
                if (test->source != WAVE_LITERAL && test->begin != WAVE_VETO) {
                    r = test;
                    break;
                }
            }
            assert(r != show);
        }
        wave_local(0, r, v);
        spin(2);
        for (unsigned i = 0; i < WAVE_WORDS; i++)
            assert(!rigs[0].cache.me.waves.called[i]);
    }
    wave_flight();
    assert(show->count == 5);
    unsigned seat = group[0].placement;
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].wave_state[seat] = WO_DIFFERENT;
        wave_local(i, show, 0);
    }
    spin(9);
    assert(!rigs[0].wave_calls[seat] && !rigs[1].wave_calls[seat]); /* both missed */
    rigs[0].wave_state[seat] = WO_MATCH;
    spin(9);
    assert(!rigs[0].wave_calls[seat] && rigs[1].wave_calls[seat] == 1);
    assert(rigs[1].cache.input.waves.confirmed == 1);
    for (unsigned i = 1; i < 5; i++)
        assert(!rigs[1].wave_calls[group[i].placement]);
    wave_flight();
    rigs[1].wave_state[seat] = WO_DIFFERENT;
    wave_local(0, show, 0);
    spin(9);
    assert(!rigs[1].wave_calls[seat]); /* never dispatched locally */
    wave_local(1, show, 0);
    spin(1);
    rigs[1].wave_state[seat] = WO_RETIRED;
    spin(6);
    rigs[1].wave_state[seat] = WO_DIFFERENT;
    spin(8);
    assert(!rigs[1].wave_calls[seat]); /* no resurrection after a retreat */
    wave_flight();
    rigs[1].wave_state[seat] = WO_ABSENT;
    wave_local(0, show, 0);
    wave_local(1, show, 0);
    spin(55);
    rigs[1].wave_state[seat] = WO_DIFFERENT;
    spin(9);
    assert(!rigs[1].wave_calls[seat] && rigs[1].cache.input.waves.expired);
    wave_flight();
    unsigned heli = wave_arms[s->base + patrol->begin].placement;
    rigs[1].wave_state[heli] = WO_DIFFERENT;
    wave_local(0, patrol, 0);
    wave_local(1, patrol, 0);
    spin(2);
    wave_local(1, next, 0);
    spin(10);
    assert(!rigs[1].wave_calls[heli]); /* new local order, old foreign echo */
    wave_flight();
    rigs[0].wave_state[seat] = WO_DIFFERENT;
    rigs[0].wave_ignore = 1;
    wave_local(0, show, 0);
    wave_local(1, show, 0);
    spin(48);
    assert(rigs[0].wave_calls[seat] == 1 && rigs[0].cache.input.waves.issued == 1
           && !rigs[0].cache.input.waves.confirmed && rigs[0].cache.input.waves.expired);
    puts("Wave guards: wrong layer/cursor, owner, arguments, death, superseding order, missing "
         "actor, "
         "duplicate, no local proof and failed engine write.");
}

static void wave_radio_test(unsigned runs) {
    unsigned lost = 0, duplicated = 0;
    for (unsigned j = 0; j < runs; j++) {
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 29051u + j * 59902u;
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            f->c.send = radio_send;
            f->c.epoch = 1;
            f->c.guest = &f->guest;
            f->c.synced = true;
            assert(tc_open(&line.flow[i], 78001 + j * 19 + i, i == 0, clock_ms));
        }
        travel(4100, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2140, j * 2 + i + 1);
        travel(2700, 0, 0);
        assert(admitted(0) && admitted(1));
        const WaveSpan *s = wave_span(story_map(2140));
        const WaveRule *show = wave_find(2140, 2600, WO_FADE, 5610);
        const WaveRule *heli = wave_find(2140, 2720, WO_PATROL, 700);
        unsigned missing = j % 2, slot = wave_arms[s->base + show->begin + j % 5].placement;
        unsigned escort = wave_arms[s->base + heli->begin].placement;
        rigs[missing].wave_state[slot] = WO_ABSENT;
        rigs[1 - missing].wave_state[escort] = WO_DIFFERENT;
        wave_local(missing, show, 0);
        wave_local(missing, heli, 0);
        travel(120 + 20 * (j % 8), 0, 0);
        wave_local(1 - missing, show, 0);
        wave_local(1 - missing, heli, 0);
        line.blocked = 1u << (j % 2);
        travel(140, 0, 0);
        line.blocked = 0;
        travel(400, 0, 0);
        assert(!rigs[missing].wave_calls[slot]);
        rigs[missing].wave_state[slot] = WO_DIFFERENT;
        travel(3200, 0, 0);
        assert(rigs[missing].wave_calls[slot] == 1 && rigs[1 - missing].wave_calls[escort] == 1);
        for (unsigned i = 0; i < 2; i++) {
            WaveWork *t = &rigs[i].cache.input.waves;
            assert(t->confirmed == 1 && t->issued == 1 && t->native == 5);
        }
        lost += line.drop;
        duplicated += line.duplicate;
    }
    assert(lost && duplicated);
    printf("Wave transport: %u five-member waves and patrol changes, alternating late body "
           "and stuck route, %u lost, %u duplicates.\n",
           runs, lost, duplicated);
}
