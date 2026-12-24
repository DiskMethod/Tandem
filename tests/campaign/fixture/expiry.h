#ifndef TEST_CAMPAIGN_FIXTURE_EXPIRY_H
#define TEST_CAMPAIGN_FIXTURE_EXPIRY_H
#include "tests/campaign/fixture/moments.h"

static void phase_expiry(void) {
    for (unsigned i = 0; i < 6; i++) {
        uint8_t nodes[2][0x48] = {{0}}, events[2][0x90] = {{0}};
        uintptr_t node = (uintptr_t)nodes[0], event = (uintptr_t)events[0];
        moment_live(3230);
        select_rig(1);
        uint64_t token = bridge.active;
        unsigned slot = 0;
        const Area *a = story_map(3230);
        while (slot < a->n_input
               && (sensors[a->input + slot].kind != BOSS_EFFECT
                   || phase_member(sensors + a->input + slot)))
            slot++;
        assert(slot < a->n_input && bridge.encounter == token);
        nodes[0][0x18] = 0xb1;
        encounter_input(token, slot, BOSS_EFFECT, true, node, event, nodes[0] + 0x18);
        assert(nodes[0][0x18] == 0xb0);
        uint64_t occ = bridge.cycle[slot];
        if (i == 0)
            bridge.native_only[slot] = occ;
        if (i == 1)
            bridge.encounter = 0;
        if (i >= 2)
            bridge.passed[slot] = occ;
        if (i == 3)
            node = (uintptr_t)nodes[1];
        if (i == 4)
            event = (uintptr_t)events[1];
        bool replacement = i == 5;
        volatile uint8_t *value = (volatile uint8_t *)(node + 0x18);
        encounter_input(token, slot, BOSS_EFFECT, replacement, node, event, value);
        assert((*value & 1) == (i < 3));
        *value &= 0xfe;
        encounter_input(token, slot, BOSS_EFFECT, false, node, event, value);
        assert(!(*value & 1));
    }
    puts("Phase expiry: one original, one local fallback, no transfer to another wait or node.");
}

#endif
