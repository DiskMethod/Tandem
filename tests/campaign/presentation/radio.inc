#include "tests/campaign/fixture/radio.h"

static void pause_relay_test(unsigned count) {
    unsigned cases = 0;
    for (unsigned j = 1; j <= count; j++)
        for (unsigned mode = 0; mode < 4; mode++) {
            reset();
            memset(&line, 0, sizeof line);
            line.rng = 4247 * j + mode;
            unsigned side = j % 2;
            Fixture *owner = &rigs[side], *other = &rigs[!side];
            for (unsigned i = 0; i < 2; i++) {
                rigs[i].c.send = radio_send;
                rigs[i].c.epoch = 1;
                assert(tc_open(&line.flow[i], 3297 + j * 13 + i, i == 0, clock_ms));
            }
            travel(4500, 0, 0);
            enter(owner, 7920, side);
            enter(other, 7920, !side);
            travel(3100, 0, 0);
            assert(admitted(0) && admitted(1));
            /* A slow first admission may already have used a loading hold. */
            unsigned before = owner->resumes, prior = other->resumes;
            travel(1200, side ? 0 : CAMPAIGN_PAUSE, side ? CAMPAIGN_PAUSE : 0);
            assert(owner->controls.opened && other->controls.opened);
            uint64_t key = other->cache.pause_token;
            if (mode == 0)
                put64(owner->root, 0x68, 0);
            else
                put64(owner->root, 0x78, 128000);
            put64(other->root, 0x68, 0);
            travel(960, 0, 0);
            if (mode) {
                assert(other->cache.me.opened == PAUSE_BACK && owner->cache.me.pause
                       && owner->controls.resume == owner->cache.pause_token
                       && owner->resumes == before);
                if (mode == 2) {
                    native_start_button(!side, 7, 1);
                    travel(880, 0, 0);
                    assert(other->cache.pause_token && other->cache.pause_token != key
                           && other->controls.opened == other->cache.pause_token
                           && other->cache.me.opened == PAUSE_HELD && !owner->controls.resume);
                }
                if (mode == 3) {
                    line.blocked = 3;
                    travel(2200, 0, 0);
                    assert(owner->resumes == before && other->resumes == prior
                           && !owner->controls.resume && owner->controls.waiting
                           && other->controls.waiting);
                    cases++;
                    continue;
                }
                put64(owner->root, 0x78, 0);
                if (mode == 2) {
                    travel(520, 0, 0);
                    assert(owner->cache.me.pause && other->cache.me.pause);
                    put64(other->root, 0x68, 0);
                }
            }
            travel(1300, 0, 0);
            assert(!owner->cache.me.pause && !other->cache.me.pause && other->resumes == prior
                   && owner->resumes == before + (mode != 0) && !owner->controls.resume
                   && !other->controls.resume);
            cases++;
        }
    printf(
        "Resume relay: %u two-clock cases; simultaneous Back, covered, new generation and loss.\n",
        cases);
}

static void radio_test(void) {
    pause_relay_test(12);
    unsigned losses = 0, duplicates = 0, delivered = 0;
    for (unsigned j = 1; j <= 48; j++) {
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 7771 * j;
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 2011 + j * 11 + i, i == 0, clock_ms));
        }
        travel(4800, 0, 0);
        assert(rigs[0].cache.me.duo.armed && rigs[1].cache.me.duo.armed);
        unsigned early = j % 2;
        enter(&rigs[early], 2010, early);
        travel(3200, 0, 0);
        assert(!admitted(0) && !admitted(1) && rigs[early].controls.waiting);
        enter(&rigs[!early], 2010, !early);
        travel(2500, 0, 0);
        assert(admitted(0) && admitted(1));
        for (unsigned i = 0; i < 2; i++)
            set_checkpoint(&rigs[i], 911);
        travel(850, 0, 0);
        line.blocked = 3;
        travel(2070, 0, 0);
        assert(!admitted(0) && !admitted(1));
        line.blocked = 0;
        travel(2250, 0, 0);
        assert(admitted(0) && admitted(1));
        line.blocked = 1u << early;
        travel(11400, 0, 0);
        line.blocked = 0;
        travel(2500, 0, 0);
        for (unsigned i = 0; i < 2; i++) {
            assert(!admitted(i) && rigs[i].cache.me.duo.state == DUO_RECOVER);
            assert(!rigs[i].retries && rigs[i].controls.waiting);
        }
        travel(850, early ? 0 : CAMPAIGN_RETRY, early ? CAMPAIGN_RETRY : 0);
        assert(!rigs[0].retries && !rigs[1].retries);
        travel(20, early ? CAMPAIGN_CONFIRM : 0, early ? 0 : CAMPAIGN_CONFIRM);
        /* A fast wing can already be in its new generation when the host
           first receives proof that the restart command succeeded. */
        for (unsigned k = 0; k < 180; k++) {
            travel(20, 0, 0);
            for (unsigned i = 0; i < 2; i++)
                if (rigs[i].retries && rigs[i].c.epoch < 200)
                    enter(&rigs[i], 2010, 100 + i);
        }
        for (unsigned i = 0; i < 2; i++) {
            assert(rigs[i].cp_retries == 1 && rigs[i].retries == 1);
            assert(admitted(i) && !rigs[i].controls.waiting);
        }
        losses += line.drop;
        duplicates += line.duplicate;
        delivered += line.delivered;
    }
    printf("packet integration: 48 two-clock runs, %u delivered, %u lost or blocked, %u "
           "duplicates, both request directions\n",
           delivered, losses, duplicates);
}
