#include "tests/campaign/fixture/unseat.h"

static void local_retry(unsigned side, unsigned next, uint32_t cell, int32_t x) {
    Fixture *r = &rigs[side];
    unseat(side);
    spin(3);
    enter(r, 2010, next);
    r->c.scene = cell;
    r->state.xyz1000[0] = x;
}

#include "tests/campaign/interactions/crossings.inc"

/* First retry has only one measured spawn. On the next retry the
   slower pilot still has a perfectly valid, but OLD, spawn receipt. */
static void retry_overlap_test(void) {
    const uint32_t cell = 0x32000000;
    for (unsigned leader = 0; leader < 2; ++leader) {
        flight(2010);
        for (unsigned i = 0; i < 2; ++i) {
            rigs[i].c.scene = cell;
            set_checkpoint(&rigs[i], 911);
            put32(rigs[i].flow, 0xeb0, cell);
        }
        spin(5);
        for (unsigned pass = 0; pass < 4; ++pass) {
            unsigned early = leader ^ (pass & 1), late = !early;
            int32_t x = pass == 2 ? 250000 : -117000;
            assert(admitted(0) && admitted(1));
            unseat(early);
            spin(15);
            assert(!admitted(late) && rigs[late].controls.waiting
                   && story_exit_state(&active->c) == EXIT_NONE);
            enter(&rigs[early], 2010, 10 + 2 * pass);
            rigs[early].c.scene = cell;
            rigs[early].state.xyz1000[0] = x;
            for (unsigned frame = 0; frame < 18; ++frame) {
                spin(1);
                for (unsigned i = 0; i < 2; ++i) {
                    assert(!admitted(i));
                    assert(story.issue != ISSUE_STARTS && story.issue != ISSUE_REGROUP
                           && story.cue != CUE_SPLIT_RESTART
                           && !story_checkpoint_split(&active->c));
                    assert(story_exit_state(&active->c) == EXIT_NONE);
                }
            }
            assert(rigs[early].out.duo.arrival.cell && rigs[early].controls.waiting
                   && rigs[early].out.duo.ticket != rigs[late].out.duo.ticket);
            if (pass)
                assert(rigs[late].out.duo.arrival.cell);
            unseat(late);
            spin(14);
            assert(!admitted(early) && rigs[early].controls.waiting
                   && story_exit_state(&active->c) == EXIT_NONE);
            enter(&rigs[late], 2010, 11 + 2 * pass);
            rigs[late].c.scene = cell;
            rigs[late].state.xyz1000[0] = x + (pass == 3 ? 30000 : 0);
            spin(12);
            for (unsigned i = 0; i < 2; ++i) {
                bool joined = admitted(i);
                if (pass == 3) {
                    /* Two actual loads from the same attempt, different pads. */
                    assert(!joined && active->controls.waiting && story_checkpoint_split(&active->c)
                           && story.issue == ISSUE_STARTS && story.cue == CUE_SPLIT_RESTART);
                } else {
                    assert(joined && !active->controls.waiting && story.input.agreed_cp == 911
                           && !story_checkpoint_split(&active->c));
                }
            }
        }
    }
    puts("Checkpoint overlap: repeated staggered starts, both orders and a genuine split.");
}

static void reentry_test(void) {
    for (unsigned k = 0; k < 2; k++) {
        flight(2010);
        for (unsigned j = 0; j < 2; j++)
            set_checkpoint(&rigs[j], 911);
        spin(4);
        rigs[k].c.down = true;
        spin(42);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
        set_checkpoint(&rigs[!k], 910);
        spin(2);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
        spin(5);
        select_rig(k);
        assert(story_recovery(&rigs[k].c) == 910 && !common_checkpoint());
        set_checkpoint(&rigs[k], 910);
        spin(6);
        select_rig(k);
        assert(story_recovery(&rigs[k].c) == 910);
        rigs[k].c.down = false;
        spin(3);
        rigs[k].c.down = true;
        spin(10);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
        for (unsigned j = 0; j < 2; j++)
            set_checkpoint(&rigs[j], 911);
        spin(10);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
        /* Arrival only at the other pilot before KO is still old. */
        flight(2010);
        set_checkpoint(&rigs[!k], 910);
        spin(3);
        rigs[k].c.down = true;
        spin(3);
        set_checkpoint(&rigs[k], 910);
        spin(3);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
        /* A simultaneous wipe is never a revival opportunity. */
        flight(2010);
        rigs[0].c.down = rigs[1].c.down = true;
        spin(4);
        set_checkpoint(&rigs[0], 911);
        set_checkpoint(&rigs[1], 911);
        spin(4);
        select_rig(k);
        assert(!story_recovery(&rigs[k].c));
    }
    puts("reentry: fresh checkpoint after knockout, either pilot, no old/late marker, no second "
         "use or double loss");
}

static void retry_movie_test(void) {
    for (unsigned early = 0; early < 2; early++)
        for (unsigned mismatch = 0; mismatch < 2; mismatch++) {
            const uint32_t cell = 0x32000000;
            unsigned slow = !early;
            flight(7980);
            assert(admitted(0) && admitted(1));
            unseat(early);
            spin(3);
            enter(&rigs[early], 7980, 12);
            rigs[early].c.scene = cell;
            spin(10);
            assert(rigs[early].out.duo.arrival.cell == cell);
            /* First copy is parked in Play_Init while the other is still
               exiting its previous world, just as in the paired report. */
            for (unsigned k = 0; k < 68; k++) {
                assert(preplay(early, 200012));
                if (k == 64)
                    unseat(slow);
                spin(1);
            }
            enter(&rigs[slow], 7980, 13);
            rigs[slow].c.scene = cell;
            rigs[slow].state.xyz1000[0] = mismatch ? 30000 : 500;
            for (unsigned k = 0; k < 19; k++) {
                assert(preplay(early, 200012));
                spin(1);
                if (rigs[slow].controls.waiting)
                    rigs[slow].c.engine = false;
            }
            assert(!!rigs[slow].controls.waiting == !!mismatch);
            for (unsigned k = 0; k < 10; k++) {
                preplay(early, 200012);
                preplay(slow, 200012);
                spin(1);
            }
            for (unsigned i = 0; i < 2; i++) {
                assert(admitted(i) == !mismatch);
                assert(!!rigs[i].controls.cue_passed == !mismatch);
                assert(rigs[i].cache.me.cue.phase == (mismatch ? CINE_WAIT : CINE_PLAY));
            }
        }
    puts("retry: pre-play / arrival interlock in both orders; distinct spawn cannot match the same "
         "movie");
}

static void retry_flight_test(void) {
    const uint32_t valley = 0x32000000, opening = 0x0a000000;
    flight(2010);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        set_checkpoint(f, 910);
        f->c.scene = valley;
        put32(f->flow, 0xeb0, valley);
        f->pose_gap = true;
    }
    spin(6);
    assert(rigs[0].cache.me.cp_cell == valley && rigs[1].cache.input.agreed_cp == 910);
    rigs[0].c.down = true;
    spin(277);
    assert(!rigs[0].retries && !rigs[1].retries);
    rigs[1].c.down = true;
    spin(18);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
    spin(96);
    for (unsigned i = 0; i < 2; i++)
        assert(rigs[i].retries == 1 && rigs[i].cp_retries == 1);
    for (unsigned i = 0; i < 2; i++) {
        assert(rigs[i].controls.waiting && rigs[i].cache.me.duo.state == DUO_RECOVER);
        assert(!rigs[i].cache.departure.pending);
    }
    spin(64);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1);
    local_retry(0, 2, valley, -117000);
    local_retry(1, 3, valley, -117000);
    spin(10);
    assert(admitted(0) && admitted(1)); /* a real retry after the API no-op */
    /* CP evidence survives a rebase but never transfers to a new marker. */
    flight(2010);
    for (unsigned i = 0; i < 2; i++) {
        set_checkpoint(&rigs[i], 911);
        rigs[i].c.scene = opening;
        put32(rigs[i].flow, 0xeb0, opening);
    }
    spin(3);
    for (unsigned i = 0; i < 2; i++)
        rigs[i].c.scene = valley;
    spin(3);
    assert(rigs[0].cache.input.agreed_cp == 911);
    for (unsigned i = 0; i < 2; i++) {
        put32(rigs[i].flow, 0xea4, 2101100910u);
        rigs[i].c.down = true;
    }
    spin(56);
    for (unsigned i = 0; i < 2; i++) {
        assert(!rigs[i].retries && rigs[i].cache.me.cp == CP_UNKNOWN
               && rigs[i].cache.cp_reason == CK_CELL && rigs[i].defeats == 1);
    }
    /* Only an explicit, agreed full restart may disregard unknown data. */
    cycle(CAMPAIGN_RESTART, 0);
    spin(4);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(12);
    for (unsigned i = 0; i < 2; i++)
        assert(rigs[i].retries == 1 && !rigs[i].cp_retries);
    flight(2010);
    for (unsigned i = 0; i < 2; i++) {
        set_checkpoint(&rigs[i], 910);
        rigs[i].c.down = true;
    }
    rigs[1].refuse_reload = true;
    spin(4);
    cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
    spin(120);
    assert(!rigs[0].retries && rigs[1].retries == 1);
    /* Neither game loaded. Resume the actual loss rather than putting
       a synthetic pause over the native retry choices. */
    for (unsigned k = 0; k < 2; k++)
        assert(rigs[k].defeats == 1 && !rigs[k].controls.waiting);
    /* Both pilots independently use the native retry menu, with one reloading several seconds
     * later. */
    flight(2010);
    local_retry(0, 2, valley, -117000);
    spin(60);
    assert(!admitted(0) && !admitted(1) && rigs[0].controls.waiting);
    local_retry(1, 3, valley, -117000);
    spin(12);
    assert(admitted(0) && admitted(1) && !rigs[0].controls.waiting && !rigs[1].controls.waiting);
    assert((rigs[0].cache.me.duo.ticket & 255) == DUO_NATIVE);
    /* Different retry choices, then one more retry onto the same pad.
       Neither player needs another restart when the second catches up. */
    local_retry(1, 4, valley, -117000);
    spin(6);
    local_retry(0, 4, opening, 117804);
    spin(15);
    assert(!admitted(0) && !admitted(1));
    local_retry(1, 5, opening, 117620);
    spin(10);
    assert(admitted(0) && admitted(1));
    local_retry(0, 5, valley, -117000);
    local_retry(1, 6, valley, 1160070);
    spin(8);
    assert(!admitted(0) && !admitted(1)); /* same cell, different pads */
    rigs[1].state.xyz1000[0] = -117000;
    spin(10);
    assert(!admitted(0)); /* walking there is not a restart */
    local_retry(1, 7, valley, -117000);
    spin(10);
    assert(admitted(0) && admitted(1) && !rigs[0].retries && !rigs[1].retries);
    /* Do not keep a pre-rebase sample, or wait indefinitely for
       unrelated pads to become equal. */
    flight(2010);
    local_retry(0, 2, opening, 8821620);
    spin(2);
    assert(!rigs[0].cache.me.duo.arrival.cell);
    rigs[0].state.xyz1000[0] = 117620;
    local_retry(1, 3, opening, 217804);
    rigs[1].c.center[0] = 100.f;
    spin(10);
    assert(admitted(0) && admitted(1));
    assert(rigs[0].cache.me.duo.arrival.point[0] == 117620);
    flight(2010);
    local_retry(0, 2, opening, 117804);
    local_retry(1, 3, opening, 117804);
    for (int j = 0; j < 20; j++) {
        rigs[1].state.xyz1000[0] += 15000;
        spin(1);
    }
    rigs[1].state.xyz1000[0] = 117804;
    spin(10);
    assert(!admitted(0) && !admitted(1) && !rigs[1].cache.me.duo.arrival.cell);
    /* One stalled vote, one actual load followed by native recovery. */
    for (unsigned i = 0; i < 2; i++) {
        flight(2010);
        cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
        spin(10);
        assert(rigs[0].retries == 1 && rigs[1].retries == 1);
        local_retry(i, 2, opening, 117804);
        spin(75);
        assert(!admitted(0) && !admitted(1) && rigs[1 - i].controls.waiting);
        local_retry(1 - i, 3, opening, 117804);
        spin(10);
        assert(admitted(0) && admitted(1) && rigs[0].retries == 1 && rigs[1].retries == 1);
    }
    reset();
    for (unsigned i = 0; i < 2; i++)
        put32(rigs[i].journal, 8, 0);
    spin(5);
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    spin(7);
    assert(admitted(0) && admitted(1) && !rigs[1].cache.me.book);
    local_retry(0, 2, valley, -117000);
    local_retry(1, 3, valley, -117000);
    spin(10);
    assert(admitted(0) && admitted(1)); /* journal not open on either copy */
    put32(rigs[0].journal, 8, 5);
    spin(4);
    local_retry(0, 4, valley, -117000);
    local_retry(1, 5, valley, -117000);
    spin(10);
    assert(!admitted(0) && !admitted(1));
    /* Matching room/mode/spawn without shared departure is not proof. */
    reset();
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    spin(10);
    local_retry(0, 2, opening, 117804);
    local_retry(1, 3, opening, 117804);
    spin(20);
    assert(!admitted(0) && !admitted(1));
    flight(2010);
    enter(&rigs[0], 2010, 2);
    enter(&rigs[1], 2010, 3);
    spin(10);
    assert(!admitted(0) && !admitted(1)); /* generation jump alone */
    flight(2010);
    local_retry(0, 2, opening, 117804);
    local_retry(1, 3, opening, 117804);
    put32(rigs[1].entries[1], 0, 3);
    rigs[1].cache.book_at = 0;
    spin(14);
    assert(!admitted(0) && !admitted(1));
    puts("first flight: physical checkpoint, staggered wipe, failed retry escape, native menus, "
         "mixed pads, late pair denied");
}
