/* Host captures one real fixture, the wing sees its packets out of
   order. Exercise the same 1,000-byte dispatcher as the release. */
#include "tests/world/fixture.h"

static void paired(bool host) {
    wl_clear();
    initialize(host);
    ctx.scene = ctx.peer_scene = ws.scene = ws.peer_scene = wl.scene = wl.peer_scene = 8;
}

int main(void) {
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    paired(true);
    const unsigned i = ws.active[0];
    WorldStep where;
    CHECK(world_step(&ctx, 307, UINT16_MAX, &where) && where.placement == i && where.ap == 90);
    CHECK(world_step(&ctx, 5201, i, &where) && !world_step(&ctx, 5201, UINT16_MAX, &where));
    const uint64_t key = world_key(&ctx, HA);
    WorldCut first = {0}, second = {0};
    CHECK(key && world_release_cut(&ctx, key, &first) == CUT_READY
          && first.frame == emitted[0].header.serial);
    i32(DATA + 0x278, 61);
    step(155);
    CHECK(world_release_cut(&ctx, key, &second) == CUT_READY && second.frame > first.frame);
    unsigned changed = 2;
    CHECK(kind[changed] == W_EDGE && emitted[changed].header.serial == second.frame);
    ODDrive d = {.key = opener, .life = w_track(i)->life, .body = w_track(i)->body};
    CHECK(od_valid(&d, i));
    ODMail next = {.h = {.count = 1}, .rows = {od_pack(&d)}};
    unsigned drive = count;
    CHECK(or_send_rows(&ctx, &next) && length[drive] == sizeof(WHeader) + OD_WIDTH);
    paired(false);
    CHECK(!world_step(&ctx, 307, UINT16_MAX, &where));
    CHECK(recv_at(0));
    step(137);
    CHECK(world_release_cut(&ctx, key, &first) == CUT_READY);
    CHECK(world_release_cut(&ctx, key, &second) == CUT_WAIT);
    CHECK(world_receive_aged(&ctx, OD_DRIVE, emitted + drive, length[drive], 1, 4100));
    const ODInbox *in = od.inbox + or_seat(od.map, i);
    CHECK(in->frame == second.frame && !ct_ready(&ctx, i, d.life, in->frame));
    CHECK(recv_at(changed));
    CHECK(hp() == 90
          && world_release_cut(&ctx, key, &second) == CUT_WAIT); /* received is not committed */
    step(168);
    CHECK(hp() == 61 && ct_ready(&ctx, i, d.life, in->frame));
    CHECK(world_step(&ctx, 307, UINT16_MAX, &where) && where.ap == 61
          && where.frame == second.frame);
    CHECK(world_step_current(&ctx, &where));
    i32(DATA + 0x278, 78);
    CHECK(!world_step_current(&ctx, &where)); /* repaired in between */
    i32(DATA + 0x278, 61);
    CHECK(world_release_cut(&ctx, key, &second) == CUT_READY);
    CHECK(recv_at(0));
    step(191); /* stale older life observation can't roll back the cut */
    CHECK(world_release_cut(&ctx, key, &second) == CUT_READY && hp() == 61);
    w_track(i)->resume_floor = first.frame;
    CHECK(world_release_cut(&ctx, key, &first) == CUT_EXPIRED);
    CHECK(world_release_cut(&ctx, key, &second) == CUT_READY);
    ctx.epoch++;
    step(220);
    CHECK(!world_step(&ctx, 307, UINT16_MAX, &where));
    world_stop();
    puts("Timeline: drive first, earlier shot remains eligible, AP after local readback, old frame "
         "and retry fenced.");
}
