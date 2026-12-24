/* Compile against the reviewed vanilla catalog and against a synthetic
   alternate projection. No game or local game files. */
#include "tests/world/fixture.h"
#include "tests/world/fixture/roster.h"

#include "tests/world/group_evidence.inc"

static void working_set(void) {
    w_clear_service();
    unsigned a = W_MAX - 1, b = a > 4095 ? a - 4096 : 0;
    CHECK(!w_cached(a)->life && !w_received(a)->when && !ws.used);
    WTrack *later = w_track(a);
    later->life = 700;
    w_remote(b)->when = 24;
    CHECK(ws.used == 2 && w_track(a) == later && w_catalog_index(later) == a && w_track(b) != later
          && w_catalog_index(w_track(b)) == b);
    CHECK(!w_remote(a)->when && !w_track(b)->life && ws.used == 2);
    w_clear_service();
    CHECK(!ws.used && !w_cached(a)->life && !w_received(b)->when);
    CHECK(w_track(b) == later && w_catalog_index(later) == b && !later->life);
    CHECK(w_track(a) != later && !w_track(a)->life && ws.used == 2);
    CHECK(w_mark_key(0x0100, 1) != w_mark_key(0x1100, 1));
    CHECK(w_mark_key(0x0100, 1) == 0x1100);
    CHECK(w_mark_key(0xfffa, UINT32_MAX) == UINT64_C(0x0f000ffffffffffa));
    printf("Catalog %u; 2 residents, %zu bytes live vs %zu reserved for track pairs. "
           "Reverse lookup, reset, reused row, independent F9 keys.\n",
           (unsigned)W_MAX, 2 * (sizeof(WTrack) + sizeof(WRemote)), sizeof w_storage);
    w_clear_service();
}

int main(void) {
    CHECK(w_build_index());
    working_set();
    if (W_MAX < 5000)
        return 0;
    CHECK(w_install(IMAGE, &mock, get) && hook_count == 6);
    w_ready = true;
    const WRoute *route = w_route(3320);
    CHECK(route);
    const WSubject *group = w_subject(route, 5540);
    CHECK(group && !group->named && group->count == 158);
    counted_group(3320, 5540, 158);
    unsigned cell = 0x01071400, index = (unsigned)w_map(cell);
    CHECK(index < W_MAPS && w_maps[index].first >= 4096);
    const unsigned seat = w_maps[index].first + 79;
    CHECK(w_slots[seat] && w_model(seat) == 3000);
    CHECK(w_find(w_slots[seat]) == (int)seat && w_slots[seat] != w_slots[seat - 4096]);
    WOrder action = {.placement = seat, .subject = 5540, .verb = WO_AI, .value = 1};
    CHECK(w_order_member(route, &action));
    action.placement = seat - 4096;
    CHECK(!w_order_member(route, &action));
    action.placement = seat;
    action.verb = WO_POINT;
    CHECK(!w_order_member(route, &action));
    for (unsigned side = 0; side < 2; side++) {
        initialize(side != 0);
        WArea at = roster((Sample){cell, 79, 31009100, 30001021, 30004001, 0});
        WSlot row = {.actor = NPC, .status = 4, .want = 4};
        WRef ref;
        CHECK(!w_bind(&ctx, &at, 79, &row, &ref)); /* matching label, wrong physical model */
        i32(NPC + 0x8c, 3000);
        CHECK(!w_bind(&ctx, &at, 79, &row, &ref)); /* short model still stale */
        u16(DATA + 0x1b8 + 4, '0');                /* c3000, not the c3100 placement label */
        CHECK(w_bind(&ctx, &at, 79, &row, &ref) && ref.number == 31009100);
        label("c3000_9100");
        CHECK(!w_bind(&ctx, &at, 79, &row, &ref)); /* matching model, wrong label */
        label("c3100_9100");
        u16(DATA + 0x1b8 + 4, '0');
        i32(NPC + 0x4720, 30001022);
        CHECK(!w_bind(&ctx, &at, 79, &row, &ref)); /* same shape, wrong AI reference */
    }
    puts("Both roles: independent model and label checks; large group not a named route.");
    return 0;
}
