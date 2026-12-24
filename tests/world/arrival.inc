/* A serial without an impact is not damage. These checks operate on a
   local synthetic pool after the scheduler has cleared the pending bit. */
static void receipt_collision(void) {
    unsigned guards = 0, passes = 0;
    for (unsigned fault = 0; fault <= 26; fault++) {
        count = 0;
        initialize(true);
        unsigned before = claims;
        uintptr_t b = wing_round(1, 3);
        LaunchMembers member;
        LaunchClaim q = make_claim(&ctx, W_PLAYER, 0x4000, &member);
        i32(GROUPS + 0x420, 0);
        u8(GROUPS + 0x434, 11);
        world_note_arrival(&ctx, &q, &member); /* not yet resident */
        u8(GROUPS + 0x434, 5);
        i32(GROUPS + 0x420, 1);
        switch (fault) {
            case 1:
                member.ids[0] ^= 0x4000;
                break;
            case 2:
                q.tag++;
                break;
            case 3:
                q.revision++;
                break;
            case 4:
                q.scene++;
                break;
            case 5:
                q.owner++;
                break;
            case 6:
                ctx.peer_down = true;
                break;
            case 7:
                q.target = H1;
                break;
            case 8:
                q.subject++;
                break;
            case 9:
                q.bone = 79;
                break;
            case 10:
                q.component = true;
                break;
            case 11:
                q.behavior++;
                break;
            case 12:
                q.actor++;
                break;
            case 13:
                q.pool++;
                break;
            case 14:
                q.group++;
                break;
            case 15:
                q.manager++;
                break;
            case 16:
                q.room++;
                break;
            case 17:
                q.peer++;
                break;
            case 18:
                q.epoch++;
                break;
            case 19:
                q.at++;
                break;
            case 20:
                q.kind++;
                break;
            case 21:
                q.dummy++;
                break;
            case 22:
                q.bullet++;
                break;
            case 23:
                member.count++;
                break;
        }
        world_note_arrival(&ctx, &q, &member);
        ctx.peer_down = true;
        if (fault == 24)
            ctx.epoch++;
        step(118);
        if (fault == 25)
            u64(b + 0xce0, HA);
        if (fault == 26)
            wing_round(1, 4);
        w_enemy_hit(DMG, PARTNER, HIT);
        if (fault) {
            CHECK(claims == before);
            ++guards;
        } else {
            CHECK(claims == before + 1);
            ++passes;
        }
    }
    for (unsigned fault = 0; fault <= 9; fault++) {
        count = 0;
        initialize(true);
        uint64_t shot = world_key(&ctx, HA);
        initialize(false);
        CHECK(recv_at(0));
        step(112);
        CHECK(world_key(&ctx, HA) == shot);
        round_at(1, 2, 1, true);
        LaunchMembers members;
        LaunchClaim q = make_claim(&ctx, shot, 0x4001, &members);
        u8(GROUPS + W_GROUP + 0x434, 5);
        if (fault == 7)
            q.subject ^= (UINT64_C(1) << 32);
        if (fault == 8)
            q.revision++;
        if (fault == 9)
            members.ids[0] ^= 0x4000;
        world_note_arrival(&ctx, &q, &members);
        unsigned prior = forwarded;
        step(134);
        round_at(2, 3, 1, false);
        uintptr_t g = GROUPS + 2 * W_GROUP;
        switch (fault) {
            case 1:
                i32(g + 0x600, 181);
                break;
            case 2:
                u64(g + 0x5b0, 1);
                break;
            case 3:
                f32(g + 0x5c0, 1);
                break;
            case 4:
                f32(g + 0xa70 + 12, 26);
                break;
            case 5:
                f32(g + 0xa70 + 2 * 4, .09f);
                break;
            case 6:
                u64(g + 0x5a8, H1);
                break;
        }
        bool original = world_note_local(&ctx, shot, 0x4002);
        w_ac_hit(BOOK + 0x4000, NPC, HIT);
        if (fault) {
            CHECK(original && forwarded == prior + 1);
            ++guards;
        } else {
            CHECK(!original && forwarded == prior);
            ++passes;
        }
    }
    printf("D6 contact: %u delayed registrations (post-KO wing and NPC echo), %u unlike, stale or "
           "torn cases stay uncredited.\n",
           passes, guards);
}
