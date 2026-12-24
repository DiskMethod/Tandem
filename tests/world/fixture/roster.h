#ifndef TEST_WORLD_FIXTURE_ROSTER_H
#define TEST_WORLD_FIXTURE_ROSTER_H

typedef struct {
    uint32_t map, lane, number, think;
    int32_t npc;
    uint8_t family;
} Sample;

static WArea roster(Sample row) {
    int m = w_map(row.map);
    CHECK(m >= 0);
    uintptr_t seat = SEAT + row.lane * 16;
    if (fixture_seat && fixture_seat != SEAT && fixture_seat != seat)
        u64(fixture_seat, 0);
    fixture_seat = 0;
    uint32_t model = row.number / 10000;
    char text[16];
    CHECK(snprintf(text, sizeof(text), "c%04u_%04u", model, row.number % 10000) == 10);
    label(text);
    i32(BLOCK + 0x10, row.map);
    i32(BLOCK + 0x88, w_maps[m].count);
    i32(DATA + 0x84, row.map);
    i32(PARAM, row.npc);
    u64(NPC, IMAGE + (model ? ENEMY_TYPE : AC6_PLAYER_TYPE));
    u64(NPC + 0x10, seat);
    u64(seat, NPC);
    u8(seat + 8, 4);
    u8(seat + 9, 4);
    u64(CTRL, IMAGE + (model ? W_CAI : AC6_PLAYER_COMPONENT));
    u8(PARAM + 0x100 + 0x132, row.family);
    i32(NPC + 0x8c, model);
    i32(NPC + 0x90, model ? (row.family == 1 ? 7 : 5) : 3);
    if (!model) {
        u64(NPC + 0x4700, EXTRA + 0x6000);
        i32(EXTRA + 0x6008, 10000009);
        u64(NPC + 0x4710, CMD);
        u64(NPC + 0x4788, PARAM);
        i32(NPC + 0x4b8c, -1);
        u64(DATA + 0x28, DATA + 0x1000);
        u64(DATA + 0x1068, DATA + 0x1100);
        i32(DATA + 0x1108, row.think);
        i32(DATA + 0x60, -1);
        i32(CMD + 0x394, row.npc);
        i32(CMD + 0x398, row.think);
        u64(CMD + 0x3a0, HA);
    } else {
        u64(NPC + 0x4700, CMD);
        u64(NPC + 0x4718, PARAM);
        i32(NPC + 0x4720, row.think);
    }
    module(DMG, model ? W_DAMAGE : W_AC_DAMAGE, NPC);
    return (WArea){{BLOCK + 0x78, 0, 0, row.map}, SEAT, (unsigned)m};
}

#endif
