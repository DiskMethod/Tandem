/* Actual w_claim / lifetime / forwarding tests. The separate x64 test
   checks the production math against the game's own calculation. */
enum {
    W_TEST_FIT = BOOK + 0x8000,
    W_TEST_OS = BOOK + 0xa000,
    W_TEST_CHIP = BOOK + 0xb000,
    W_TEST_ROW = BOOK + 0xc000
};

static unsigned os_sinks, os_callbacks, os_stock, os_scenario;
static float os_sample[6], os_post;

static int32_t os_rank(uintptr_t chip, uint8_t index) {
    CHECK(chip == W_TEST_CHIP && index < 5);
    return integer(W_TEST_OS + index * 4);
}

static int32_t os_profile(uintptr_t os, uint8_t index) {
    CHECK(os == W_TEST_OS && index < 5);
    return integer(os + index * 4) * (index < 3 ? 3 : 5);
}

static int32_t os_neutral(uintptr_t chip, uint8_t index) {
    CHECK(chip == W_TEST_CHIP && index < 5);
    return (int32_t)os_stock;
}

static void os_lookup(void *record, uint8_t type, int32_t key) {
    CHECK(!type && key == 10010104);
    *(WWeaponRow *)record = (WWeaponRow){.key = key, .base = key - key % 100, .row = W_TEST_ROW};
}

static uint8_t os_direct(uintptr_t damage) {
    CHECK(damage == DMG);
    return integer(DMG + 0x1d8) & 1;
}

static uint8_t os_effect(uintptr_t effects, uint16_t state) {
    CHECK(effects == EFFECTS && state == 1007);
    return 0;
}

static const float os_original[] = {1.f, .5f, .75f, 1.f, 1.25f, 37.f};

static void os_callback(uintptr_t actor, float *out, uint8_t channel, uintptr_t row,
                        uintptr_t hit) {
    CHECK((actor == NPC || actor == PILOT) && channel == 2 && row == PARAM
          && (hit == HIT || hit == HIT + 16));
    memcpy(out, os_original, sizeof(os_original));
    os_callbacks++;
}

static void os_probe(uintptr_t caller, uintptr_t target, uintptr_t hit) {
    float result[6] = {0};
    w_factor(0, caller, target, result, 2, PARAM, hit);
    CHECK(!memcmp(result, os_original, sizeof(result)));
}

static void os_sink(uintptr_t damage, uintptr_t source, uintptr_t hit, uint8_t a, uint32_t b) {
    CHECK(damage == DMG && source == PARTNER && hit == HIT && !a && !b);
    os_sinks++;
    uintptr_t call = IMAGE + W_FACTOR_RETURN;
    os_probe(call + 1, NPC, HIT);
    os_probe(call, PILOT, HIT);
    os_probe(call, NPC, HIT + 16);
    if (os_scenario == 1)
        w_cancel();
    w_factor(0, call, NPC, os_sample, 2, PARAM, HIT);
    os_probe(call, NPC, HIT); /* never twice */
    CHECK(get(HIT + 0x220, &os_post, 4));
    u8(HIT + 0x2a9, os_direct(DMG));
    if (os_scenario == 2)
        f32(HIT + 0x220, .71f); /* newer engine result */
    if (os_scenario == 3)
        w_cancel(); /* lease lost AFTER the borrow */
}

static void os_fire(bool tuned, bool direct, bool blade) {
    unsigned calls = os_callbacks, counted = os_sinks;
    float restored;
    u8(DMG + 0x1d8, direct);
    u8(W_TEST_ROW + 0x403, blade);
    f32(HIT + 0x220, .85f);
    w_enemy_hit(DMG, PARTNER, HIT);
    CHECK(os_sinks == counted + 1 && os_callbacks == calls + 5 && !w_attack_scope);
    CHECK(get(HIT + 0x220, &restored, 4) && restored == (os_scenario == 2 ? .71f : .85f));
    CHECK(fabsf(os_post - (tuned && direct ? .85f * 1.05f : .85f)) < 1e-6f);
    static const float gun[] = {1.15f, 1.12f, 1.09f, 1.12f, 1.f};
    for (unsigned i = 0; i < 6; i++) {
        float expected = os_original[i] * (tuned && i < 5 ? (blade ? 1.10f : gun[i]) : 1.f);
        CHECK(fabsf(os_sample[i] - expected) < 1e-6f);
    }
}

static void os_tests(void) {
    count = 0;
    initialize(true);
    WTuningApi restore = w_tuning;
    w_tuning = (WTuningApi){{os_callback, os_callback},
                            os_profile,
                            os_neutral,
                            os_rank,
                            os_lookup,
                            os_direct,
                            os_effect};
    w_path.resolve = os_sink;
    guest.data = W_TEST_FIT;
    u64(PARTNER + 0x4700, W_TEST_FIT);
    u8(PARTNER + 0x3b2, 1);
    i32(PARTNER + 0x90, 1);
    u64(EXTRA + 0x228, W_TEST_CHIP);
    module(W_TEST_CHIP, W_TUNE_TYPE, PARTNER);
    u64(W_TEST_CHIP + 0x10, W_TEST_OS);
    u64(W_TEST_FIT + 0x1368, W_TEST_OS);
    i32(W_TEST_FIT + 8, 1);
    u64(NPC + 0x308, EFFECTS);
    u64(EFFECTS, IMAGE + W_EFFECT_OWNER);
    u64(EFFECTS + 0x10, NPC);
    i32(HIT + 0x74, 10010104);
    u64(HIT + 0x1e8, PARTNER);
    u64(HIT + 0x1f0, NPC);
    u8(FLOW + 0xceb, 1);
    for (unsigned i = 0; i < 5; i++)
        i32(W_TEST_OS + 4 * i, (int32_t)(5 - i));
    step(200);
    os_fire(false, true, false); /* no acknowledged ranks */
    for (unsigned i = 0; i < 5; i++)
        fitted[i] = (uint8_t)(5 - i);
    step(300);
    os_fire(true, true, false);
    os_fire(true, false, true);
    os_probe(IMAGE + W_FACTOR_RETURN, NPC, HIT);
    CHECK(atomic_load(&w_ranged) == 1 && atomic_load(&w_blade) == 1
          && atomic_load(&w_direct_hit) == 1);
    puts("host collision to typed multiplier, primary/caller isolation, direct scalar restored and "
         "no double scale.");
    u64(HIT + 0x1e8, PROJECTILES);
    u64(BULLETS, PROJECTILES);
    u64(PROJECTILES, IMAGE + W_PROJECTILE);
    u64(PROJECTILES + 8, 0x8000);
    i32(PROJECTILES + 0x170, 0x8002);
    u64(PROJECTILES + 0xce0, H1);
    os_fire(true, true, false);
    u64(PROJECTILES + 0xce0, H0);
    os_fire(false, true, false);
    u64(PROJECTILES + 0xce0, H1);
    u64(PARTNER + 0x4788, WEAPON);
    u64(WEAPON + 8, PARAM);
    u8(PARAM + 0x15d, 2);
    os_fire(false, true, false);
    u64(PARTNER + 0x4788, 0);
    u64(WEAPON + 8, NPC);
    u64(HIT + 0x1e8, PARTNER);
    i32(W_TEST_OS, 3);
    os_fire(false, true, false);
    i32(W_TEST_OS, 5);
    os_stock = 15;
    os_fire(false, true, true);
    os_stock = 0;
    u8(FLOW + 0xceb, 0);
    os_fire(false, true, false);
    u8(FLOW + 0xceb, 1);
    u64(W_TEST_CHIP + 8, PILOT);
    os_fire(false, true, false);
    u64(W_TEST_CHIP + 8, PARTNER);
    u8(HIT + 0x17d, 8);
    os_fire(false, true, false);
    u8(HIT + 0x17d, 0);
    u8(HIT + 0x276, 3);
    os_fire(false, true, false);
    u8(HIT + 0x276, 0);
    u64(W_TEST_FIT + 0x1410, PARAM);
    os_fire(false, true, false);
    u64(W_TEST_FIT + 0x1410, 0);
    missing = W_TEST_ROW + 0x403;
    os_fire(false, true, false);
    missing = 0;
    os_scenario = 1;
    os_fire(false, true, false);
    step(400);
    os_scenario = 2;
    os_fire(true, true, false);
    CHECK(atomic_load(&w_drift) == 1);
    os_scenario = 3;
    os_fire(true, true, true);
    CHECK(atomic_load(&w_drift) == 1);
    os_scenario = 0;
    memset(fitted, 0, sizeof(fitted));
    w_path.resolve = mock.resolve;
    w_tuning = restore;
    puts("recycled projectile, special attacks, neutral modes, rank/profile mismatch, lost lease "
         "and concurrent result guards.");
}
