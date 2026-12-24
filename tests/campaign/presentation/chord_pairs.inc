static unsigned chord_probe(unsigned side, unsigned i, unsigned bits, bool first, unsigned fault) {
    select_rig(side);
    callback_clock = active->c.now;
    const Area *a = story_map(active->c.mission);
    const MomentRule *r = moments + moment_span(a)->first + i;
    bool native = bits + 1 == (1u << r->operand);
    build_moment(a, r, native);
    chord_fixture(a, r, bits);
    uint8_t (*p)[0x60] = active->phrase;
    switch (fault) {
        case 1:
            put64(p[0], 0, IMAGE + 0x12340);
            break;
        case 2:
            put8(p[0], 0x24, 1);
            break;
        case 3:
            put32(p[0], 0x38, 12345);
            break;
        case 4:
            ptr(p[1], 8, p[1]);
            break;
        case 5:
            put8(p[0], 0x19, 3);
            break;
        case 6:
            put8(active->moment_node, 0x24, 3);
            break;
        case 7:
            put32(p[2], 0x38, 10000);
            break;
        case 8:
            put32(p[2], 0x28, 1);
            break;
        case 9:
            put16(p[2], 0x40, 2);
            break;
    }
    assert(moment_observe((uintptr_t)active->moment_node, (uintptr_t)active->sensor_event,
                          MOMENT_GROUP, moment_tables[MOMENT_GROUP],
                          first ? MOMENT_FIRST : MOMENT_POLL, 0)
           == !fault);
    assert((active->moment_node[0x18] & 0xfe) == 0xb4);
    save_rig();
    return active->moment_node[0x18] & 1;
}

static void chord_pairs(void) {
    unsigned masks = 0, relays = 0, denied = 0, guards = 0;
    for (unsigned h = 0; h < CONTRACTS; h++) {
        const Contract *co = contracts + h;
        const Area *a = areas + co->area;
        const MomentSpan *s = moment_span(a);
        for (unsigned i = 0; i < s->count; i++) {
            const MomentRule *r = moments + s->first + i;
            const PhaseChord *g = phase_chord(a, r);
            if (!g)
                continue;
            moment_live(co->id);
            unsigned full = (1u << r->operand) - 1;
            for (unsigned fault = 1; fault <= (r->lead == MOMENT_STRIKE ? 9u : 6u); fault++) {
                assert(!chord_probe(0, i, 0, true, fault));
                assert(!rigs[0].mail.moments.sites[i].occurrence);
                guards++;
            }
            if (phase_actor(r)) {
                MomentWire w = {0};
                moment_offer(&w, i, 1, true);
                moment_publish(&w, i, true);
                assert(!moment_valid(a, &w, true));
                w.ending[g->channel] = 10;
                assert(moment_valid(a, &w, true)
                       && moment_valid(a, &w, false) == (r->lead == MOMENT_STRIKE));
                moment_offer(&w, i, 2, true);
                moment_publish(&w, i, true);
                assert(!moment_valid(a, &w, true));
            }
            for (unsigned x = 0; x <= full; x++)
                for (unsigned y = 0; y <= full; y++) {
                    unsigned bits[2] = {x, y};
                    moment_live(co->id);
                    test_controller[0] = test_controller[1] = 103;
                    for (unsigned k = 0; k < 2; k++)
                        assert(!chord_probe(k, i, bits[k], true, 0));
                    unsigned seen[2] = {0};
                    for (unsigned t = 0; t < 33; t++) {
                        clock_ms += 32;
                        step(0, 0);
                        step(1, 0);
                        for (unsigned k = 0; k < 2; k++)
                            seen[k] += chord_probe(k, i, bits[k] == full ? 0 : bits[k], false, 0);
                    }
                    for (unsigned k = 0; k < 2; k++) {
                        bool local = bits[k] == full;
                        bool permit = bits[!k] == full
                                      && (r->lead == MOMENT_STRIKE
                                              ? (bits[k] & 3) == 3
                                              : k == 1 && r->lead == MOMENT_PAIR && bits[k] != 0);
                        assert(seen[k] == (local || permit));
                        if (!local && permit)
                            ++relays;
                        if (!local && !permit)
                            ++denied;
                    }
                    masks++;
                }
            if (!phase_actor(r))
                continue;
            for (unsigned t = 0; t < 7; t++) {
                moment_live(co->id);
                test_controller[0] = 100;
                test_controller[1] = t == 0 ? 101 : 100;
                if (t == 1)
                    test_controller[0] = test_controller[1] = 70000;
                if (t == 2)
                    test_controller[1] = 0;
                if (t == 3)
                    aligned_ok = false;
                unsigned partial = r->lead == MOMENT_PAIR ? 1 : 3;
                assert(!chord_probe(0, i, full, true, 0) && !chord_probe(1, i, partial, true, 0));
                if (t == 4)
                    assert(!chord_probe(1, i, partial, true, 0)); /* new registration */
                bool local = false;
                for (unsigned z = 0; z < 30; z++) {
                    clock_ms += 34;
                    step(0, 0);
                    step(1, 0);
                    if (t == 5 && !z)
                        test_controller[0] = test_controller[1] = 101;
                    local |= chord_probe(0, i, 0, false, 0);
                    assert(!chord_probe(1, i, t == 6 ? 0 : partial, false,
                                        0)); /* prerequisites lost */
                }
                assert(local);
                guards++;
            }
        }
    }
    test_controller[0] = test_controller[1] = 0;
    assert(masks == 192 && relays == 6 && denied == 314 && guards == 63);
    printf(
        "Compound encounters: %u AND pairs, %u qualified relays, %u missing and %u guard cases.\n",
        masks, relays, denied, guards);
}

/* First contact is local, no ever-ready status bit on the wing.
   Expiring a hold must not erase a success or spend it twice. */
#include "tests/campaign/fixture/expiry.h"
