#include "tests/campaign/fixture/speech.h"

static void paired_line(unsigned k) {
    for (unsigned j = 0; j < 2; j++) {
        assert(request_line(j, k));
        assert(!line_done(j, false, false));
    }
    for (unsigned i = 0; i < 4; i++) {
        cycle(0, 0);
        for (unsigned j = 0; j < 2; j++)
            assert(!line_done(j, false, false));
    }
    for (unsigned j = 0; j < 2; j++) {
        RadioReader *r = &rigs[j].mail.radio;
        assert(r->node.scope && r->node.invite == r->node.scope);
    }
}

static void spectator_speech_test(void) {
    for (unsigned down = 0; down < 2; down++) {
        for (unsigned first = 0; first < 2; first++) {
            moment_live(3230);
            rigs[down].c.down = true;
            rigs[down].c.held_life = 19;
            spin(4);
            assert(rigs[down].out.down && !rigs[!down].out.down);
            paired_line(3);
            assert(!line_done(first, true, true));
            spin(3);
            assert(!line_done(!first, false, false) && !line_done(first, true, true));
            assert(!line_done(!first, true, true));
            spin(4);
            assert(line_done(first, true, true) && line_done(!first, true, true));
            for (unsigned i = 0; i < 2; i++)
                assert((rigs[i].mail.radio.node.finished & 255) == MS_PEER);
        }
        moment_live(3230);
        paired_line(3);
        rigs[down].c.down = true;
        rigs[down].c.held_life = 33;
        cycle(0, 0);
        assert(!line_done(down, false, false) && !line_done(!down, true, false));
        /* A different accepted speaker cannot release this as a match. */
        request_line(down, 4);
        assert(!line_done(down, false, false));
        spin(3);
        assert(line_done(!down, true, true)
               && (rigs[!down].mail.radio.node.finished & 255) != MS_PEER);
        moment_live(3230);
        paired_line(3);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.down = true;
            rigs[i].c.held_life = 50 + i;
        }
        spin(3);
        assert(line_done(down, true, true));
        assert((rigs[down].mail.radio.node.finished & 255) != MS_PEER);
    }
}

static void staggered_radio(void) {
    const Area *a = story_map(7930);
    const unsigned cues[] = {2300, 2700, 2800, 2900, 3000, 4400, 4800, 7200};
    const unsigned lag[] = {8917, 6548, 2733, 4742, 4982, 7542, 4484, 7210};
    for (unsigned fast = 0; fast < 2; fast++) {
        moment_live(7930);
        for (unsigned j = 0; j < sizeof cues / sizeof *cues; j++) {
            unsigned line = (10000u + a->mst) * 10000u + cues[j], k = radio_key(a, line);
            for (unsigned i = 0; i < 2; i++) {
                assert(request_cue(i, k, cues[j]));
                assert(!line_done(i, false, false));
            }
            for (unsigned n = 0; n < 4; n++) {
                cycle(0, 0);
                for (unsigned i = 0; i < 2; i++)
                    assert(!line_done(i, false, false));
            }
            for (unsigned ms = 0; ms < lag[j]; ms += 120) {
                assert(!line_done(fast, true, true));
                assert(!line_done(!fast, false, false));
                spin(1);
            }
            assert(!line_done(!fast, true, true));
            spin(4);
            for (unsigned i = 0; i < 2; i++) {
                assert(line_done(i, true, true));
                assert((rigs[i].mail.radio.node.finished & 255) == MS_PEER);
            }
            spin(1);
        }
    }
    RadioTx x = radio_cue(a, 22, 110907200);
    assert(x.key && radio_exact(a, x) == 110907200 && radio_together(a, x, x));
    assert(!radio_together(a, x, radio_cue(a, 23, 110907200)));
    assert(!radio_together(a, x, radio_cue(a, 22, 110902900)));
    assert(!radio_cue(a, 22, 110904800).ticket); /* typed release cannot alias */
    moment_live(7930);
    request_cue(0, 0, 7200);
    request_cue(1, 0, 2900);
    for (unsigned i = 0; i < 2; i++)
        assert(!line_done(i, false, false));
    spin(3);
    assert(line_done(0, true, true) && line_done(1, true, true));
    puts("Radio: exact lead-in, authored release and closing waits at observed skews, both roles.");
}

static void speech_test(void) {
    staggered_radio();
    spectator_speech_test();
    unsigned areas_seen = 0, covered = 0, keys = 0, seen = 0;
    for (unsigned j = 0; j < AREAS; j++) {
        const Area *area = &areas[j];
        const RadioSpan *span = radio_span(area);
        assert(sequence_area(area) && area->n_input + sequence_area(area)->count <= MAX_INPUTS);
        assert(!radio_key(area, 0) && !radio_rule(area, 0));
        if (!span)
            continue;
        areas_seen++;
        keys += span->count;
        for (unsigned ct = 0; ct < CONTRACTS; ct++) {
            if (contracts[ct].area != j)
                continue;
            moment_live(contracts[ct].id);
            covered++;
            for (unsigned k = 1; k <= span->count; k++) {
                unsigned first = seen++ % 2;
                paired_line(k);
                assert(!line_done(first, true, first));
                spin(1);
                assert(!line_done(first, true, first) && !line_done(!first, false, false));
                assert(!line_done(!first, true, !first));
                spin(4);
                for (unsigned i = 0; i < 2; i++) {
                    assert(line_done(i, true, i));
                    assert(!line_done(i, false, i));
                    assert((rigs[i].mail.radio.node.finished & 255) == MS_PEER);
                }
                cycle(0, 0);
                assert(rigs[0].out.speech.phase == MS_SHARED
                       && rigs[1].out.speech.phase == MS_SHARED);
            }
        }
    }
    assert(areas_seen == 38 && covered == 44 && keys == 459 && seen == 571);
    const Area *a = story_map(2010);
    assert(!radio_valid(a, (RadioTx){0}, (RadioRx){1, MS_POLL, 0}));
    assert(!radio_valid(a, (RadioTx){1, 255, 1}, (RadioRx){1, MS_POLL, 0}));
    assert(!radio_valid(a, (RadioTx){1, 1, 1}, (RadioRx){0, MS_SHARED, MS_PEER}));
    assert(!radio_valid(a, (RadioTx){1, 1, 1}, (RadioRx){1, MS_NATIVE, MS_PEER}));
    moment_live(2010);
    request_line(0, 1);
    assert(line_done(0, true, false)); /* no negative */
    assert((rigs[0].mail.radio.node.finished & 255) == MS_SKIPPED);
    moment_live(2010);
    paired_line(1);
    assert(!line_done(0, true, false));
    assert(!line_done(0, false, false));
    assert(line_done(0, true, false));
    assert((rigs[0].mail.radio.node.finished & 255) == MS_WITHDRAWN);
    moment_live(2010);
    paired_line(1);
    for (unsigned i = 0; i < (RADIO_EXACT_MS + 119) / 120; i++) {
        assert(!line_done(0, true, true) && !line_done(1, false, false));
        spin(1);
    }
    assert(line_done(0, true, true));
    assert((rigs[0].mail.radio.node.finished & 255) == MS_TIMEOUT);
    moment_live(2010);
    paired_line(1);
    put32(rigs[0].radio_channel, 4, 10);
    assert(line_done(0, true, false) && !rigs[0].mail.radio.node.scope);
    moment_live(2010);
    paired_line(1);
    request_line(0, 1);
    assert(!line_done(0, false, false));
    spin(2);
    assert(line_done(0, true, false)); /* wrong occurrence */
    moment_live(2010);
    paired_line(1);
    request_line(0, 2);
    assert(!line_done(0, false, false));
    spin(2);
    assert(line_done(0, true, false)); /* different line */
    moment_live(2010);
    paired_line(1);
    rigs[0].c.synced = false;
    spin(1);
    assert(line_done(0, true, false));
    moment_live(2010);
    paired_line(1);
    spin(1);
    cycle(CAMPAIGN_DECLINE, 0);
    assert(line_done(0, true, false));
    moment_live(2010);
    paired_line(1);
    rigs[0].mail.radio.turn[0] = (rigs[0].cache.input.token << 8) | 255;
    assert(!request_line(0, 1) && !request_line(0, 1));
    puts("Radio: 459 post-line keys, 571 mission instantiations across 44 contracts. Wrong "
         "context, turn, unobserved, timeout and retraction stay native.");
}

static void speech_network(unsigned runs) {
    unsigned early = 0, late = 0, peak = 0, paired = 0, lost = 0, duplicates = 0, shared = 0;
    for (unsigned j = 0; j < runs; j++) {
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 20789 + j * 761;
        for (unsigned i = 0; i < 2; i++) {
            Fixture *f = &rigs[i];
            f->c.send = radio_send;
            f->c.epoch = 1;
            f->c.guest = &f->guest;
            f->c.synced = true;
            assert(tc_open(&line.flow[i], 16367 + j * 17 + i, i == 0, clock_ms));
        }
        travel(4250, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2010, j * 2 + i + 1);
        travel(2700, 0, 0);
        assert(admitted(0) && admitted(1));
        for (unsigned round = 0; round < 3; round++) {
            unsigned first = (round + j) % 2, finished[2] = {0}, fired[2] = {0};
            finished[first] = 1260;
            finished[!first] = 1260 + 40 * (2 + (j + round) % 14);
            unsigned key = 1 + (j + round) % 10, agreements = 0;
            uint64_t token[2] = {0};
            for (unsigned t = 20; t <= 3800; t += 20) {
                for (unsigned i = 0; i < 2; i++) {
                    unsigned start = i == first ? 20 : 180;
                    if (t == start) {
                        token[i] = request_line(i, key);
                        assert(token[i]);
                    }
                    if (t >= start && !fired[i]
                        && line_done(i, t >= finished[i], t >= finished[i] && i)) {
                        fired[i] = t;
                        if (rigs[i].mail.radio.node.finished == ((token[i] << 8) | MS_PEER)) {
                            assert(t >= finished[!i]); /* not merely a prior MS_PEER */
                            agreements++;
                        }
                    }
                }
                if (round == 1)
                    line.blocked = t >= 1220 && t < 1380 ? 1u << first : 0;
                travel(20, 0, 0);
                if (fired[0] && fired[1])
                    break;
            }
            assert(fired[0] && fired[1]);
            shared += agreements == 2;
            paired += agreements;
            early += fired[first] < finished[!first];
            unsigned delta = fired[0] > fired[1] ? fired[0] - fired[1] : fired[1] - fired[0];
            if (delta > peak)
                peak = delta;
            late += delta > 300;
            line.blocked = 0;
            travel(400, 0, 0);
        }
        lost += line.drop;
        duplicates += line.duplicate;
    }
    printf("Radio: %u exchanges, %u paired exits (%u bilateral), %u early, %u skew >300ms, peak %u "
           "ms, %u losses, %u duplicates.\n",
           runs * 3, paired, shared, early, late, peak, lost, duplicates);
    assert(!early && paired >= runs * 5);
}
