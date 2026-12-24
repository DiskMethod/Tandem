/* Paired replay of an interest boundary. All times, native calls,
   AP and actors are synthetic, using the production scheduler. */
#include "tests/world/fixture.h"
static unsigned acquired, dropped;

static uintptr_t map_location(uintptr_t manager, const uint32_t *key) {
    CHECK(manager == MGR && *key == OPENER_MAP);
    return BLOCK;
}

static void range_write(uintptr_t actor, float radius) {
    CHECK(actor == NPC);
    if (radius < 0) {
        dropped++;
        f32(NPC + 0x378, -1);
        f32(NPC + 0x37c, -1);
    } else {
        CHECK(radius >= 10 && radius <= 18500.f);
        acquired++;
        f32(NPC + 0x378, (radius - 10) * (radius - 10));
        f32(NPC + 0x37c, radius * radius);
    }
}

static void place_at(float distance) {
    f32(BODY + 0x60, distance);
    f32(NPC + 0x4254, distance * distance);
    f32(NPC + 0x4258, 0);
}

static void visit(uint64_t time) {
    ctx.now = w_test_time = time;
    ctx.pose_sender = ctx.pose_data = time;
    od_regions(&ctx, false);
}

static void prepare_zone(bool existing) {
    od_retire_zones();
    count = 0;
    initialize(true);
    acquired = dropped = 0;
    od.read = get;
    oz_map_stub = map_location;
    oz_radius_stub = range_write;
    ctx.peer_scene = ws.peer_scene = ctx.scene;
    ctx.peer_xyz[0] = 920000;
    f32(BLOCK + 0xf0, 1000.f * 1000);
    f32(BLOCK + 0xf4, 1500.f * 1500);
    f32(BLOCK + 0xf8, 1100.f * 1100);
    f32(BLOCK + 0xfc, 1650.f * 1650);
    f32(NPC + 0x378, -1);
    f32(NPC + 0x37c, -1);
    u8(CTRL + 0x118, 15);
    unsigned i = ws.active[0];
    if (existing) {
        place_at(1070);
        i32(NPC + 0x330, 511);
        w_track(i)->pace.position[0] = 1070;
    } else {
        u8(SEAT + 8, 0);
        u8(SEAT + 9, 0);
        place_at(1190);
        i32(NPC + 0x330, 499);
        i32(NPC + 0x4274, 12);
    }
    visit(132);
    CHECK(!acquired);
    visit(230);
    CHECK(acquired == 1 && !dropped);
    u8(SEAT + 8, 4);
    u8(SEAT + 9, 4);
    i32(NPC + 0x330, 511);
    i32(NPC + 0x4274, 0);
    visit(330);
    CHECK(od_zone[0].delivered && od_zone[0].radius);
}

static void boundary(bool existing) {
    prepare_zone(existing);
    place_at(1099);
    visit(433);
    CHECK(!dropped);
    place_at(1101.62f);
    visit(525);
    CHECK(!dropped);
    place_at(1000);
    visit(643);
    CHECK(!dropped);
    place_at(998);
    visit(751);
    CHECK(dropped == 1 && !od_zone[0].radius);
}

static void settlement(unsigned outcome) {
    prepare_zone(false);
    unsigned i = ws.active[0];
    WTrack *t = w_track(i);
    i32(DATA + 0x278, 0);
    u8(CTRL + 0x118, 0);
    visit(440);
    CHECK(!dropped && od_zone[0].finishing && !hp());
    t->drains = 1;
    t->phase = W_DRAINED;
    visit(677);
    visit(2807);
    CHECK(!dropped && acquired == 1);
    switch (outcome) {
        case 0:
            t->terminal = true;
            u8(NPC + 0x366, 1);
            break;
        case 1:
            t->life++;
            break;
        case 2:
            ctx.peer_down = true;
            break;
        case 3:
            i32(DATA + 0x278, 102);
            break;
        case 4:
            ctx.now = 5000;
            break;
    }
    visit(ctx.now + 120);
    CHECK(dropped == 1 && acquired == 1 && !od_zone[0].radius);
}

static void short_gap(void) {
    count = 0;
    initialize(true);
    WPacket on = emitted[0];
    size_t bytes = length[0];
    on.row[0].health = 5;
    initialize(false);
    ctx.peer_scene = ws.peer_scene = ctx.scene;
    on.header.scene = ctx.scene;
    CHECK(world_receive(&ctx, W_MOTION, &on, bytes));
    step(116);
    unsigned i = ws.active[0];
    CHECK(hp() == 5 && wc_matches(i, HA));
    uint64_t time = w_track(i)->authority;
    WPacket gap = on;
    ++gap.header.serial;
    WFrame *f = gap.row;
    *f = (WFrame){.key = opener,
                  .lifetime = on.row[0].lifetime,
                  .health = 5,
                  .base = 102,
                  .maximum = 102,
                  .rotation = {0, 0, 0, 32767}};
    CHECK(world_receive(&ctx, W_EDGE, &gap, bytes));
    step(189);
    CHECK(w_track(i)->authority == time && wc_matches(i, HA));
    w_enemy_hit(DMG, PILOT, HIT);
    CHECK(hp() == 5);
    step(time + W_AUTH_MS + 1);
    CHECK(!wc_matches(i, HA));
    CHECK(w_claim(0, DMG, PILOT, HIT, &(WContact){0}, 0) == W_ORIGINAL);
}

int main(void) {
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    boundary(false);
    boundary(true);
    for (unsigned j = 0; j < 5; j++)
        settlement(j);
    short_gap();
    world_stop();
    puts("Area handoff: loaded and entering; 5 AP during neutral update; real expiry; endpoint, "
         "timeout and replacement.");
}
