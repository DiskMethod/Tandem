/* Paired, deterministic AC6 story bridge. The nodes stay at the same addresses
   for all polls; only the two owners' simulated clocks move. No images, accounts
   or save files needed. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/expiry.h"
#include "tests/campaign/fixture/moments.h"
#include "tests/campaign/events/encounter.inc"

typedef struct {
    uint8_t node[0x60], event[0x90];
} EpNode;

static EpNode ep_nodes[2][MAX_INPUTS];

static unsigned rule_at(unsigned mission, unsigned event, unsigned kind) {
    const Area *a = story_map(mission);
    for (unsigned i = 0; i < a->n_input; i++) {
        const InputRule *r = story_rule(a, i);
        if (r->event == event && r->kind == kind && !phase_member(r))
            return i;
    }
    abort();
}

static unsigned probe_at(unsigned side, unsigned i, bool first, bool truth) {
    select_rig(side);
    uint64_t token = atomic_load(&bridge.active);
    const InputRule *r = story_rule(story_map(active->c.mission), i);
    assert(token && r && story_encounter(r->kind) && !phase_member(r));
    EpNode *q = ep_nodes[side] + i;
    q->node[0x18] = 0xf0 | truth;
    encounter_input(token, i, r->kind, first, (uintptr_t)q->node, (uintptr_t)q->event,
                    q->node + 0x18);
    assert((q->node[0x18] & 0xfe) == 0xf0);
    save_rig();
    return q->node[0x18] & 1;
}

static void begin_polls(unsigned mission, unsigned i, unsigned life) {
    moment_live(mission);
    test_controller[0] = test_controller[1] = life;
    assert(!probe_at(0, i, true, false));
    assert(!probe_at(1, i, true, true));
}

static void baseline_polls(void) {
    unsigned i = rule_at(3230, 2955, BOSS_EFFECT);
    begin_polls(3230, i, 79);
    unsigned escapes = 0;
    for (unsigned j = 0; j < 110; j++) {
        assert(!probe_at(0, i, false, false));
        cycle(0, 0);
        escapes += probe_at(1, i, false, false);
    }
    assert(!escapes);
    assert(probe_at(0, i, false, true));
    cycle(0, 0);
    assert(probe_at(1, i, false, false));
    assert(!probe_at(1, i, false, false));
}

static unsigned rejects;

static void shape_cases(void) {
    unsigned i = rule_at(3230, 2955, BOSS_EFFECT);
    begin_polls(3230, i, EP_MAX_LIFE);
    spin(1);
    /* Registration alone, even without a local wait, never attests a negative. */
    assert(!ep_owner(&rigs[0].out));
    assert(!probe_at(0, i, false, false));
    cycle(0, 0);
    StoryFrame f = rigs[0].out;
    assert(ep_owner(&f) == EP_MAX_LIFE && ep_level(&f, i) && frame_valid(&f));
    assert(!ep_owner(&rigs[0].cache.me));
    assert(!ep_owner(&rigs[1].out));
    StoryFrame q;
#define BAD(expr)                 \
    do {                          \
        q = f;                    \
        expr;                     \
        assert(!frame_valid(&q)); \
        rejects++;                \
    } while (0)
    BAD(q.host = 0);
    BAD(q.version = 22);
    BAD(q.duo.echo = 0);
    BAD(q.saw_epoch = 0);
    BAD(q.focus = 0);
    BAD(q.film = 1);
    BAD(q.hit[i] = 255; q.cycles[i] = 1);
    BAD(q.level[MAX_INPUTS / 64] = 0);
    BAD(q.level[i / 64] &= ~(UINT64_C(1) << (i % 64)));
    BAD(q.cycles[i] = 1);
    BAD(q.hit[i] = 2; q.cycles[i] = 5);
    const Area *a = story_map(3230);
    for (unsigned j = 0; j < MAX_INPUTS; j++) {
        const InputRule *r = story_rule(a, j);
        q = f;
        q.level[j / 64] |= UINT64_C(1) << (j % 64);
        if (!ep_rule(r)) {
            assert(!frame_valid(&q));
            rejects++;
        } else
            assert(frame_valid(&q));
    }
    /* An incoming mask must not be applicable to other rule families. */
    unsigned names = 0, rows = 0;
    for (unsigned k = 0; k < CONTRACTS; k++) {
        unsigned id = contracts[k].id;
        moment_live(id);
        f = rigs[0].out;
        a = story_map(id);
        assert(!ep_owner(&f) && frame_valid(&f));
        bool available = false;
        for (unsigned j = 0; j < MAX_INPUTS; j++) {
            const InputRule *r = story_rule(a, j);
            q = f;
            memset(q.level, 0, sizeof q.level);
            q.level[MAX_INPUTS / 64] = UINT64_C(1) << EP_LIFE_SHIFT;
            q.level[j / 64] |= UINT64_C(1) << (j % 64);
            if (ep_rule(r)) {
                assert(frame_valid(&q));
                rows++;
                available = true;
            } else {
                assert(!frame_valid(&q));
                rejects++;
            }
        }
        if (available)
            names++;
    }
    assert(rows == 55 && names == 2);
    printf("Story receipt: %u contracts, %u direct rows in %u, %u exclusions.\n",
           (unsigned)CONTRACTS, rows, names, rejects);
#undef BAD
}

static void phase_boundaries(void) {
    const unsigned i = rule_at(3230, 2803, BOSS_SHIELD);
    for (unsigned older = 0; older <= 1; older++) {
        /* At the exact old 12 s deadline a verified positive wins, even
           without any prior negative, and only releases the right wait. */
        begin_polls(3230, i, 0);
        spin(100 + older);
        bool host_ok = probe_at(0, i, false, true);
        assert(host_ok);
        cycle(0, 0);
        uint64_t cycle_id = rigs[1].mail.cycle[i];
        assert(probe_at(1, i, false, false));
        assert(!probe_at(1, i, false, false));
        if (!older)
            assert(rigs[1].mail.passed[i] == cycle_id && rigs[1].mail.native_only[i] != cycle_id);
        else
            assert(rigs[1].mail.passed[i] != cycle_id && rigs[1].mail.native_only[i] == cycle_id);
    }
    /* A different predicate within the very same event/slot is not enough. */
    const unsigned j = rule_at(3230, 2803, BOSS_EFFECT);
    begin_polls(3230, i, 77);
    assert(!probe_at(0, j, true, false));
    for (unsigned k = 0; k <= 100; k++) {
        assert(!probe_at(0, j, false, false));
        cycle(0, 0);
        if (k > 1)
            assert(ep_level(&rigs[0].out, j) && !ep_level(&rigs[0].out, i));
        assert(probe_at(1, i, false, false) == (k == 100));
    }
    for (unsigned which = 0; which < 3; which++) {
        unsigned site = rule_at(7930,
                                which == 0   ? 2512
                                : which == 1 ? 2402
                                             : 3300,
                                which == 0   ? BOSS_HEALTH
                                : which == 1 ? WAVE_COUNT
                                             : WAVE_REGION);
        begin_polls(7930, site, 77);
        for (unsigned k = 0; k <= 100; k++) {
            assert(!probe_at(0, site, false, false));
            cycle(0, 0);
            assert(!ep_owner(&rigs[0].out));
            assert(probe_at(1, site, false, false) == (k == 100));
        }
        assert(!probe_at(1, site, true, false));
        assert(probe_at(0, site, true, true));
        spin(2);
        assert(probe_at(1, site, false, false) == (which == 2));
        if (which < 2)
            assert(probe_at(1, site, false, true)); /* a host does not create real HP / kills */
    }
}

enum {
    EP_GONE = 1,
    EP_REPLACED,
    EP_OTHER,
    EP_WING_REBIND,
    EP_STALE,
    EP_GAP,
    EP_ONE,
    EP_ORDINAL,
    EP_TRUNC,
    EP_SHADOW,
    EP_REORDER,
    EP_NO_POLLS,
    EP_HIT_LOST,
    EP_STALE_ECHO,
    EP_N_CASE
};

static void negative_cases(void) {
    const unsigned i = rule_at(3230, 2958, BOSS_EFFECT);
    for (unsigned k = 1; k < EP_N_CASE; k++) {
        begin_polls(3230, i, k == EP_TRUNC ? EP_MAX_LIFE + 1u : 77);
        if (k == EP_OTHER)
            test_controller[1]++;
        if (k == EP_ORDINAL)
            assert(!probe_at(0, i, true, false));
        if (k == EP_HIT_LOST) {
            entity_ok = false;
            assert(probe_at(0, i, false, true));
            spin(1);
            entity_ok = true;
        }
        for (unsigned j = 0; j <= 102; j++) {
            if (j == 93) {
                if (k == EP_GONE)
                    test_controller[0] = 0;
                if (k == EP_REPLACED)
                    test_controller[0]++;
                if (k == EP_WING_REBIND)
                    test_controller[1]++;
                if (k == EP_SHADOW)
                    test_controller[0] = ++test_controller[1];
            }
            if ((k != EP_STALE || j < 92) && (k != EP_ONE || j == 99) && k != EP_NO_POLLS)
                assert(!probe_at(0, i, false, false));
            if (j >= 97 && k == EP_GAP)
                rigs[0].drops = 1;
            clock_ms += 120;
            step(0, 0);
            if (j >= 94 && k == EP_REORDER && rigs[0].fresh) {
                /* Different ordinal at the same placement. */
                rigs[0].out.hit[i] = 2;
                rigs[0].out.cycles[i] = 1;
            }
            if (j >= 97 && k == EP_STALE_ECHO && rigs[0].fresh)
                rigs[0].out.duo.echo = rigs[1].out.seq - 10;
            step(1, 0);
            assert(probe_at(1, i, false, false) == (j == 100 - (unsigned)(k == EP_HIT_LOST)));
        }
        assert(rigs[1].mail.native_only[i] == rigs[1].mail.cycle[i] && !rigs[1].mail.passed[i]);
    }
    printf("Story fallback: %d missing, stale, unconfirmed, changed, replaced or mismatched "
           "evidence cases.\n",
           EP_N_CASE - 1);
}

static void rearm_cases(void) {
    unsigned i = rule_at(7930, 3401, BOSS_EFFECT);
    begin_polls(7930, i, 1);
    for (unsigned j = 0; j < 103; j++) {
        assert(!probe_at(0, i, false, false));
        cycle(0, 0);
        assert(!probe_at(1, i, false, false));
    }
    assert(rigs[1].cache.input.evidence[i].reported);
    for (unsigned n = 1; n <= 255; n++) {
        if (n != 1) {
            assert(!probe_at(0, i, true, false));
            assert(!probe_at(1, i, true, true));
            assert(!probe_at(0, i, false, false));
            cycle(0, 0);
            assert(ep_level(&rigs[0].out, i) && rigs[0].out.hit[i] + 1u == n);
            assert(!probe_at(1, i, false, false));
            assert(!rigs[1].cache.input.evidence[i].confirmed);
        }
        assert(probe_at(0, i, false, true));
        cycle(0, 0);
        assert(rigs[0].out.hit[i] == n && !ep_level(&rigs[0].out, i));
        assert(probe_at(1, i, false, false));
        assert(!probe_at(1, i, false, false));
    }
    assert(!probe_at(0, i, true, false));
    assert(probe_at(1, i, true, true));
    assert(!probe_at(0, i, false, false));
    cycle(0, 0);
    assert(!ep_owner(&rigs[0].out));
    assert(!(rigs[1].mail.cycle[i] & 255));
    puts("Registration: all 255 occurrences, exhaustion, no stale earlier ownership or replay.");
}

static void multi_actor_cases(void) {
    /* Hold simultaneously the actual sibling effects and shields. One
       survivor may be either player. Release them independently. */
    const Area *a = story_map(3230);
    unsigned total = 0;
    for (unsigned spectator = 0; spectator < 3; spectator++) {
        moment_live(3230);
        if (spectator) {
            rigs[spectator - 1].c.down = true;
            rigs[spectator - 1].c.held_life = 123;
            spin(3);
        }
        test_controller[0] = test_controller[1] = 98;
        unsigned count = 0;
        for (unsigned i = 0; i < a->n_input; i++)
            if (ep_rule(story_rule(a, i))) {
                assert(!probe_at(0, i, true, false));
                assert(!probe_at(1, i, true, true));
                ++count;
            }
        assert(count > 20);
        for (unsigned j = 0; j < 124; j++) {
            for (unsigned i = 0; i < a->n_input; i++)
                if (ep_rule(story_rule(a, i)))
                    assert(!probe_at(0, i, false, false));
            cycle(0, 0);
            for (unsigned i = 0; i < a->n_input; i++)
                if (ep_rule(story_rule(a, i))) {
                    assert(ep_level(&rigs[0].out, i));
                    assert(!probe_at(1, i, false, false));
                }
        }
        for (unsigned i = 0; i < a->n_input; i++)
            if (ep_rule(story_rule(a, i))) {
                assert(rigs[1].cache.input.evidence[i].reported);
                assert(probe_at(0, i, false, true));
            }
        unsigned passed = 0;
        for (unsigned j = 0; j < 6; j++) {
            cycle(0, 0);
            for (unsigned i = 0; i < a->n_input; i++)
                if (ep_rule(story_rule(a, i)))
                    passed += probe_at(1, i, false, false);
        }
        assert(passed == count);
        total += passed;
        assert(!rigs[0].retries && !rigs[1].retries);
    }
    printf("Story hold: %u single-use grants after 14s, both alive and either pilot spectating.\n",
           total);
}

int main(void) {
    install_test();
    baseline_polls();
    shape_cases();
    phase_boundaries();
    negative_cases();
    rearm_cases();
    multi_actor_cases();
    encounter_test();
    phase_expiry();
    return 0;
}
