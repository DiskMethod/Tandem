/* A terminal sample is not an animation command. Test the production
   transmitter and receiver, not hand-built "confirmation" packets. */
static unsigned phase_attempt, phase_refuse, phase_positives;

static bool phase_post(uint16_t type, const void *bytes, size_t size, bool reliable) {
    if (type == W_PHASE || type == W_ARMOR) {
        WArmors m = {0};
        CHECK(size <= sizeof(m));
        memcpy(&m, bytes, size);
        CHECK(m.header.count == 1);
        if (m.row[0].effects & (UINT64_C(1) << W_END_EFFECT)) {
            CHECK(reliable && type == W_PHASE);
            if (++phase_attempt == phase_refuse)
                return false;
            ++phase_positives;
        }
    }
    return produce(type, bytes, size, reliable);
}

static void phase_pair_test(void) {
    test_subject = 2106800800;
    test_marker = 62505000;
    uint32_t key[] = {test_subject, 0, UINT16_MAX};
    for (unsigned mode = 0; mode < 10; mode++) {
        phase_attempt = phase_positives = 0;
        phase_refuse = mode == 1 ? 1 : (mode == 2 || mode == 6 || mode == 7 || mode == 8) ? 2 : 0;
        encounter(true, true);
        ctx.send = phase_post;
        remove_effect(NPC, 62503000);
        resistant(key, 0);
        invulnerable(key, 0);
        set_floor(NPC, -1);
        step(162);
        step(199);
        if (mode != 4) {
            i32(DATA + 0x278, 0);
            u8(NPC + 0x366, 1);
        }
        step(240);
        if (mode != 3)
            grant(NPC, test_marker);
        step(275);
        if (mode == 5)
            u64(SEAT + 13 * 16, 0); /* slot gone after only one sample */
        step(306);
        if (mode == 4)
            CHECK(!phase_attempt); /* pre-death marker must not travel */
        if (mode == 6)
            u64(SEAT + 13 * 16, NPC + 0x400);
        else
            u64(SEAT + 13 * 16, 0);
        if (mode == 8)
            atomic_fetch_add(&w_revision, 1);
        step(mode == 7 ? 530 : 339);
        bool expected = mode < 3 || mode == 9;
        CHECK(phase_positives == (expected ? 2u : mode == 3 || mode == 4 ? 0u : 1u));
        CHECK(ws.post_witness == expected && ws.phase_retries == (mode == 1 || mode == 2));
        encounter(false, true);
        unsigned prior = death_calls;
        for (unsigned j = 0; j < count; j++) {
            if (kind[j] == W_ARMOR)
                continue; /* ordinary refresh unavailable */
            if (mode == 9 && kind[j] == W_EDGE)
                continue;
            CHECK(recv_at(j));
            if (kind[j] == W_PHASE)
                CHECK(recv_at(j)); /* same serial, no second proof */
            step(140 + 18 * j);
        }
        if (mode == 9) {
            CHECK(!ws.verified_dead && !ws.effects);
            for (unsigned j = 0; j < count; j++)
                if (kind[j] == W_EDGE)
                    CHECK(recv_at(j));
        }
        step(464);
        CHECK(death_calls - prior == (mode != 4));
        CHECK(ws.verified_dead == (mode != 4) && ws.effects == expected
              && ws.effect_visible == expected);
        if (expected) {
            CHECK(integer(EFFECTS + 8) == STATUS && integer(STATUS) == test_marker);
            remove_effect(NPC, test_marker);
            step(511);
            CHECK(!integer(EFFECTS + 8) && ws.effects == 1);
        }
    }
    test_subject = test_marker = 0;
    puts("D6 phase pairs: real sender, callback admission retries, delay, loss, duplicate, "
         "retirement and custody.");
}
