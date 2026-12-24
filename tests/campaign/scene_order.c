/* Two native playback queues. A pilot can reach the common clip
   without having a local request for the preceding one. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/unseat.h"

static void shared_clip(uint32_t id) {
    bool passed[2] = {false, false};
    for (unsigned n = 0; n < 12 && (!passed[0] || !passed[1]); ++n) {
        for (unsigned i = 0; i < 2; ++i)
            if (!passed[i])
                passed[i] = !preplay_at(i, id, clock_ms);
        spin(1);
    }
    for (unsigned i = 0; i < 2; ++i) {
        Fixture *f = rigs + i;
        assert(passed[i] && !f->skips && f->cache.me.cue.phase == CINE_PLAY);
        assert(f->cache.me.cue.id == id && f->cache.me.cue.echo == rigs[!i].cache.me.cue.seq);
        assert(f->controls.tail.armed && f->controls.tail.armed == f->controls.cue_passed);
    }
}

static void lead_in(unsigned side, uint32_t before, uint32_t after, unsigned duration) {
    unsigned other = !side;
    /* The earlier movie need not be the first request to arrive. */
    for (unsigned n = 0; n < 7; ++n) {
        assert(preplay_at(0, side ? after : before, clock_ms));
        spin(1);
    }
    bool started = false;
    for (unsigned n = 0; n < 8 && !started; ++n) {
        assert(preplay_at(other, after, clock_ms));
        started = !preplay_at(side, before, clock_ms);
        spin(1);
    }
    assert(started && rigs[side].cache.cinema.lead_in && !rigs[side].skips);
    assert(!rigs[side].controls.tail.armed && !rigs[side].cache.me.cue.echo);
    for (unsigned n = 0; n < duration; ++n) {
        /* After 36 s a lost reply must not revoke the existing wait
           or the later clip will play while the intro is still going. */
        if (n == 300)
            rigs[side].drops = 9;
        assert(preplay_at(other, after, clock_ms));
        spin(1);
        assert(rigs[other].cache.me.cue.phase == CINE_WAIT && !rigs[other].controls.cue_passed
               && !rigs[other].cache.me.cue.echo);
    }
    put32(rigs[side].movie_data, 0x150, 0);
    spin(2);
    shared_clip(after);
}

static void retry_sequence(unsigned side) {
    flight(2010);
    unseat(side);
    spin(7);
    enter(&rigs[side], 2010, 5);
    spin(10);
    assert(!admitted(side));
    unseat(!side);
    spin(6);
    enter(&rigs[!side], 2010, 9);
    spin(8);
    assert(admitted(0) && admitted(1) && duo_retry_load(rigs[0].out.duo.ticket));
    rigs[side].drops = 2;
    /* The intro outlasts the ordinary wait. Both pilots still start the
       following clip together, even with unequal appearance numbers. */
    lead_in(side, 10000020, 200010, 350);
}

static void unrelated(unsigned mission, uint32_t a, uint32_t b) {
    flight(mission);
    for (unsigned n = 0; n < 20; ++n) {
        assert(preplay_at(0, a, clock_ms) && preplay_at(1, b, clock_ms));
        spin(1);
    }
    assert(!rigs[0].out.cue.echo && !rigs[1].out.cue.echo);
    assert(!rigs[0].controls.cue_release && !rigs[1].controls.cue_release);
}

static void unacknowledged(unsigned side) {
    flight(2010);
    /* Only the pilot already at the second movie can be heard.
       Seeing their request does not prove they've seen ours. */
    rigs[side].drops = 30;
    for (unsigned n = 0; n < 5; ++n) {
        assert(preplay_at(side, 10000020, clock_ms));
        assert(preplay_at(!side, 200010, clock_ms));
        spin(1);
        assert(!rigs[side].controls.cue_release && !rigs[!side].controls.cue_release);
    }
    assert(rigs[side].cache.peer.cue.id == 200010 && !rigs[!side].cache.peer.cue.id);
    rigs[side].c.linked = false;
    step(side, 0);
    assert(!preplay_at(side, 10000020, clock_ms) && !rigs[side].skips);
}

int main(void) {
    install_test();
    unsigned pairs = 0;
    for (size_t n = 0; n < sizeof scene_order / sizeof *scene_order; ++n) {
        unsigned count = 0;
        for (unsigned j = 0; j < CONTRACTS; ++j) {
            uint16_t mission = contracts[j].id;
            if (story_map(mission)->mst != scene_order[n].area)
                continue;
            uint32_t a = scene_order[n].before, b = scene_order[n].after;
            assert(scene_precedes(mission, a, b) && !scene_precedes(mission, b, a));
            for (unsigned side = 0; side < 2; ++side) {
                flight(mission);
                assert(admitted(0) && admitted(1));
                lead_in(side, a, b, 6);
                ++count;
            }
        }
        assert(count);
        pairs += count;
    }
    for (unsigned side = 0; side < 2; ++side) {
        unacknowledged(side);
        retry_sequence(side);
    }
    unrelated(7920, 10000020, 200010);   /* reused clip, different area */
    unrelated(2010, 200000, 200010);     /* alternatives, not a sequence */
    unrelated(2010, 10000010, 10000015); /* separate transfer requests */
    flight(2010);
    shared_clip(10000020); /* two pilots who both have the intro */
    printf("Native lead-ins: %u ordered pairs, both retry roles and unrelated clips.\n", pairs);
}
