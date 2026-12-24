/* Both overhaul builds use their real compiled directories with synthetic
   residents. No campaign, installation, game assets or pilot IDs required. */
#include "tests/world/fixture.h"
#include "tests/world/fixture/roster.h"
#include "tests/world/group_evidence.inc"

static void shared_name(void) {
#if TD_GAMEPLAY == 1
    Sample unit = {0x01005000, 4, 30500003, 30500301, 30501301, 0};
#else
    Sample unit = {0x01045a00, 50, 36000000, 36000300, 36000300, 0};
#endif
    initialize(true);
    WArea area = roster(unit);
    WSlot row = {.actor = NPC, .status = 4, .want = 4};
    WRef ref;
    const WMap *map = &w_maps[area.map];
    const TDLabel *proof = w_custom_label(map->first + unit.lane);
    CHECK(proof && proof->number == unit.number);
    CHECK(!w_bind(&ctx, &area, unit.lane, &row, &ref));
    uintptr_t definition = EXTRA + 0x6300, entries = EXTRA + 0x7000, source = EXTRA + 0x8200;
    u64(BLOCK + 8, definition);
    i32(definition + 0x6b8, map->count);
    i32(definition + 0x6bc, proof->part - unit.lane);
    u64(definition + 0x6c0, entries);
    u64(entries + unit.lane * 8, source);
    u64(DATA + 0x28, source);
    CHECK(w_bind(&ctx, &area, unit.lane, &row, &ref));
    u64(entries + 8, source);
    CHECK(!w_bind(&ctx, &area, unit.lane, &row, &ref));
    u64(entries + 8, 0);
    i32(PARAM, unit.npc + 1);
    CHECK(!w_bind(&ctx, &area, unit.lane, &row, &ref));
}

int main(void) {
    uint64_t record = wr_record((Ac6Origin){302, 263, 261});
    CHECK((record & WR_WIDE_RECORD) && ((record & ~WR_WIDE_RECORD) >> 32) == 303
          && (uint16_t)(record >> 16) == 263 && (uint16_t)record == 261);
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    const WSubject *largest = NULL;
    unsigned selected = 0, width = 0;
    for (unsigned j = 0; j < W_COUNT(w_routes); ++j) {
        const WRoute *route = &w_routes[j];
        ORMap map = or_map(route->mission);
        CHECK(map.count && map.count <= OR_SEATS);
        for (unsigned n = 0; n < map.count; ++n) {
            unsigned i = map.first + n;
            if (w_slots[i]) {
                CHECK(w_find(w_slots[i]) == (int)i && or_seat(map, i) == (int)n);
                CHECK(or_ac(i) == (w_model(i) == 0));
            } else {
                /* Objective helpers consume seats without being eligible
                   for ordinary NPC authority, including at the map tail. */
                CHECK(or_seat(map, i) < 0 && w_model(i) == 9980);
            }
            if (n >= width) {
                WLNeed request = {.seat = n};
                WLFact answer = {.seat = n};
                OrPlan plan = {.seat = {n}};
                ALList list = {0};
                list.bits[n / 32] |= 1u << (n % 32);
                CHECK(request.seat == n && answer.seat == n && plan.seat[0] == n
                      && al_listed(&list, n));
                width = n + 1;
            }
        }
        for (unsigned n = 0; n < route->count; ++n) {
            const WSubject *spec = w_subjects + route->first + n;
            if (!spec->named && (!largest || spec->count > largest->count)) {
                largest = spec;
                selected = route->mission;
            }
        }
    }
    CHECK(largest && largest->count == (TD_GAMEPLAY == TD_ARMOURY ? 245 : 158));
    CHECK(width == (TD_GAMEPLAY == TD_ARMOURY ? 267u : 225u));
    counted_group(selected, largest->entity, largest->count);
    shared_name();
    printf("%s: %u maps, %u placements, largest seat %u.\n", td_gameplay_name(TD_GAMEPLAY), W_MAPS,
           W_MAX, width - 1);
    return 0;
}
