/* Display calls only. Nothing may synthesize a failure or restore a
   model AC6 meant to hide. All addresses refer to this fixture. */
enum { TEST_VIEW = 0x45000, TEST_RACK = 0x46000, TEST_DRAW = 0x47000, TEST_VT = 0x48000 };

static unsigned given_stock, given_view, given_rack;
static uint64_t test_shot;
static unsigned wrong_subject;

bool camera_subject(uint64_t generation, uintptr_t *actor, uint64_t *handle) {
    if (!test_shot || generation != test_shot)
        return false;
    *actor = wrong_subject == 1 ? HOME : WING;
    *handle = wrong_subject == 2 ? 103 : 102;
    return true;
}

static void keep_visibility(uintptr_t actor) {
    CHECK(actor == HOME || actor == WING || actor == ENEMY);
    given_stock++;
}

static void body_visibility(uintptr_t owner, int32_t enabled) {
    CHECK(owner == TEST_VIEW && !enabled);
    given_view++;
}

static void rack_visibility(uintptr_t owner, int32_t enabled) {
    CHECK(owner == TEST_RACK && !enabled);
    given_rack++;
}

static inline void presentation_test(void) {
    CRPair pair;
    CHECK(take(&pair) && pair.campaign && pair.partner_down && !pair.down);
    crv.stock = keep_visibility;
    crv.view = body_visibility;
    crv.parts = rack_visibility;
    put(WING + 0x58, 8, TEST_VIEW);
    put(WING + 0x47f8, 8, TEST_RACK);
    put(TEST_VIEW, 8, TEST_VT);
    put(TEST_VT + 0x18, 8, BASE + CRV_VIEW);
    put(TEST_VIEW + 0x18, 8, TEST_DRAW);
    put(TEST_RACK, 8, BASE + CRV_RACK);
    put(TEST_RACK + 8, 8, TEST_VIEW);
    unsigned before = word(WING + DATA + 0x278);
    crv_present(HOME);
    crv_present(ENEMY);
    crv_present(WING);
    CHECK(given_stock == 2 && given_view == 1 && given_rack == 1);
    CRPair copy = pair;
    copy.down = true;
    publish(&copy);
    crv_present(WING);
    copy = pair;
    copy.campaign = false;
    publish(&copy);
    crv_present(WING);
    copy = pair;
    copy.partner_down = false;
    publish(&copy);
    crv_present(WING);
    copy = pair;
    copy.until = ms;
    publish(&copy);
    crv_present(WING);
    publish(&pair);
    put(WING + 8, 8, 302);
    crv_present(WING);
    put(WING + 8, 8, 102);
    put(TEST_RACK + 8, 8, TEST_VIEW + 8);
    crv_present(WING);
    put(TEST_RACK + 8, 8, TEST_VIEW);
    put(TEST_VT + 0x18, 8, 0);
    crv_present(WING);
    put(TEST_VT + 0x18, 8, BASE + CRV_VIEW);
    put(HOME + 0x58, 8, TEST_VIEW);
    crv_present(WING);
    put(HOME + 0x58, 8, 0);
    unbind();
    crv_present(WING);
    CHECK(given_stock == 11 && given_view == 1 && given_rack == 1);
    publish(&pair);
    crv_present(WING);
    CHECK(given_stock == 11 && given_view == 2 && given_rack == 2
          && word(WING + DATA + 0x278) == before);
    puts("PASS KO presentation: only the confirmed downed guest; AC6 retains the primary outside "
         "an active spectator shot.");
    /* No primary hide on a bare 1 AP bar, after Switch Camera, in
       local fallback, a changed life, or against the survivor itself. */
    put(HOME + 0x58, 8, TEST_VIEW);
    put(HOME + 0x47f8, 8, TEST_RACK);
    put(WING + 0x58, 8, 0);
    put(WING + 0x47f8, 8, 0);
    copy = pair;
    copy.down = true;
    copy.partner_down = false;
    uint64_t old = atomic_load(&knocked);
    unsigned old_stock = given_stock;
    test_shot = copy.stamp;
    publish(&copy);
    crv_present(HOME);
    CHECK(given_stock == old_stock + 1);
    atomic_store(&knocked, copy.stamp << 4 | CR_KNOCKED);
    crv_present(HOME);
    CHECK(given_view == 3 && given_rack == 3);
    copy.ac[1] = (CRPilot){0};
    publish(&copy);
    crv_present(HOME);
    CHECK(given_view == 4 && given_rack == 4); /* presentation only */
    crv_present(WING);
    wrong_subject = 1;
    crv_present(HOME);
    wrong_subject = 2;
    crv_present(HOME);
    wrong_subject = 0;
    put(WING + 0x58, 8, TEST_VIEW);
    crv_present(HOME);
    put(WING + 0x58, 8, 0);
    put(WING + CTRL + 0x170, 8, HOME);
    crv_present(HOME);
    put(WING + CTRL + 0x170, 8, WING);
    test_shot++;
    crv_present(HOME);
    test_shot = 0;
    crv_present(HOME);
    CHECK(given_view == 4 && given_rack == 4 && given_stock == old_stock + 8);
    crv.installed = crv.late = true;
    put(HOME + 0x4ac4, 1, 8);
    recovery_map_presentation(WORLD, HOME); /* no surviving camera */
    test_shot = copy.stamp;
    recovery_map_presentation(WORLD, WING);
    recovery_map_presentation(WORLD + 16, HOME);
    put(HOME + 0x4ac4, 1, 0);
    recovery_map_presentation(WORLD, HOME);
    put(HOME + 0x4ac4, 1, 0x48);
    recovery_map_presentation(WORLD, HOME);
    put(HOME + 0x4ac4, 1, 8);
    crv.late = false;
    recovery_map_presentation(WORLD, HOME);
    crv.late = true;
    wrong_subject = 1;
    recovery_map_presentation(WORLD, HOME);
    wrong_subject = 0;
    copy.partner_down = true;
    publish(&copy);
    recovery_map_presentation(WORLD, HOME);
    unbind();
    recovery_map_presentation(WORLD, HOME);
    CHECK(given_view == 4 && given_rack == 4 && given_stock == old_stock + 8);
    copy.partner_down = false;
    publish(&copy);
    recovery_map_presentation(WORLD, HOME);
    CHECK(given_view == 4 && given_rack == 5 && given_stock == old_stock + 8
          && atomic_load(&crv.redrawn) == 1 && mem[HOME + 0x4ac4] == 8);
    crv.installed = crv.late = false;
    test_shot = 0;
    put(HOME + 0x4ac4, 1, 0);
    atomic_store(&knocked, old);
    publish(&pair);
    put(HOME + 0x58, 8, 0);
    put(HOME + 0x47f8, 8, 0);
    puts("PASS viewer body: retained pilot only in the actual survivor shot, full and "
         "display-only; 8 refusals");
    puts("PASS viewer rack: late stock reveal only, 9 refusals; no primary state or body writes");
}
