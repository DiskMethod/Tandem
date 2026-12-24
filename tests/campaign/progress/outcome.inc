#include "tests/campaign/fixture/result.h"

static void result_garage(void) {
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.world = false;
        f->c.mission = f->state.mission = 9001;
        f->c.mission_view = (uintptr_t)f->view;
        f->c.epoch++;
    }
    spin(9);
}

#include "tests/campaign/progress/result_gaps.inc"
#include "tests/campaign/progress/spectator_results.inc"
static unsigned path_events;

static void read_path(const char *name, int64_t id, int64_t tag, int64_t mask) {
    if (strcmp(name, "story.result-path"))
        return;
    assert(id == 2120 && tag == story.me.outcome.stamp && mask == story.outcome.path);
    ++path_events;
}

static void path_test(void) {
    const StoryTalkCall ask = {.code = 27, .query = 1};
    StoryTalkCall state = {.code = 319, .query = 1, .known = 1, .argc = 1, .arg = {116}};
    assert(path_bit(&state, 1) == PATH_STATUS && !path_bit(&state, 0));
    state.arg[0] = 131;
    assert(!path_bit(&state, 1));
    state.arg[0] = 116;
    state.known = 0;
    assert(!path_bit(&state, 1));
    state.known = 1;
    state.argc = 2;
    assert(!path_bit(&state, 1));
    assert(!path_bit(&ask, 0) && !path_bit(&ask, 11));
    for (unsigned i = 0; i < 2; i++) {
        flight(2120);
        spin(6);
        assert(admitted(i));
        active->c.report = read_path;
        unsigned before = path_events;
        uint64_t token = story.outcome.token;
        OutcomeWire r = story.me.outcome;
        assert(token && !story.outcome.path);
        callback_clock = atomic_load(&bridge.outcome_until);
        path_record(token, PATH_READ_FAIL);
        callback_clock = active->c.now;
        path_record(token + (1u << 24), PATH_READ_WIN);
        assert(atomic_load(&bridge.result_path) == (token << 8));
        path_record(token, path_bit(&ask, 1));
        path_record(token, PATH_AP);
        save_rig();
        spin(5);
        select_rig(i);
        assert(story.outcome.path == PATH_AP && path_events == before + 1);
        assert(!memcmp(&r, &story.me.outcome, sizeof r) && !story.split_stamp && !story.me.due);
        path_record(token, PATH_CALL_FAIL);
        save_rig();
        result_garage();
        select_rig(i);
        assert(path_events == before + 2 && story.outcome.path == (PATH_AP | PATH_CALL_FAIL));
        path_record(token, PATH_READ_FAIL);
        assert(!atomic_load(&bridge.result_path) && !story.outcome.token);
    }
}

static unsigned blocks[2][7][2], missing_tallies;

static void read_tally_test(const char *name, int64_t a, int64_t b, int64_t c) {
    unsigned wing = !active->c.host;
    bool enemy = !strcmp(name, "story.bounty");
    if (!strcmp(name, "story.untallied")) {
        missing_tallies++;
        return;
    }
    if (!enemy && strcmp(name, "story.special"))
        return;
    assert(a > 0 && (uint64_t)a < (UINT64_C(1) << 53) && (a >> 21) == story.me.outcome.stamp);
    assert(((a >> 7) & 16383) == active->c.mission && !(a & 64));
    unsigned stage = a & 63;
    assert(stage >= TALLY_START && stage <= TALLY_CYCLE);
    assert(!blocks[wing][stage][enemy]++);
    for (unsigned j = 0; j < 8; j++) {
        unsigned k = j + 8 * enemy, units = ((j < 4 ? b : c) >> ((j % 4) * 12)) & 4095;
        assert(units == (k == 15 ? 4095 : 11 * k + wing));
    }
}

static bool torn_tally(uintptr_t p, void *out, size_t n) {
    if (!memory(p, out, n))
        return false;
    if (p == (uintptr_t)active->tally + 0x4c)
        active->tally[0x4c] ^= 1;
    return true;
}

static unsigned loss_seen, loss_total;

static void test_watch_loss(const char *name, int64_t a, int64_t b, int64_t c) {
    if (strcmp(name, "story.loss-input"))
        return;
    assert(a == story.me.live && b == story.me.outcome.stamp);
    const uint16_t *row = loss_flags(story.me.live);
    assert(row);
    unsigned j = 0;
    while (j < 4 && row[j] != c)
        j++;
    assert(j < 4 && row[j] && !(loss_seen & (1u << j)));
    loss_seen |= 1u << j;
    loss_total++;
}

static void loss_input_test(void) {
    unsigned count = 0;
    loss_total = 0;
    for (unsigned k = 0; k < CONTRACTS; k++) {
        unsigned mission = contracts[k].id;
        const uint16_t *ids = loss_flags((uint16_t)mission);
        if (!ids)
            continue;
        count++;
        for (unsigned side = 0; side < 2; side++) {
            moment_live(mission);
            select_rig(side);
            active->c.report = test_watch_loss;
            uint64_t token = story.outcome.token;
            assert(token && !story.outcome.losses && !story.outcome.path);
            OutcomeWire prior = story.me.outcome;
            unsigned target = 0;
            loss_seen = 0;
            loss_record(token + (1u << 24), ids[0]);
            loss_record(token, 0);
            loss_record(token, 10000);
            callback_clock = atomic_load(&bridge.outcome_until);
            loss_record(token, ids[0]);
            callback_clock = active->c.now;
            assert(atomic_load(&bridge.loss_reads) == token << 8);
            for (unsigned i = 0; i < 4 && ids[i]; i++) {
                assert(milestone_index(milestone_span(story_map(mission)), ids[i]) < 0);
                loss_record(token, ids[i]);
                loss_record(token, ids[i]);
                target |= 1u << i;
            }
            save_rig();
            spin(4);
            select_rig(side);
            assert(loss_seen == target && story.outcome.losses == target
                   && !memcmp(&prior, &story.me.outcome, sizeof prior) && !story.split_stamp
                   && !story.me.due && !story.outcome.path);
            save_rig();
            result_garage();
            select_rig(side);
            loss_record(token, ids[0]);
            assert(!atomic_load(&bridge.loss_reads));
        }
    }
    assert(count == 11 && loss_total == 32);
    puts("Loss observers: 16 route inputs across 11 contracts, both roles; unchanged decisions.");
}

static void result_test(void) {
    path_test();
    loss_input_test();
    spectator_result_test();
    StoryTalkCall begin = {.code = 218}, finish = {.code = 219};
    StoryTalkCall clear = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 1, 1}};
    StoryTalkCall offer = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}};
    StoryTalkCall normal = {.code = 225, .argc = 3, .known = 7, .arg = {0, 1, 1}};
    StoryTalkCall other = {.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}};
    StoryTalkCall handoff = {.code = 253, .argc = 1, .known = 1, .arg = {4200}};
    StoryTalkCall loop = {.code = 254};
    PointBook book;
    uint64_t prior = 0;
    for (unsigned k = 0; k < CONTRACTS; k++) {
        const Contract *x = &contracts[k];
        const SequenceArea *s = sequence_area(&areas[x->area]);
        flight(x->id);
        cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
        spin(4);
        assert(admitted(0) && admitted(1));
        memset(blocks, 0, sizeof blocks);
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            f->c.report = read_tally_test;
            ptr(f->profiles, 0x48, f->tally);
            for (unsigned j = 0; j < 16; j++)
                put32(f->tally, 0x4c + 4 * j, j == 15 ? 4095 : 11 * j + i);
            put32(f->journal, 8, 1);
            put32(f->entries[0], 4, x->id);
            result_command(i, begin, ESD_BEGIN);
            result_command(i, clear, ESD_CLEAR);
            result_command(i, handoff, x->follow ? ESD_FOLLOW : 0);
            result_command(i, loop, s->ending ? ESD_CYCLE : 0);
            if (!s->ending && !x->follow)
                result_command(i, normal, ESD_RESULTS);
            result_command(i, finish, ESD_END);
            /* A command racing teardown of a previous attempt is inert. */
            select_rig(i);
            outcome_record(prior, ESD_OTHER);
            assert(!(atomic_load(&bridge.outcome) & ESD_OTHER));
            save_rig();
        }
        rigs[0].drops = 2;
        spin(5);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            for (unsigned b = 0; b < 2; b++) {
                assert(blocks[i][TALLY_CLEAR][b] == 1);
                assert(blocks[i][s->ending   ? TALLY_CYCLE
                                 : x->follow ? TALLY_FOLLOW
                                             : TALLY_RESULTS][b]
                       == 1);
            }
            assert(!missing_tallies);
            Campaign bad = active->c;
            const OutcomeWire *r = &story.me.outcome;
            uint8_t earlier[0xa0];
            memcpy(earlier, active->tally, sizeof earlier);
            bad.epoch++;
            tally_trace(&bad, &story.outcome, r, 0, 1);
            bad = active->c;
            bad.read = torn_tally;
            tally_trace(&bad, &story.outcome, r, 0, 1);
            memcpy(active->tally, earlier, sizeof earlier);
            put32(active->tally, 0x4c, 4096);
            tally_trace(&active->c, &story.outcome, r, 0, 1);
            memcpy(active->tally, earlier, sizeof earlier);
            put32(active->backend.record, 0x48, 9001);
            tally_trace(&active->c, &story.outcome, r, 0, 1);
            put32(active->backend.record, 0x48, x->id);
            assert(missing_tallies == 4 && !memcmp(earlier, active->tally, sizeof earlier));
            missing_tallies = 0;
            active->c.report = NULL;
        }
        prior = rigs[1].cache.outcome.token;
        assert(same_outcome(&rigs[0].out.outcome, &rigs[1].out.outcome));
        OutcomeWire wrong = rigs[0].out.outcome;
        assert(outcome_route(&wrong) == (s->ending ? 4 : x->follow ? 3 : 1));
        wrong.mode = MODE_REPLAY;
        assert(outcome_valid(&wrong) == (!x->follow && !s->ending));
        wrong.stamp = 0;
        assert(!outcome_valid(&wrong));
        result_garage();
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(!atomic_load(&bridge.outcome));
            assert(story.outcome.expected == bit_for(x->id));
            assert(story.me.due == x->id);
            assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
        }
        put32(rigs[0].entries[0], 0, 3);
        spin(7);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(story.outcome.last == BOOK_SPLIT);
            assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
        }
        put32(rigs[1].entries[0], 0, 3);
        spin(8);
        for (unsigned i = 0; i < 2; i++) {
            select_rig(i);
            assert(!story.outcome.expected && !story.me.due);
            assert(story.outcome.last
                   == (s->ending   ? BOOK_CYCLE
                       : x->follow ? BOOK_CHAIN
                                   : BOOK_AGREE));
            assert(!!(story_point_facts(&active->c, &book) & PR_BOOKS)
                   == (!s->ending && !x->follow));
        }
        if (s->ending) {
            /* Both pilots received credit but the callback is still
               pending. Neither identical old record can be promoted. */
            spin(54);
            assert(rigs[0].cache.outcome.warned && rigs[1].cache.outcome.warned);
            put32(rigs[0].profiles, 0x170, 1);
            spin(6);
            assert(rigs[0].cache.outcome.last == BOOK_SPLIT
                   && rigs[1].cache.outcome.last == BOOK_SPLIT);
            put32(rigs[1].profiles, 0x170, 1);
            spin(6);
            for (unsigned i = 0; i < 2; i++) {
                select_rig(i);
                assert(!story.me.handoff && !story.me.credit && !story.await_credit);
                assert(story_point_facts(&active->c, &book) & PR_BOOKS);
            }
        }
    }
    flight(2010);
    result_command(0, clear, ESD_CLEAR);
    result_command(0, normal, ESD_RESULTS);
    result_command(1, offer, ESD_OFFER);
    result_command(1, other, ESD_OTHER);
    put32(rigs[0].entries[0], 0, 3);
    result_garage();
    spin(52);
    for (unsigned i = 0; i < 2; i++) {
        select_rig(i);
        assert(story.outcome.warned && story.outcome.last == BOOK_SPLIT);
        assert(story_issue() == ISSUE_RECORDS);
        assert(!(story_point_facts(&active->c, &book) & PR_BOOKS));
    }
    put32(rigs[1].entries[0], 0, 3);
    spin(6);
    for (unsigned i = 0; i < 2; i++) {
        select_rig(i);
        /* A disagreement in transient command routes is a diagnostic,
           never a veto over identical, positively observed journals. */
        assert(story.outcome.last == BOOK_BRANCH);
        assert(story_issue() == ISSUE_NONE);
        assert(story_point_facts(&active->c, &book) & PR_BOOKS);
    }
    reset();
    spin(5);
    for (unsigned i = 0; i < 2; i++) {
        enter(&rigs[i], 2010, i);
        rigs[i].state.replay = 1;
    }
    spin(6);
    result_command(0, clear, ESD_CLEAR);
    result_command(0, normal, ESD_RESULTS);
    spin(2);
    result_garage();
    select_rig(0);
    assert(story.me.outcome.mode == MODE_REPLAY && !story.outcome.expected);
    assert(story_point_facts(&active->c, &book) & PR_BOOKS);
    puts("Outcomes: 59 contracts, 3 ending cycles, 1 forced successor, ambiguous owners, delayed "
         "writes, split branches, replay");
    result_gap_test();
}
