/* The same C module runs first as the host and then the wing, exchanging
   actual serialized messages. All actors, collisions and times are synthetic. */
static void overload_edges(void) {
    count = 0;
    initialize(true);
    CHECK(emitted[0].row[0].flags & W_ACS_KNOWN);
    reaction(DMG, 1);
    u8(ACT + 0x1cd, 1);
    step(140);
    CHECK(kind[2] == W_EDGE && (emitted[2].row[0].flags & W_ACS_HELD) && kind[3] == W_IMPACT);
    WImpacts lock = {0};
    memcpy(&lock, emitted + 3, length[3]);
    CHECK(lock.row[0].reaction == emitted[2].row[0].body_epoch && !lock.row[0].count
          && lock.row[0].total == 90);
    step(180);
    step(214);
    CHECK(count == 6 && kind[4] == W_MOTION && kind[5] == W_MOTION);
    reaction(DMG, 0);
    u8(ACT + 0x1cd, 0);
    u8(ACT + 0x58, 1);
    step(250);
    step(290);
    CHECK(count == 9 && kind[6] == W_EDGE && !(emitted[6].row[0].flags & W_ACS_HELD)
          && kind[7] == W_IMPACT && kind[8] == W_MOTION);

    initialize(false);
    unsigned old = reaction_calls;
    CHECK(recv_at(0) && recv_at(1));
    step(120);
    CHECK(recv_at(2) && recv_at(3));
    step(160);
    CHECK(!ws.held && !ws.reacted && reaction_calls == old);
    CHECK(recv_at(4));
    step(200);
    CHECK(reaction_calls == old && ws.reaction_retry == 1); /* no local body agreement */
    u8(ACT + 0x1cd, 1);
    i32(DMG + 0x130, 44);
    CHECK(recv_at(5));
    step(234);
    CHECK(reaction_calls == old + 1 && ws.held == 1 && ws.reacted == 1
          && integer(DMG + 0x130) == 90);
    CHECK(recv_at(2) && recv_at(4));
    step(248);
    CHECK(reaction_calls == old + 1 && integer(DMG + 0x1c4) == 1);
    u8(ACT + 0x1cd, 0);
    CHECK(recv_at(6) && recv_at(7));
    step(270);
    CHECK(reaction_calls == old + 1);
    CHECK(recv_at(8));
    step(310);
    CHECK(reaction_calls == old + 2 && ws.freed == 1 && ws.reacted == 2 && !integer(DMG + 0x130));
    /* Delayed pressure, even with a newer sequence, cannot ride a later
       normal body state. Player snapshots have no overload field. */
    lock.header.serial = 55;
    CHECK(world_receive(&ctx, W_IMPACT, &lock, length[3]));
    step(322);
    CHECK(!integer(DMG + 0x130) && integer(DMG + 0x1c4) == 1);
    lock.row[0].frame = 55;
    CHECK(!world_receive(&ctx, W_IMPACT, &lock, length[3]));
    lock.row[0].frame = 1;
    lock.row[0].count = 1;
    lock.row[0].entries[0] = (WCharge){10, 50};
    lock.row[0].total += 10;
    CHECK(!world_receive(&ctx, W_IMPACT, &lock, length[3]));
    WPacket p = emitted[2];
    p.row[0].flags &= ~W_ACS_KNOWN;
    CHECK(!world_receive(&ctx, W_EDGE, &p, length[2]));

    initialize(false);
    CHECK(recv_at(0));
    step(120);
    u8(ACT + 0x1cd, 1);
    u8(DMG + 0x1ad, 1);
    CHECK(recv_at(2) && recv_at(3));
    step(160);
    CHECK(recv_at(4));
    step(190);
    CHECK(!ws.reacted && !ws.held && !ws.gauges); /* split local lock */
    u8(DMG + 0x1ad, 0);
    u64(DMG + 0x148, TERMS);
    u64(DMG + 0x150, TERMS - 8);
    CHECK(recv_at(5));
    step(225);
    CHECK(!ws.reacted && !ws.held && !ws.gauges); /* malformed secondary queue */

    initialize(false);
    CHECK(recv_at(0));
    step(120);
    reaction(DMG, 1);
    u8(ACT + 0x1cd, 1);
    CHECK(recv_at(2) && recv_at(3));
    step(160);
    CHECK(ws.held == 1 && !ws.reacted && integer(DMG + 0x1c4) == 1);
    reaction(DMG, 0); /* local action ended first: never refire this edge */
    CHECK(recv_at(4));
    step(200);
    CHECK(recv_at(5));
    step(240);
    CHECK(!ws.reacted && !integer(DMG + 0x130) && integer(DMG + 0x1c4) == 1);
    puts("host ACS enter/exit, native body corroboration, frozen meter, release and no duplicate "
         "reaction.");
}

static void test_npc_launch_belongs_to_one_lifetime(void) {
    count = 0;
    initialize(true);
    LaunchPermit permit = {.behavior = 203000000,
                           .projectile = 30000000,
                           .attack = -1,
                           .alternate = -1,
                           .hand = 255,
                           .dummy = 300};
    uintptr_t actor;
    uint64_t handle, first = world_key(&ctx, HA);
    CHECK(first && world_projectile(&ctx, first, &permit, &actor, &handle));
    i32(DATA + 0x278, 0);
    u8(NPC + 0x366, 1);
    step(141);
    CHECK(!world_projectile(&ctx, first, &permit, &actor, &handle));
    i32(DATA + 0x278, 102);
    u8(NPC + 0x366, 0);
    step(183);
    uint64_t second = world_key(&ctx, HA);
    CHECK(second && first != second && world_handle(&ctx, first) == UINT64_MAX);
    CHECK(world_projectile(&ctx, second, &permit, &actor, &handle));
    unsigned latest = 0;
    for (unsigned j = 0; j < count; j++)
        if (kind[j] == W_EDGE || kind[j] == W_MOTION)
            latest = j;
    CHECK(latest > 2 && emitted[latest].row[0].lifetime != emitted[0].row[0].lifetime);
    step(232);
    unsigned repeat = 0;
    for (unsigned j = latest + 1; j < count; j++)
        if (kind[j] == W_MOTION)
            repeat = j;
    CHECK(repeat);
    initialize(false);
    CHECK(!world_projectile(&ctx, first, &permit, &actor, &handle));
    CHECK(recv_at(0));
    step(136);
    CHECK(world_projectile(&ctx, first, &permit, &actor, &handle));
    CHECK(recv_at(2));
    CHECK(!world_projectile(&ctx, first, &permit, &actor, &handle)); /* staged death */
    step(168);
    CHECK(!hp());
    CHECK(recv_at(latest));
    step(201);
    CHECK(!world_key(&ctx, HA));
    /* Independently observed stock revival on the same handle. */
    i32(DATA + 0x278, 102);
    u8(NPC + 0x366, 0);
    CHECK(recv_at(repeat));
    step(259);
    CHECK(world_key(&ctx, HA) == second && world_handle(&ctx, first) == UINT64_MAX
          && world_projectile(&ctx, second, &permit, &actor, &handle));
    CHECK(!world_projectile(&ctx, first, &permit, &actor, &handle));
    CHECK(!world_note_local(&ctx, first, 0x4000));
    CHECK(recv_at(2));
    step(310);
    CHECK(hp() == 102 && world_key(&ctx, HA) == second);
    step(685);
    CHECK(!world_key(&ctx, HA)); /* stale motion lease */
    puts("NPC launches and targets bind the current life; staged death, stale and recycled "
         "releases rejected.");
}

static uintptr_t wing_round(unsigned index, unsigned generation) {
    uintptr_t bullet = round_at(0, index, generation, true);
    u64(bullet + 0xce0, H1);
    u64(GROUPS + 0x490, H1);
    u64(HIT + 0x1f0, NPC);
    return bullet;
}

static void test_a_confirmed_projectile_can_finish_after_knockout(void) {
    count = 0;
    initialize(true);
    unsigned prior = claims;
    uintptr_t round = wing_round(1, 3);
    projected_members(&ctx, W_PLAYER, 0x4000);
    CHECK(atomic_load(&w_airborne) == 1);
    ctx.peer_down = true;
    step(118);
    u64(HIT + 0x1f0, PILOT);
    w_enemy_hit(DMG, PARTNER, HIT);
    u64(HIT + 0x1f0, NPC);
    u64(round + 0xce0, HA);
    w_enemy_hit(DMG, PARTNER, HIT);
    u64(round + 0xce0, H1);
    i32(GROUPS + 0xac4, -1);
    w_enemy_hit(DMG, PARTNER, HIT);
    i32(GROUPS + 0xac4, 0x400f);
    u8(GROUPS + 0x434, 0);
    w_enemy_hit(DMG, PARTNER, HIT);
    u8(GROUPS + 0x434, 5); /* transient marker cleared by 67B071 */
    CHECK(claims == prior && hp() == 90);
    /* An eligible hit is still the game's own victim and damage result. */
    i32(DATA + 0x278, 16);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(claims == prior + 1 && hp() == 0 && atomic_load(&w_landing) == 1);
    u8(NPC + 0x366, 1);
    step(162);
    WorldStatistics v;
    CHECK(world_statistics(&ctx, &v) && v.wing.defeats == 1 && v.wing.damage == 16 && !v.host.damage
          && ws.archived == 1);

    count = 0;
    initialize(true);
    wing_round(1, 7);
    projected_members(&ctx, W_PLAYER, 0x4000);
    ctx.peer_down = true;
    step(121);
    wing_round(1, 8);
    projected_members(&ctx, W_PLAYER, 0x4000);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(atomic_load(&w_airborne) == 2 && hp() == 90 && claims == prior + 1);
    wing_round(1, 7);
    step(12411);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(hp() == 90 && claims == prior + 1); /* no indefinite lease */

    count = 0;
    initialize(true);
    wing_round(1, 9);
    projected_members(&ctx, W_PLAYER, 0x4000);
    ctx.peer_down = true;
    ctx.epoch++;
    step(131);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(hp() == 90 && claims == prior + 1);
    puts("confirmed direct wing round can finish after KO; no late registration, recycled, expired "
         "or cross-attempt round.");
}

static bool refuse_edges(uint16_t t, const void *data, size_t n, bool reliable) {
    return t != W_EDGE && produce(t, data, n, reliable);
}

static void test_terminal_send_and_scripted_ap_floor(void) {
    count = 0;
    initialize(true);
    i32(DATA + 0x278, 0);
    u8(NPC + 0x366, 1);
    ctx.send = refuse_edges;
    step(141);
    CHECK(count == 2 && ws.archived == 1 && !ws.retired);
    ctx.send = produce;
    u64(SEAT, 0);
    step(191);
    CHECK(count == 3 && kind[2] == W_EDGE && ws.archived == 1 && ws.retired == 1);
    initialize(false);
    unsigned old = death_calls;
    CHECK(recv_at(0));
    step(130);
    i32(DATA + 0x2c4, 7);
    u8(DATA + 0x384, 4);
    CHECK(recv_at(2));
    step(178);
    CHECK(hp() == 7 && ws.delayed == 1 && !ws.kill && !ws.verified_dead);
    WPacket stale = emitted[0];
    stale.header.serial = 100;
    CHECK(world_receive(&ctx, W_MOTION, &stale, length[0]));
    CHECK(ws.stale == 1); /* late activity cannot overwrite this life */
    i32(DATA + 0x2c4, 0);
    u8(DATA + 0x384, 0);
    step(223);
    CHECK(hp() == 7 && !ws.kill);
    step(254);
    CHECK(!hp() && ws.kill == 1 && death_calls == old + 1 && ws.recovered == 1
          && ws.verified_dead == 1);
    step(361);
    CHECK(ws.kill == 1 && death_calls == old + 1);

    initialize(false);
    CHECK(recv_at(0));
    step(122);
    i32(DATA + 0x278, 0); /* zero independently, but no local end signal */
    CHECK(recv_at(2));
    step(170);
    step(249);
    CHECK(!ws.verified_dead && !ws.kill && ws.delayed == 1);
    u8(NPC + 0x366, 1);
    step(326);
    CHECK(ws.verified_dead == 1 && ws.recovered == 1 && !ws.kill && death_calls == old + 1);

    initialize(false);
    CHECK(recv_at(0));
    step(122);
    u8(DATA + 0x384, 1);
    CHECK(recv_at(2));
    step(155);
    CHECK(hp() == 90 && !ws.kill && ws.delayed == 1);
    step(745);
    u8(DATA + 0x384, 0);
    step(864);
    CHECK(hp() == 90 && !ws.kill && !ws.verified_dead && ws.declined == 1);
    puts("failed terminal send, retirement, script AP floor, local zero vs end, immunity expiry "
         "and one genuine conclusion.");
}

static void terminal_status(void) {
    test_subject = 2106800800u;
    test_marker = 62505000;
    encounter(true, true);
    WPacket end = emitted[0];
    WArmors marker = {0};
    memcpy(&marker, emitted + 2, length[2]);
    marker.header.serial = 40;
    WArmor *a = marker.row;
    *a = (WArmor){.key = a->key,
                  .lifetime = a->lifetime,
                  .maximum = a->maximum,
                  .fields = W_STATUS,
                  .effects = UINT64_C(1) << W_END_EFFECT,
                  .frame = emitted[0].header.serial};
    end.header.serial = 43;
    WFrame *f = end.row;
    *f = (WFrame){.key = f->key,
                  .lifetime = f->lifetime,
                  .maximum = f->maximum,
                  .base = f->base,
                  .flags = W_DEFEAT,
                  .rotation = {0, 0, 0, 32767}};
    encounter(false, true);
    unsigned old = death_calls;
    CHECK(recv_at(0) && world_receive(&ctx, W_PHASE, &marker, length[2]));
    step(144);
    marker.header.serial = 41;
    CHECK(world_receive(&ctx, W_ARMOR, &marker, length[2]));
    step(185);
    CHECK(hp() > 0 && !ws.effects
          && !integer(EFFECTS + 8)); /* even two confirmations cannot cause death */
    set_floor(NPC, 1);
    marker.header.serial = 44;
    marker.row->frame = end.header.serial;
    CHECK(world_receive(&ctx, W_EDGE, &end, length[0]));
    CHECK(world_receive(&ctx, W_PHASE, &marker, length[2]));
    step(220);
    CHECK(hp() == 1 && !ws.verified_dead && !ws.effects && !integer(EFFECTS + 8));
    set_floor(NPC, -1);
    step(303);
    CHECK(!hp() && ws.verified_dead == 1 && death_calls == old + 1 && ws.effects == 1
          && integer(STATUS) == 62505000);
    /* Later absence is not permission to cancel the death sequence. */
    marker.row[0].effects = 0;
    for (unsigned j = 0; j < 2; j++) {
        marker.header.serial++;
        CHECK(world_receive(&ctx, W_PHASE, &marker, length[2]));
        step(342 + 21 * j);
    }
    CHECK(integer(EFFECTS + 8) == STATUS && ws.effects == 1);
    remove_effect(NPC, 62505000);
    marker.row[0].effects = UINT64_C(1) << W_END_EFFECT;
    for (unsigned j = 0; j < 3; j++) {
        marker.header.serial++;
        CHECK(world_receive(&ctx, W_PHASE, &marker, length[2]));
        step(385 + 23 * j);
    }
    CHECK(!integer(EFFECTS + 8) && ws.effects == 1 && death_calls == old + 1);
    test_subject = 0;
    test_marker = 0;
    puts("post-AP terminal marker: delayed floor, one native endpoint, no trigger before death, "
         "replay or clearing.");
}

static unsigned detached, replace_during_hit;

static void native_retire(uintptr_t damage, uintptr_t source, uintptr_t hit) {
    CHECK(damage == DMG && (source == AGENT || source == 0 || source == PARTNER) && hit == HIT);
    uintptr_t slot;
    CHECK(get(NPC + 0x10, &slot, sizeof(slot)));
    i32(DATA + 0x278, 0);
    u8(NPC + 0x366, 1);
    u64(slot, 0);
    if (replace_during_hit)
        u64(NPC + 8, HA + 1);
    detached++;
}

static void escort_outcome(void) {
    unsigned scored = claims, observed = atomic_load(&w_indirect), loss = atomic_load(&w_loss_seen),
             terminals = atomic_load(&w_end_seen);
    count = 0;
    initialize(true);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(hp() == 74 && claims == scored + 1);
    w_path.hit[0] = native_retire;
    w_enemy_hit(DMG, AGENT, HIT);
    CHECK(!hp() && detached == 1);
    step(302);
    CHECK(ws.archived == 1 && kind[2] == W_EDGE && (emitted[2].row[0].flags & W_DEFEAT));
    WorldStatistics stats;
    CHECK(world_statistics(&ctx, &stats) && stats.wing.damage == 16 && !stats.host.damage
          && !stats.wing.defeats && !stats.host.defeats && !stats.wing.assists
          && !stats.host.assists);
    initialize(false);
    CHECK(recv_at(0));
    step(150);
    CHECK(hp() == 90);
    CHECK(recv_at(2));
    step(338);
    CHECK(!hp() && ws.verified_dead == 1);

    count = 0;
    initialize(true);
    w_enemy_hit(DMG, 0, HIT);
    step(309);
    CHECK(ws.archived == 1 && detached == 2);
    count = 0;
    initialize(true);
    allied = true;
    w_enemy_hit(DMG, PARTNER, HIT);
    allied = false;
    step(312);
    CHECK(ws.archived == 1 && detached == 3 && claims == scored + 1
          && world_statistics(&ctx, &stats) && !stats.wing.damage && !stats.wing.defeats
          && !stats.host.damage && !stats.host.defeats);
    count = 0;
    initialize(true);
    replace_during_hit = 1;
    w_enemy_hit(DMG, AGENT, HIT);
    replace_during_hit = 0;
    step(312);
    CHECK(!ws.archived && detached == 4 && !ws.verified_dead
          && atomic_load(&w_indirect) == observed + 4 && atomic_load(&w_loss_seen) == loss + 3
          && atomic_load(&w_end_seen) == terminals + 3);
    w_path.hit[0] = ordinary;
    puts("NPC, environmental and non-hostile last hits remain stock; terminal observations survive "
         "retirement without pilot credit.");
}

static void recurring_stagger(void) {
    count = 0;
    initialize(true);
    reaction(DMG, 1);
    u8(ACT + 0x1cd, 1);
    step(140);
    WPacket edge = emitted[2];
    CHECK(edge.row[0].flags & W_ACS_HELD);
    initialize(false);
    CHECK(recv_at(0));
    step(117);
    u8(ACT + 0x1cd, 1);
    for (unsigned j = 0; j < 2; j++) {
        edge.header.serial++;
        CHECK(world_receive(&ctx, W_EDGE, &edge, length[2]));
        step(151 + 32 * j);
    }
    CHECK(ws.reacted == 1 && ws.held == 1 && integer(DMG + 0x1c4) == 1);
    reaction(DMG, 0); /* locally released while host is still displaying this stagger */
    ++edge.row[0].body_epoch;
    for (unsigned j = 0; j < 5; j++) {
        edge.header.serial++;
        WPacket p = edge;
        if (j == 2)
            p.row[0].flags &= ~(W_ACS_KNOWN | W_ACS_HELD);
        CHECK(world_receive(&ctx, W_EDGE, &p, length[2]));
        step(221 + 33 * j);
    }
    CHECK(ws.reacted == 1
          && integer(DMG + 0x1c4) == 1); /* new body or unknown gauge is not a new lock */
    edge.row[0].flags &= ~W_ACS_HELD;
    u8(ACT + 0x1cd, 0);
    for (unsigned j = 0; j < 2; j++) {
        edge.header.serial++;
        CHECK(world_receive(&ctx, W_EDGE, &edge, length[2]));
        step(390 + 33 * j);
    }
    CHECK(ws.freed == 1);
    edge.row[0].flags |= W_ACS_HELD;
    u8(ACT + 0x1cd, 1);
    for (unsigned j = 0; j < 3; j++) {
        edge.header.serial++;
        CHECK(world_receive(&ctx, W_EDGE, &edge, length[2]));
        step(460 + 33 * j);
    }
    CHECK(ws.reacted == 2 && ws.held == 2 && integer(DMG + 0x1c4) == 2);
    puts("one ACS repair across multiple body epochs and an unknown sample, and a true repeat on "
         "the same body.");
}
