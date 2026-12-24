#include "tests/pilot/shots_fixture.h"

int main(void) {
    TDWatch watch = {0};
    c.content = &watch;
    c.mission = 2010;
    unsigned expected = td_expected_rows(false, true);
    REQUIRE(expected == 568 || expected == 569);
    const unsigned changed = expected == 568 ? 569 : 568;
    const int32_t projectile = expected == 568 ? 30210000 : 30210001;
    state.manager = MANAGER;
    state.pool = POOL;
    state.room = c.room;
    state.scene = c.scene;
    state.peer = c.peer_epoch;
    state.epoch = c.epoch;
    state.ready = 1;
    unsigned b = table(0x1b, td_expected_rows(false, false), 208, PC_BEHAVIOR, 130210000);
    put(b + 13, 1, 1);
    put(b + 16, 4, projectile);
    table(0x1a, td_expected_rows(true, true), 888, NPC_BULLET, 40001010);
    table(0x19, changed, 888, PC_BULLET, projectile);
    for (unsigned i = 0; i < 3; i++) {
        c.now += 200;
        REQUIRE(!cs_param(&c, REPO, false, true, projectile));
    }
    REQUIRE(td_current(&watch, c.room, c.epoch, c.mission, c.now) == TD_PLAYER_SHOTS);
    unsigned row = table(0x19, expected, 888, PC_BULLET, projectile);
    put(row + 4, 4, projectile);
    REQUIRE(cs_param(&c, REPO, false, true, projectile) == row);
    REQUIRE(td_current(&watch, c.room, c.epoch, c.mission, c.now) == TD_NONE);
    REQUIRE(!cs_param(&c, REPO, false, true, 40001010));
    REQUIRE(!cs_param(&c, REPO, true, true, projectile));
    /* A real permit, not just direct access to an invented extra row. */
    put(MANAGER, 8, POOL);
    put(MANAGER + 0x20, 8, BASE);
    put(MANAGER + 0x28, 8, BASE);
    put(PC + 8, 8, 71);
    put(RC + 8, 8, 72);
    group(0, 71, 0x4001, 1, false);
    put(BASE + 0x484, 4, projectile);
    scan(&c, true);
    scan(&c, false);
    REQUIRE(!envelopes);
    group(0, 71, 0x8001, 1, false);
    put(BASE + 0x484, 4, projectile);
    scan(&c, false);
    scan(&c, false);
    REQUIRE(envelopes == 1 && sent[0].count == 1);
    CShot s = sent[0].v[0];
    LaunchPermit permit;
    uintptr_t actor;
    uint64_t handle;
    REQUIRE(cs_permit(&c, &s, true, &permit, &actor, &handle) && handle == 72 && actor == RC);
    REQUIRE(permit.projectile == projectile && permit.behavior == 130210000);
    put(b + 16, 4, projectile + 1);
    REQUIRE(!cs_permit(&c, &s, true, &permit, &actor, &handle));
    put(b + 16, 4, projectile);
    put(PC_BULLET + 64 + (expected - 1) * 24, 4, 1); /* conflicting physical header */
    REQUIRE(!cs_permit(&c, &s, true, &permit, &actor, &handle));
    printf("Shots: %u rows, accepted local %d pair, denied wrong count, source and header.\n",
           expected, projectile);
    return 0;
}
