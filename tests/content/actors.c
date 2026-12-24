/* Local data structures only. Compile unchanged against both profiles. */
#include "tests/world/fixture.h"
#include "tests/world/fixture/tuning.h"
#include "tests/world/fixture/roster.h"

int main(void) {
    CHECK(w_build_index());
    CHECK(w_install(IMAGE, &mock, get) && hook_count == 6);
    w_ready = true;
    int map = w_map(OPENER_MAP);
    CHECK(map >= 0);
    const WMap *m = w_maps + map;
    unsigned extra = m->count - OPENER_SLOTS;
    CHECK(extra <= 1 && W_MAX == 3225 + extra);
    unsigned ice = 2031 + extra, redguns = 2914 + extra;
    const TDActor *a = td_actor(W_ICE, w_slots[ice]);
    const TDActor *b = td_actor(W_REDGUNS, w_slots[redguns]);
    CHECK(a && b && a->index == ice && b->index == redguns && a->shield && !b->shield);
    CHECK(a->ending == (UINT64_C(1) << 12) && !b->ending && a->count == 17 && a->observed == 24);
    CHECK(!td_actor(W_REDGUNS, w_slots[ice]) && !td_actor(W_ICE, w_slots[redguns]));
    const WSubject *boss = w_subject(w_route(W_ICE), 800);
    CHECK(boss && boss->named && boss->count == 1 && w_members[boss->first] == ice);
    CHECK(!w_placement_key(map, m->count) && !w_placement_key(W_MAPS, 0));
    CHECK(!w_supported_span(map, m->count + 1) && !w_supported_span(map, 257));
    for (unsigned k = 0; k < 2; k++) {
        initialize(k != 0);
        TDWatch watch = {0};
        ctx.content = &watch;
        /* The same calibrated opener still binds. An unreviewed layout
           cannot authorize a single actor, even when all IDs look right. */
        CHECK(w_placement_key(map, 0) == opener);
        i32(BLOCK + 0x88, m->count + 1);
        for (unsigned j = 0; j < 3; j++) {
            ctx.now += 220;
            CHECK(w_census(&ctx) && !ws.units && !ws.count);
        }
        CHECK(td_current(&watch, ctx.room, ctx.epoch, ctx.mission, ctx.now) == TD_MAP_SPAN);
        i32(BLOCK + 0x88, m->count);
        ctx.now += 200;
        CHECK(w_census(&ctx) && w_discover(&ctx) && ws.units == 1);
        CHECK(td_current(&watch, ctx.room, ctx.epoch, ctx.mission, ctx.now) == TD_NONE);
        if (extra) {
            /* Reuse the local synthetic actor body to exercise binding at
               the new seat. Never claim two identities for the same body. */
            unsigned local = m->count - 1, slot = SEAT + 16 * local;
            label("c3000_9000");
            u64(SEAT, 0);
            u64(slot, NPC);
            u8(slot + 8, 4);
            u8(slot + 9, 4);
            u64(NPC + 0x10, slot);
            ctx.now += 200;
            CHECK(w_census(&ctx) && w_discover(&ctx) && ws.units == 1);
            CHECK(ws.active[0] == m->first + local);
            uint64_t key = w_key(OPENER_MAP, local, 30009000, 30001021);
            CHECK(w_find(key) == (int)(m->first + local) && key != opener);
            CHECK(w_placement_key(map, local) == key
                  && w_track(m->first + local)->ref.slot == slot);
            i32(NPC + 0x4720, 30001022);
            ctx.now += 2000;
            CHECK(w_census(&ctx) && w_discover(&ctx) && !ws.units);
        }
        ctx.mission = W_ICE;
        CHECK(w_terminal_profile(&ctx, w_slots[ice]));
        CHECK(w_registry(&ctx, w_slots[ice]).definition == 62501000);
        if (extra)
            CHECK(!w_terminal_profile(&ctx, w_slots[2031]));
    }
    /* The other consumer of equipment variations is the banked
       scripted-AC chamber. Never accept the previous variation there. */
    count = 0;
    initialize(true);
    (void)roster((Sample){0x01001e00, 0, 1, 12601000, 12601000, 0});
    step(288);
    CHECK(ws.units == 1);
    const WRef *r = &w_track(ws.active[0])->ref;
    uintptr_t lane = WEAPON + 0x10, chosen = lane + 0x48, def = PARAM + 0x500;
    u64(lane, NPC);
    u8(lane + 0x28, 0);
    u8(chosen, 1);
    i32(chosen + 12, 30210000);
    u64(chosen + 16, def);
    LaunchPermit shot = {.behavior = 130210000, .projectile = 30210001};
    i32(lane + 0x264, 0);
    i32(lane + 0x268, shot.behavior);
    i32(lane + 0x14, shot.projectile);
    i32(def + 4, 30210);
    CHECK(w_chamber(get, r, &shot, 0, true) == !!extra);
    i32(def + 4, 32100);
    CHECK(w_chamber(get, r, &shot, 0, true) == !extra);
    i32(chosen + 12, 35210000);
    CHECK(w_chamber(get, r, &shot, 0, true));
    /* Eligibility includes calibration, not just the new address.
       The challenge preset must give the original result after relinking. */
    calibrated(2, false);
    CHECK(integer(DATA + 0x27c) == 346500 && w_bonus_enemy(NPC) == 1063);
    calibrated(1, true);
    CHECK(integer(DATA + 0x27c) == 210000 && w_bonus_enemy(NPC) == 0);
    printf("Placement: %u seats. Named actor %u. Host + guest, wrong span and wrong template "
           "refused.\n",
           m->count, ice);
    return 0;
}
