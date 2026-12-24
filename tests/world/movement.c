/* Exercise admission, not an in-game AI. */
#include "tests/world/fixture.h"

static void test_script_ownership_does_not_invalidate_a_seat(void) {
    CHECK(drive_motion_owner(DRIVE_SCRIPT_COMMAND) == MOVE_SCRIPT);
    CHECK(drive_motion_owner(DRIVE_SCRIPT_FLAGS) == MOVE_SCRIPT);
    CHECK(drive_motion_owner(DRIVE_LOCAL_CARRIED) == MOVE_SUPPORT);
    CHECK(drive_motion_owner(DRIVE_SOURCE_CARRIED) == MOVE_SUPPORT);
    CHECK(drive_motion_owner(DRIVE_SUPPORTED) == MOVE_SUPPORT);
    CHECK(drive_motion_owner(DRIVE_ATTACHED) == MOVE_ATTACHMENT);
    CHECK(drive_motion_owner(DRIVE_SUSPENDED) == MOVE_SUSPENDED);
    for (int reason = DRIVE_PARTY_CHANGED; reason <= DRIVE_ATTACHED; ++reason)
        CHECK(drive_requires_recheck(reason) == (drive_motion_owner(reason) == MOVE_UNKNOWN));
    CHECK(!drive_requires_recheck(DRIVE_PUBLISHER_BUSY));
    CHECK(!drive_requires_recheck(DRIVE_NEED_SECOND_SAMPLE));
    CHECK(!drive_requires_recheck(DRIVE_OK));
}

int main(void) {
    test_script_ownership_does_not_invalidate_a_seat();
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    initialize(false);
    unsigned i = ws.active[0];
    WTrack *track = w_track(i);
    WRemote *remote = w_remote(i);
    int n = or_seat(od.map, i);
    CHECK(n >= 0 && track->ref.actor && track->ref.control && track->seen == ws.sweep);
    atomic_store(&od.ready, true);
    u8(track->ref.control + 0x118, 14);
    u64(track->ref.control + 0x6b8, 0);
    i32(track->ref.actor + 0x4278, 0);
    u8(track->ref.actor + 0x4174, 0);
    remote->mover = MOVE_DRIVE;
    remote->frame = 6;
    remote->prior_frame = 5;
    remote->mover_frame = 1;
    for (int j = 0; j < 12; j++) {
        ctx.now = w_test_time += 233;
        CHECK(!md_candidate(&ctx, i) && track->movement.kind == MOVE_SCRIPT);
    }
    u8(track->ref.control + 0x118, 15);
    ctx.now = w_test_time += 80;
    CHECK(!md_candidate(&ctx, i) && track->movement.kind == MOVE_DRIVE);
    ctx.now = w_test_time += 51;
    CHECK(!md_candidate(&ctx, i));
    remote->frame = 8;
    remote->prior_frame = 7;
    CHECK(md_candidate(&ctx, i));
    ODDock *dock = od.slot + n;
    od.life[n] = track->life;
    atomic_store(&dock->serial, 9);
    atomic_store(&dock->engaged, 9);
    u8(track->ref.actor + 0x4174, 1);
    ctx.now = w_test_time += 51;
    CHECK(!md_candidate(&ctx, i) && track->movement.kind == MOVE_SUPPORT && !od_number(dock));
    WLive live = {0};
    CHECK(md_local_motion(&ctx, i, &live, remote));
    CHECK(md_kind(15, 0, 0, false, true) == MOVE_ATTACHMENT
          && md_kind(15, 0, 3, false, false) == MOVE_SUSPENDED);
    CHECK(md_kind(15, 0, 0, true, false) == MOVE_SCRIPT
          && md_kind(15, 0, 1, false, false) == MOVE_DRIVE);
    /* A native reader paused in NET is still the same entity. This
       observation must not make the expired command executable. */
    WRef binding = track->ref;
    dock->view.ref = binding;
    dock->view.revision = atomic_load(&w_revision);
    dock->view.key = 8;
    dock->view.expires = 50;
    binding.command = EXTRA;
    atomic_store(&dock->view.motor, binding.command);
    uintptr_t companion;
    uint64_t owner;
    CHECK(od_claimed(&binding, &companion, &owner) && companion == track->ref.command
          && owner == 8);
    CHECK(!od_number(dock) && !atomic_load(&dock->engaged));
    binding.handle++;
    CHECK(!od_claimed(&binding, &companion, &owner) && !atomic_load(&dock->view.motor));
    ctx.motion_hold = true;
    CHECK(md_intermission(&ctx));
    ctx.motion_hold = false;
    CHECK(!md_intermission(&ctx) && track->movement.transitioning);
    atomic_store(&od.ready, false);
    world_stop();
    puts("Movement: native script, steady AI, docking, stopped simulation and independent identity "
         "receipt.");
}
