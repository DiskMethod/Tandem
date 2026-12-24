#include "tests/pilot/damage_fixture.h"

int main(void) {
    loaded = true;
    api = (CRActions){.available = stock_target,
                      .hit = test_hit,
                      .direct = test_direct,
                      .floor = test_floor,
                      .ap = test_ap,
                      .normal = test_normal,
                      .idle = test_idle,
                      .clear = test_clear};
    init(HOME, false);
    init(WING, true);
    put(CHARS + 0xa5a0, 8, HOME);
    damage(9999, false);
    frame(1);
    frame(16);
    CHECK(lease_open() && !c.down && word(WING + DATA + 0x278) == 7300);
    CHECK(recovery_contact(HOME + DAMAGE, WING, CONTACT) && !hits);
    protection = true;
    damage(16000, false);
    protection = false;
    mem[HOME + DATA + 0x384] = 8;
    damage(10000, false);
    CHECK(mem[HOME + DATA + 0x384] == 8);
    mem[HOME + DATA + 0x384] = 0;
    c.peer_down = true;
    frame(16);
    presentation_test();
    CHECK(target(101) && !target(102) && target(103));
    c.peer_down = false;
    frame(16);
    CHECK(target(101) && target(102));
    const uintptr_t group = 0x49000;
    put(SIM_MANAGER, 8, SIM_POOL);
    put(SIM_ROUND, 8, BASE + LAUNCH_INSTANCE_TYPE);
    put(SIM_MANAGER + 0x20, 8, group - GROUP_BYTES);
    put(group + 0x418, 4, 0x4001);
    put(group + 0x434, 1, 1);
    put(group + 0x490, 8, 103);
    put(group + 0x420, 4, 2);
    put(group + 0x480, 4, 170000010);
    put(group + 0x484, 4, 40001010);
    put(SIM_ROUND + 8, 8, 0x10001);
    put(SIM_ROUND + 0x170, 4, 0x4001);
    put(SIM_ROUND + 0xce0, 8, 103);
    put(ENEMY + 8, 8, 103);
    put(CONTACT + 0x1e8, 8, SIM_ROUND);
    put(CONTACT + 0x1f0, 8, HOME);
    CRPair exact;
    CHECK(take(&exact) && ci_origin(&exact, ENEMY, CONTACT).key == 0x10001);
    CHECK(!ci_origin(&exact, ENEMY, CONTACT).bullet); /* missing membership */
    put(group + 0x20, 8, 0x10001);
    CHECK(ci_origin(&exact, ENEMY, CONTACT).bullet == 40001010);
    put(group + 0x418, 4, 0x8001);
    CHECK(!ci_origin(&exact, ENEMY, CONTACT).bullet);
    put(group + 0x418, 4, 0x4001);
    put(CONTACT + 0x1f0, 8, WING);
    CHECK(!ci_origin(&exact, ENEMY, CONTACT).key);
    put(CONTACT + 0x1f0, 8, HOME);
    put(SIM_ROUND + 8, 8, 0x10002);
    CHECK(!ci_origin(&exact, ENEMY, CONTACT).key);
    put(SIM_ROUND + 8, 8, 0x10001);
    damage(8999, true);
    c.now = ms += 16;
    recovery_tick(&c);
    CHECK(!joined && !prices && !readbacks); /* same-tick survey still pending */
    recovery_evidence(&c);
    recovery_evidence(&c);
    CHECK(joined == 1 && prices == 1 && readbacks == 1);
    put(ENEMY + 8, 8, 104);
    CHECK(!ci_origin(&exact, ENEMY, CONTACT).key);
    CHECK(!c.down && hits == 1 && word(HOME + DATA + 0x278) == 1);
    controls(HOME + CTRL, .016f);
    CHECK(normal == 1 && !idle);
    CHECK(target(101)); /* exactly 1 AP does not imply a KO */
    damage(1, true);
    frame(16);
    CHECK(joined == 1 && prices == 2 && readbacks == 2);
    put(CONTACT + 0x1e8, 8, 0);
    put(CONTACT + 0x1f0, 8, 0);
    CHECK(c.down && recovery_down() && last.down && last.attempt == 1 && hits == 2);
    CHECK(guard_notices == 1 && guard_route == 5);
    CHECK(!target(101) && target(102) && target(103) && target((UINT64_C(1) << 32) | 101));
    stock_valid = 0;
    CHECK(!target(102) && !target(103));
    stock_valid = 1;
    put(SESSION + 8, 4, 1);
    CHECK(target(101));
    put(SESSION + 8, 4, 0);
    put(HOME + 8, 8, 104);
    CHECK(target(101));
    put(HOME + 8, 8, 101);
    put(TARGET, 8, BASE + AI_CHR + 8);
    CHECK(available_target(TARGET));
    put(CHARS + 0xa5a0, 8, WING);
    CHECK(target(101));
    put(CHARS + 0xa5a0, 8, HOME);
    CHECK(!target(101));
    damage(500, true);
    CHECK(hits == 2 && word(HOME + DATA + 0x278) == 1);
    mem[CONTACT + 0x288] = 1;
    damage(500, false);
    mem[CONTACT + 0x288] = 0;
    c.peer_down = true;
    frame(15);
    CHECK(!target(101) && !target(102) && target(103));
    CHECK(recovery_contact(WING + DAMAGE, ENEMY, CONTACT) && hits == 2);
    c.peer_down = false;
    frame(15);
    controls(HOME + CTRL, .016f);
    CHECK(normal == 1 && idle == 1 && clears == 1);
    CPose p = {0};
    recovery_vitals(&c, &p);
    CHECK((p.flags & CP_DOWN) && p.hp == 1);
    CBeacon help = {.version = CR_VERSION, .epoch = 87, .to = 20, .observed = last.attempt};
    c.peer_xyz[0] = 1000;
    for (unsigned i = 0; i < 120; i++) {
        if (i == 33)
            put(HOME + DATA + 0x278, 4, 400); /* supply does not restore controls */
        ++help.seq;
        CHECK(recovery_receive(&c, CP_RECOVERY, &help, sizeof help));
        frame(75);
        CHECK(c.down && !revives);
    }
    team_checkpoint = 910;
    for (unsigned i = 0; i < 10; i++) {
        if (i == 2)
            c.peer_down = true;
        if (i == 4)
            c.peer_down = false;
        ++help.seq;
        CHECK(recovery_receive(&c, CP_RECOVERY, &help, sizeof help));
        frame(75);
        if (i < 9)
            CHECK(c.down);
    }
    CHECK(target(101) && target(102));
    CHECK(!c.down && !last.down && revives == 1 && word(HOME + DATA + 0x278) == 3000);
    controls(HOME + CTRL, .016f);
    CHECK(normal == 2 && idle == 1);
    CImpulse packet = {.epoch = 87, .to = 20, .seq = 17, .gauge = {.maximum = 9000}};
    CHECK(recovery_receive(&c, CP_VITALS, &packet, sizeof(packet)));
    frame(16);
    frame(16);
    CHECK(gauges == 1);
    packet.seq++;
    packet.gauge.maximum = 0;
    CHECK(!recovery_receive(&c, CP_VITALS, &packet, sizeof(packet)));
    damage(4000, true);
    frame(16);
    CHECK(c.down && last.attempt == 2);
    for (int j = 0; j < 20; j++) {
        ++help.seq;
        CHECK(recovery_receive(&c, CP_RECOVERY, &help, sizeof(help)));
        frame(120);
    }
    CHECK(c.down && revives == 1);
    ms += CR_LEASE + 1;
    CHECK(target(101) && target(102));
    controls(HOME + CTRL, .016f);
    CHECK(normal == 3 && idle == 1);
    damage(4000, false);
    ++c.peer_epoch;
    c.synced = false;
    frame(10);
    CHECK(recovery_down() && life.attempt == 2 && !life.confirmed_at && !life.last_notice);
    CHECK(!recovery_receive(&c, CP_RECOVERY, &help, sizeof help));
    c.synced = true;
    --c.peer_epoch;
    frame(10);
    CHECK(recovery_down() && life.attempt == 2 && !life.remote.seq);
    c.epoch++;
    frame(10);
    CHECK(!recovery_down() && !lease_open());
    CHECK(!recovery_receive(&c, CP_RECOVERY, &help, sizeof(help)));
    CHECK(c.rescues == 1);
    c.mission = c.peer_mission = 9100;
    c.duel = true;
    c.epoch++;
    frame(10);
    frame(10);
    put(CONTACT + 0x248, 4, 9001);
    CHECK(recovery_contact(HOME + DAMAGE, WING, CONTACT) && !direct_calls);
    authorized = true;
    CHECK(recovery_contact(WING + DAMAGE, HOME, CONTACT) && !direct_calls);
    CHECK(recovery_contact(HOME + DAMAGE, WING, CONTACT) && direct_calls == 1);
    frame(16);
    CHECK(c.down && word(HOME + DATA + 0x278) == 1 && target(101));
    for (unsigned t = 0; t < 29; t++)
        frame(100);
    CHECK(c.down);
    frame(100);
    CHECK(!c.down && c.rescues == 1 && word(HOME + DATA + 0x278) == 9000);
    c.mission = 2010;
    c.peer_mission = 2010;
    c.epoch++;
    frame(16);
    frame(16);
    CHECK(recovery_contact(HOME + DAMAGE, WING, CONTACT) && direct_calls == 1);
    c.friendly_fire = true;
    mem[CONTACT + 0x184] = 1;
    frame(16);
    CHECK(recovery_contact(HOME + DAMAGE, WING, CONTACT) && direct_calls == 2);
    solo_lease_test();
    delayed_pose_test();
    last_survivor_test();
    debit_test();
    sample_test();
    impact_handoff_test();
    loss_test();
    copy_falls();
    printf("PASS pilot recovery: AI target exclusion either role, consent, practice, nonlethal "
           "AP=1, true knockdown, neutral inputs, checkpoint recovery only, old token, stale pilot "
           "and scripts (%u heartbeats)\n",
           events);
    return 0;
}
