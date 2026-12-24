#ifndef TEST_WORLD_FIXTURE_TUNING_H
#define TEST_WORLD_FIXTURE_TUNING_H
#include "tests/world/fixture/encounter.h"

static void calibrated(unsigned level, bool friendly) {
    count = 0;
    encounter(true, true);
    count = 0;
    ctx.difficulty = level;
    ctx.epoch += 10;
    i32(PARAM + 0x100 + 0x58c, 62500000);
    i32(PARAM + 0x1020, 4250);
    i32(DATA + 0x278, 105000);
    i32(DATA + 0x27c, 210000);
    i32(DATA + 0x280, 210000);
    u8(DATA + 0x384, 0);
    u8(NPC + 0x365, 0);
    allied = friendly;
    step(187);
}

#endif
