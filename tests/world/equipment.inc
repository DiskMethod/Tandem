#include "tests/world/fixture/roster.h"

static void equipment(void) {
    count = 0;
    initialize(true);
    (void)roster((Sample){0x01001e00, 0, 1, 12601000, 12601000, 0});
    step(288);
    uint64_t key = world_key(&ctx, HA);
    CHECK(key && world_handle(&ctx, w_key(0x01001e00, 0, 1, 12601000)) == HA && ws.units == 1);
    uintptr_t chamber = WEAPON + 0x10, live = chamber + 0x48, definition = PARAM + 0x500;
    u64(chamber, NPC);
    u8(chamber + 0x28, 0);
    u8(live, 1);
    i32(live + 12, 10010100);
    u64(live + 16, definition);
    i32(definition + 4, 10110);
    LaunchPermit p = {.behavior = 110110000,
                      .projectile = 10110000,
                      .attack = -1,
                      .alternate = -1,
                      .hand = 0,
                      .lock = -1,
                      .dummy = 300};
    uintptr_t actor;
    uint64_t h;
    CHECK(world_projectile(&ctx, key, &p, &actor, &h) && actor == NPC && h == HA);
    CHECK(world_emitter(&ctx, key, NPC, HA, &p) == WE_AC);
    CHECK(world_emitter(&ctx, key, NPC, HA + 1, &p) == WE_EXPIRED);
    /* Preserve the normal weapon when a part number, owner, bank, or
       local graph is not the observed multi-stage source. */
    LaunchPermit volley = p;
    volley.behavior = 121000002;
    const TdVolley *rule = td_volley(volley.behavior);
    CHECK(rule && !td_volley(121000100) && !td_volley(121000007));
    uintptr_t head = GRAPH + 0x5200, slot = head + 0x200 + 96 + 160 * rule->ordinal;
    i32(chamber + 0x268, volley.behavior);
    i32(chamber + 0x14, volley.projectile);
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    i32(live + 12, (int32_t)rule->part);
    i32(definition + 4, (int32_t)rule->family);
    CHECK(world_projectile(&ctx, key, &volley, &actor, &h));
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    i32(head + 4, rule->rows);
    i32(slot, (int32_t)rule->authored);
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_VOLLEY);
    volley.hand = 255;
    volley.lock = -1;
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_VOLLEY);
    i32(chamber + 0x268, volley.behavior + 1);
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    volley.lock = 0;
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    i32(chamber + 0x268, volley.behavior);
    volley.lock = -1;
    volley.hand = 1;
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    volley.hand = 0;
    i32(slot, (int32_t)rule->authored + 1);
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    i32(slot, (int32_t)rule->authored);
    i32(chamber + 0x264, 1);
    CHECK(world_emitter(&ctx, key, NPC, HA, &volley) == WE_AC);
    i32(chamber + 0x264, 0);
    i32(live + 12, 10010100);
    i32(chamber + 0x268, 0);
    i32(chamber + 0x14, 0);
    i32(head + 4, 8);
    i32(definition + 4, 10120);
    CHECK(!world_projectile(&ctx, key, &p, &actor, &h));
    i32(definition + 4, 10110);
    i32(chamber + 0x264, 1);
    CHECK(!world_projectile(&ctx, key, &p, &actor, &h));
    uintptr_t extra = WEAPON + 0x10 + 31 * 0x480;
    /* Move the selected credential to a non-network slot, reached by
       the hand selector rather than a remote array index. */
    u64(extra, NPC);
    u8(extra + 0x28, 31);
    u8(extra + 0x48, 1);
    i32(extra + 0x54, 10010100);
    u64(extra + 0x58, definition);
    p.hand = 255;
    p.lock = 31;
    CHECK(world_projectile(&ctx, key, &p, &actor, &h));
    p.hand = 31;
    CHECK(!world_projectile(&ctx, key, &p, &actor, &h));
    p.hand = 255;
    p.lock = -1;
    CHECK(!world_projectile(&ctx, key, &p, &actor, &h));
    i32(extra + 0x268, p.behavior);
    i32(extra + 0x14, p.projectile);
    CHECK(world_projectile(&ctx, key, &p, &actor, &h));
    i32(EXTRA + 0x6008, 1);
    CHECK(!world_key(&ctx, HA));
    puts("scripted AC versus human, bank-specific weapon variation, exact unmounted chamber and "
         "slot 31.");
}
