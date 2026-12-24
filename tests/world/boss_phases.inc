#include "tests/world/fixture/encounter.h"

static void phases(void) {
    w_path.barrier_write = shield_write;
    w_path.barrier_read = shield_read;
    w_path.ratio = ratio;
    w_path.entity = event_lookup;
    w_path.resist = resistant;
    w_path.invulnerable = invulnerable;
    w_path.bestow = grant;
    w_path.clear = remove_effect;
    encounter(true, true);
    CHECK(count == 3 && kind[2] == W_PHASE && world_event(&ctx, 800) && !world_event(&ctx, 5800));
    step(330);
    CHECK(kind[count - 1] == W_PHASE);
    unsigned reference = count - 1;
    step(535);
    CHECK(kind[count - 1] == W_ARMOR); /* stable heartbeat, not another edge */
    encounter(false, true);
    CHECK(recv_at(0) && recv_at(2));
    CHECK(!ws.shields && !ws.thresholds && !ws.immunity && !ws.effects);
    step(142);
    CHECK(world_event(&ctx, 800));
    WShield b;
    WRef *r = &w_track(ws.active[0])->ref;
    CHECK(w_shield(&ctx, r, &b) && b.current == 1200.f);
    CHECK(ws.shields == 1 && ws.thresholds == 1 && ws.immunity == 1 && !ws.effects);
    CHECK((integer(DATA + 0x384) & 13) == 9 && integer(NPC + 0x365) & 32);
    CHECK(recv_at(reference));
    step(153);
    CHECK(!ws.effects); /* later phase arrived before its body */
    CHECK(recv_source(reference));
    step(165);
    CHECK(ws.effects == 1 && integer(STATUS) == 62503000);
    WArmors p = {0};
    memcpy(&p, emitted + reference, length[reference]);
    CHECK(p.row[0].fields == 15 && p.row[0].floor == 2);
    p.row[0].effects = UINT64_C(1) << 57;
    CHECK(!world_receive(&ctx, W_PHASE, &p, length[reference]));
    p.row[0].effects = 0;
    p.row[0].immune = 0;
    p.row[0].floor = 3;
    p.row[0].barrier = NAN;
    CHECK(!world_receive(&ctx, W_PHASE, &p, length[reference]));
    p.row[0].barrier = 0;
    p.header.serial++;
    CHECK(world_receive(&ctx, W_PHASE, &p, length[reference]));
    step(181);
    CHECK(w_shield(&ctx, r, &b) && b.current == 0.f && ws.effects == 1 && ws.immunity == 2
          && ws.thresholds == 2);
    CHECK(!(integer(NPC + 0x365) & 32));
    p.header.serial++;
    CHECK(world_receive(&ctx, W_ARMOR, &p, length[reference]));
    step(198);
    CHECK(ws.effects == 2 && !integer(EFFECTS + 8));
    p.row[0].immune = 1;
    p.row[0].barrier = 1200;
    p.header.serial++;
    CHECK(world_receive_aged(&ctx, W_PHASE, &p, length[reference], 601, 7200));
    const WRemote *pending = w_remote(ws.active[0]);
    CHECK(!pending->constant && !pending->armor_time && !pending->steady);
    step(222);
    CHECK(ws.effects == 2 && ws.immunity == 2 && w_shield(&ctx, r, &b) && b.current == 0.f);
    u64(MOD + 0x148, 0);
    CHECK(!world_event(&ctx, 800));
    u64(MOD + 0x148, SHIELD);
    u64(SHIELD + 8, PILOT);
    CHECK(!world_event(&ctx, 800));
    puts("Ice Worm shield, paired protection, authored floors and stable status edges; missing "
         "module is not zero.");
    encounter(true, false);
    CHECK(world_encounter(&ctx) && world_event(&ctx, 800) && world_event(&ctx, 5890)
          && !world_event(&ctx, 5800));
    u64(SEAT, 0);
    (void)roster((Sample){0x010a5a00, 1, 30200000, 30201105, 30201113, 0});
    step(353);
    CHECK(world_event(&ctx, 200) && world_event(&ctx, 5890) && world_event(&ctx, 5800));
    CHECK(!world_event(&ctx, 800) && !world_event(&ctx, 201));
    i32(NPC + 0x4720, 30201106);
    CHECK(!world_event(&ctx, 200) && !world_event(&ctx, 5800));
    puts("Redguns AC, individual wave member and 5800/5890 leases; cross-actor and altered keys "
         "rejected.");
}
