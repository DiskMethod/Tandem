#ifndef TEST_WORLD_FIXTURE_ENCOUNTER_H
#define TEST_WORLD_FIXTURE_ENCOUNTER_H
#include "tests/world/fixture/roster.h"

static inline uint8_t shield_write(const void *src, void *out, uint64_t n, uint32_t *used) {
    CHECK(n >= 4);
    memcpy(out, (const uint8_t *)src + 0x84, 4);
    *used = 4;
    return 1;
}

static inline uint8_t shield_read(uintptr_t module, const void *data, uint64_t n) {
    CHECK(module == SHIELD && n == 4);
    put(module + 0x84, data, 4);
    return 1;
}

static inline uintptr_t event_lookup(const uint32_t *key, uintptr_t unused, uint32_t *other) {
    CHECK(!unused && !other && !key[1] && key[2] == 65535);
    if (test_subject)
        return test_subject == key[0] ? NPC : 0;
    return key[0] == 2106800800u || key[0] == 2110900800u ? NPC : 0;
}

static inline void resistant(const uint32_t *key, uint8_t value) {
    CHECK(event_lookup(key, 0, NULL) == NPC && value <= 1);
    u8(DATA + 0x384, (integer(DATA + 0x384) & ~1) | value);
}

static inline void invulnerable(const uint32_t *key, uint8_t value) {
    CHECK(event_lookup(key, 0, NULL) == NPC && value <= 1);
    u8(NPC + 0x365, (integer(NPC + 0x365) & ~32) | (value << 5));
}

static inline void ratio(uintptr_t data, float v) {
    CHECK(data == DATA && v >= 0.f && v <= 1.f);
    f32(DATA + 0x2c8, v);
    u8(DATA + 0x384, (integer(DATA + 0x384) & ~12) | 8);
}

static inline uint8_t grant(uintptr_t actor, int32_t id) {
    CHECK(actor == NPC && (id == 62503000 || id == 9991001 || (test_subject && id == test_marker)));
    u64(EFFECTS + 8, STATUS);
    i32(STATUS, id);
    u64(STATUS + 8, PARAM + 0x500);
    return 1;
}

static inline uint8_t remove_effect(uintptr_t actor, int32_t id) {
    CHECK(actor == NPC && integer(STATUS) == id);
    u64(EFFECTS + 8, 0);
    return 1;
}

static inline void encounter(bool host, bool ice) {
    unsigned prior = count;
    initialize(host);
    w_cancel();
    w_clear_service();
    count = host ? 0 : prior;
    memset(&w_run, 0, sizeof(w_run));
    ctx.mission = ctx.peer_mission = self.mission = game.mission = ice ? W_ICE : W_REDGUNS;
    u64(SEAT, 0);
    const WRoute *route = w_route(ctx.mission);
    const WSubject *named = w_subject(route, 800);
    CHECK(named && named->named && named->count == 1 && w_route_map(route) >= 0);
    unsigned lane = w_members[named->first] - w_maps[w_route_map(route)].first;
    (void)roster(ice ? (Sample){0x01065000, lane, 62500000, 62500000, 62501000, 1}
                     : (Sample){0x010a5a00, lane, 1, 11601001, 11601001, 0});
    u64(NPC + 0x308, EFFECTS);
    u64(EFFECTS, IMAGE + W_EFFECT_OWNER);
    u64(EFFECTS + 0x10, NPC);
    if (host)
        grant(NPC, ice ? 62503000 : 9991001);
    if (ice) {
        u64(MOD + 0x148, SHIELD);
        module(SHIELD, W_BARRIER, NPC);
        f32(SHIELD + 0x60, 3000.f);
        f32(SHIELD + 0x84, host ? 1200.f : 3000.f);
        if (host) {
            u8(NPC + 0x365, 32);
            u8(DATA + 0x384, 9);
            f32(DATA + 0x2c8, .8f);
        }
    }
    step(123);
    CHECK(ws.units == 1 && world_encounter(&ctx) && world_event(&ctx, 800) == host);
}

#endif
