static bool preplay(unsigned side, uint32_t id) {
    return preplay_at(side, id, clock_ms);
}

#include "tests/campaign/presentation/loading.inc"

static void cinema_test(void) {
    loading_test();
    /* Timings from the first dual flight, plus unequal serials and loss.
       Returning from a wait leaves AC6's script and item unmodified. */
    for (unsigned first = 0; first < 2; first++) {
        flight(2010);
        rigs[first].projection.seq = 12;
        for (unsigned k = 0; k < 92; k++) {
            assert(preplay(first, 10000010));
            cycle(0, 0);
        }
        assert(!rigs[!first].controls.waiting && !rigs[first].controls.cue_release);
        rigs[!first].drops = 2;
        for (unsigned k = 0; k < 12; k++) {
            preplay(0, 10000010);
            preplay(1, 10000010);
            cycle(0, 0);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(!preplay(i, 10000010));
            assert(rigs[i].out.cue.phase == CINE_PLAY && rigs[i].controls.cue_passed);
            assert(rigs[i].out.cue.echo == rigs[!i].out.cue.seq);
        }
        /* Local in-game Skip affects only this pilot. Simulate title
           controls returning first; hold their local pause, not the movie. */
        put32(rigs[first].movie_data, 0x150, 0);
        spin(9);
        assert(rigs[first].controls.waiting && !rigs[!first].controls.waiting);
        assert(!rigs[0].skips && !rigs[1].skips);
        put32(rigs[!first].movie_data, 0x150, 0);
        spin(8);
        assert(!rigs[first].controls.waiting && rigs[first].resumes == 1 && admitted(0)
               && admitted(1));
        spin(24);
        for (unsigned k = 0; k < 8; k++) {
            assert(preplay(first, 10000010));
            spin(1);
        }
        assert(!rigs[first].cache.me.cue.echo); /* old showing can't release the new one */
        for (unsigned k = 0; k < 8; k++) {
            preplay(first, 10000010);
            preplay(!first, 10000015);
            spin(1);
        }
        assert(!rigs[first].cache.me.cue.echo);
        select_rig(first);
        uint64_t showing = story_wait_ticket();
        assert(showing && showing == scene_wait(false));
        save_rig();
        rigs[first].c.wait_ticket = showing ^ 1;
        cycle(CAMPAIGN_END_WAIT, CAMPAIGN_END_WAIT);
        assert(preplay(first, 10000010) && preplay(!first, 10000015));
        rigs[first].c.wait_ticket = showing;
        cycle(first ? CAMPAIGN_DECLINE : CAMPAIGN_END_WAIT,
              first ? CAMPAIGN_END_WAIT : CAMPAIGN_DECLINE);
        assert(!preplay(first, 10000010) && !preplay(!first, 10000015));
    }
    flight(2010);
    assert(preplay(0, 10000020));
    rigs[0].c.linked = false;
    step(0, 0);
    assert(!preplay(0, 10000020));
    flight(2010);
    assert(preplay(0, 10000020));
    clock_ms += 1200;
    assert(!preplay(0, 10000020)); /* coordinator stalled */
    flight(2010);
    for (unsigned k = 0; k < 300; k++) {
        preplay(0, 10000020);
        spin(1);
    }
    assert(!preplay(0, 10000020) && !rigs[0].skips);
    flight(2010);
    put32(rigs[0].item, 0xbc, 2);
    assert(!preplay(0, 10000010));
    put32(rigs[1].session, 8, 1);
    assert(!preplay(1, 10000010));
    puts("cinema: 11s first-flight split, echoes, loss, partial skip, release, repeat IDs, timeout "
         "and opt out");
}
