#include "tests/world/fixture/tuning.h"

static void challenge(void) {
    WorldStatistics v;
    calibrated(0, false);
    CHECK(integer(DATA + 0x27c) == 210000 && w_bonus_enemy(NPC) == 0);
    calibrated(1, true);
    CHECK(integer(DATA + 0x27c) == 210000 && w_bonus_enemy(NPC) == 0);
    calibrated(2, false);
    CHECK(integer(DATA + 0x27c) == 346500 && hp() == 173250 && w_bonus_enemy(NPC) == 1063);
    CHECK(w_bonus_ac(PILOT) == 0 && w_bonus_ac(NPC) == 0 && w_bonus_enemy(PARTNER) == 0);
    u64(NPC + 8, HA + 1);
    CHECK(w_bonus_enemy(NPC) == 0);
    u64(NPC + 8, HA);
    natural_bonus = 4;
    CHECK(w_bonus_enemy(NPC) == 4);
    natural_bonus = 0;
    ctx.host = false;
    ctx.room++;
    step(218);
    CHECK(!atomic_load(&w_live_lease) && !world_event(&ctx, 800) && w_bonus_enemy(NPC) == 0);
    CHECK(!world_statistics(&ctx, &v));
    ctx.host = true;
    ctx.difficulty = 1;
    step(262);
    CHECK(!atomic_load(&w_live_lease));
    calibrated(1, false);
    CHECK(integer(DATA + 0x27c) == 283500 && hp() == 141750 && w_bonus_enemy(NPC) == 638);
    ctx.linked = false;
    step(210);
    CHECK(w_bonus_enemy(NPC) == 0);
    ctx.linked = true;
    ctx.room++;
    step(265);
    CHECK(integer(DATA + 0x27c) == 283500 && hp() == 141750 && w_bonus_enemy(NPC) == 638);
    CHECK(world_statistics(&ctx, &v) && v.scaled == 1 && !v.host.damage && !v.wing.damage);
    puts("stock and ally exclusions, both difficulty scales, no rejoin inflation or same-epoch "
         "leadership takeover.");
    u8(HIT + 0x2a8, 1);
    f32(HIT + 0x298, 50.f);
    i32(DMG + 0x130, 4900);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(hp() == 141734 && world_statistics(&ctx, &v) && v.wing.damage == 16 && !v.wing.staggers);
    u8(DMG + 0x135, 1);
    step(300);
    CHECK(world_statistics(&ctx, &v) && v.wing.staggers == 1 && v.wing.boss_damage == 16);
    u8(HIT + 0x2a8, 0);
    defeat = true;
    w_enemy_hit(DMG, PILOT, HIT);
    defeat = false;
    CHECK(hp() == 0 && world_statistics(&ctx, &v) && v.host.defeats == 1 && v.wing.assists == 1);
    CHECK(v.host.damage == 141734 && v.host.boss_damage == v.host.damage);
    step(540);
    CHECK(world_statistics(&ctx, &v) && v.host.defeats == 1 && v.wing.staggers == 1);
    CHECK(kind[count - 1] == W_TOTALS);
    WResults summary;
    memcpy(&summary, emitted + count - 1, sizeof(summary));
    CHECK(!world_receive(&ctx, W_TOTALS, &summary, sizeof(summary)));
    encounter(false, true);
    ctx.epoch = summary.header.destination;
    ctx.peer_epoch = summary.header.source;
    ctx.difficulty = 1;
    memset(&w_run, 0, sizeof(w_run));
    step(172);
    CHECK(world_receive(&ctx, W_TOTALS, &summary, sizeof(summary)));
    CHECK(world_statistics(&ctx, &v) && v.wing.assists == 1 && v.host.damage == 141734
          && v.scaled == 1);
    summary.header.serial++;
    summary.row.boss[1] = 17;
    CHECK(!world_receive(&ctx, W_TOTALS, &summary, sizeof(summary)));
    puts("AP contribution, boss allocation, threshold then real overload latch, defeat/assist "
         "dedup and mirrored totals.");
}

static void contestants(int mission) {
    initialize(true);
    const uint64_t local = UINT64_C(0xffffffff10000000);
    static GuestSeat player;
    player = (GuestSeat){.actor = PILOT,
                         .world = ROOM,
                         .manager = MGR,
                         .local_handle = local,
                         .flow = FLOW,
                         .session = SESSION,
                         .roster = TEAMS,
                         .slot = EXTRA + 0x6000,
                         .primary = BOOK + 0x6000};
    game.gate = GATE_INACTIVE;
    game.world.slots = SLOTS_PAIR;
    game.world.roster = ROWS_PAIR;
    game.controller = CONTROL_NUMBERED;
    game.secondary = SECONDARY_CANDIDATE;
    self.world = ROOM;
    guest = (CandidateIdentity){.actor = PARTNER,
                                .data = player.slot,
                                .data_id = 1,
                                .handle = local | 3,
                                .rows = SEATS,
                                .roster = TEAMS,
                                .binding = {.kind = BIND_NUMBERED},
                                .controller = {.local_effective = BOOK + 0x7000,
                                               .control = EXTRA + 0x7000,
                                               .shape = CONTROL_NUMBERED}};
    ctx.pin = &player;
    ctx.epoch = 5;
    ctx.peer_scene = ctx.scene;
    ctx.mission = ctx.peer_mission = game.mission = self.mission = mission;
    u64(MGR + 0x6538, IMAGE + AC6_PLAYER_BUCKET_TYPE);
    i32(MGR + 0x6548, 9);
    u64(MGR + 0x6550, SEATS);
    u64(FLOW + 0xe88, TEAMS);
    i32(player.slot + 8, 1);
    for (unsigned j = 0; j < 9; j++)
        u64(TEAMS + 0x20 + j * 32, UINT64_MAX);
    for (unsigned k = 0; k < 2; k++) {
        uintptr_t a = k ? PARTNER : PILOT,
                  control = k ? guest.controller.control : guest.controller.local_effective;
        uintptr_t row = TEAMS + 0x20 + (k ? 6 : 1) * 32, slot = SEATS + (k ? 48 : 0);
        uint64_t id = k ? guest.handle : local;
        u64(row, id);
        i32(row + 8, k);
        u64(slot, a);
        u64(a + 8, id);
        u64(a + 0x10, slot);
        u64(a + 0x4700, k ? player.slot : player.primary);
        i32(a + 0x90, k);
        u64(a + 0x98, IMAGE + 0x37766e8);
        u8(a + 0xa0, k + 1);
        u64(a + 0x4710, control);
        u64(control, IMAGE + (k ? AC6_NETWORK_CONTROLLER : 0x37e0688));
        u64(control + 0x170, a);
    }
    for (unsigned j = 0; j < 4; j++)
        w_test_rules[j] = IMAGE + W_FRIEND;
}

static void rivalry(void) {
    const uintptr_t damage = BOOK + 0x4000;
    const uint8_t flags[] = {1, 0, 1}, allied_flags[] = {0, 1, 0};
    contestants(2010);
    ctx.duel = true;
    step(120);
    CHECK(!world_rival(damage, PARTNER) && w_rules_are(get, false) && !w_borrowed);
    ctx.friendly_fire = true;
    step(140);
    CHECK(world_rival(damage, PARTNER) && !world_rival(damage, PILOT) && !world_rival(damage, NPC));
    CHECK(!world_rival(DMG, PARTNER) && !world_rival(EXTRA + 0x4000, PILOT));
    CHECK(w_rules_are(get, true) && w_enabled && w_borrowed == 15);
    CHECK(w_relationship(&w_conditional, flags, 0)
          && !w_relationship(&w_conditional, allied_flags, 0));
    CHECK(w_relationship(&w_conditional, flags, 1));
    w_test_time += W_CONSENT_MS;
    CHECK(!world_rival(damage, PARTNER) && !w_relationship(&w_conditional, flags, 0));
    CHECK(w_relationship(&w_conditional, allied_flags, 0));
    step(312);
    CHECK(world_rival(damage, PARTNER));
    u64(TEAMS + 0x20, HA);
    CHECK(!world_rival(damage, PARTNER));
    step(328);
    CHECK(w_rules_are(get, false) && !w_enabled && !w_borrowed);
    u64(TEAMS + 0x20, UINT64_MAX);
    step(344);
    CHECK(world_rival(damage, PARTNER));
    u8(PARTNER + 0xa0, 5);
    step(361);
    CHECK(!world_rival(damage, PARTNER) && w_rules_are(get, false));
    u8(PARTNER + 0xa0, 2);
    step(377);
    CHECK(world_rival(damage, PARTNER));
    ctx.friendly_fire = false;
    step(393);
    CHECK(!world_rival(damage, PARTNER) && w_rules_are(get, false));
    puts("player-only opt in, native self/ally flags, timed expiry, altered roster/team and "
         "explicit withdrawal.");
    contestants(9100);
    ctx.duel = true;
    w_fail_rule = 2;
    step(130);
    CHECK(!world_rival(damage, PARTNER) && !w_borrowed && w_rules_are(get, false));
    w_fail_rule = 4;
    step(146);
    CHECK(world_rival(damage, PARTNER));
    ctx.down = true;
    step(162);
    CHECK(!world_rival(damage, PARTNER) && w_rules_are(get, false));
    ctx.down = false;
    step(178);
    CHECK(world_rival(damage, PARTNER));
    u64(SESSION + 0x70, TEAMS);
    CHECK(!world_rival(damage, PARTNER));
    step(194);
    CHECK(w_rules_are(get, false));
    u64(SESSION + 0x70, 0);
    step(210);
    CHECK(world_rival(damage, PARTNER));
    w_fail_rule = 1;
    ctx.peer_down = true;
    step(226);
    CHECK(!world_rival(damage, PARTNER) && w_borrowed == 2
          && !w_relationship(&w_conditional, flags, 0));
    w_fail_rule = 4;
    step(242);
    CHECK(!w_borrowed && w_rules_are(get, false));
    ctx.peer_down = false;
    step(258);
    CHECK(world_rival(damage, PARTNER));
    ctx.synced = false;
    step(274);
    CHECK(w_rules_are(get, false) && !world_rival(damage, PARTNER));
    puts("AC Test-only duel, exact rollback after partial activation, online-state refusal and "
         "disarm retry.");
}
