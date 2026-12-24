/* Same policy and call shape as the executable. This fixture owns the
   map and all bodies. Never substitute a physical game object. */
#define TEST_RVA UINT64_C(0x140000000)

enum {
    MANAGER = 0x30000,
    MAP_TEST = 0x32000,
    SURFACE = 0x34000,
    METHOD = 0x36000,
    FILTER = 0x38000,
    F_CLEAR,
    F_DROP,
    F_CLIFF,
    F_CEILING,
    F_CROSSBAR,
    F_STEEP,
    F_BUMP,
    F_SIDE,
    F_GARBAGE,
    F_INVALID,
    F_SWAP,
    F_OWNER,
    F_LOST,
    F_ANCHOR,
    F_OTHER_FLOOR,
    F_OVERHANG,
    F_AIR,
    F_FAR,
    F_METHOD,
    F_NATIVE
};

static unsigned scenario, rays;
static float floor_y;

static bool cast_read(uintptr_t addr, void *out, size_t bytes) {
    if (!scenario)
        return false;
    uint64_t v = 0;
    for (unsigned j = 0; j < sizeof land_abi / sizeof *land_abi; j++)
        if (addr == TEST_RVA + land_abi[j].at) {
            assert(bytes == 8);
            v = land_abi[j].word ^ (scenario == F_NATIVE);
            memcpy(out, &v, bytes);
            return true;
        }
    if (addr == TEST_RVA + LAND_MAP)
        v = MANAGER;
    else if (addr == MANAGER + 0x78)
        v = MAP_TEST;
    else if (addr == MAP_TEST + 0x10)
        v = SURFACE;
    else if (addr == SURFACE + 0x20)
        v = METHOD;
    else if (addr == METHOD + 0x148)
        v = scenario == F_METHOD ? MANAGER : TEST_RVA + 0x12345;
    else if (addr == PILOT_BODY || addr == OTHER_BODY)
        v = TEST_RVA + AC6_PHYSICS_TYPE;
    else if (addr == OTHER_BODY + 8)
        v = LEADER + (scenario == F_OWNER);
    else if (addr == OTHER_BODY + 0xe0)
        v = FILTER;
    else if (addr == FILTER + 0x10) {
        if (scenario == F_LOST && rays >= 4)
            return false;
        v = 0x64000 + (scenario == F_SWAP && rays >= 10);
    } else if (addr == PILOT_BODY + 0x271 || addr == OTHER_BODY + 0x271)
        v = scenario != F_AIR && scenario != F_ANCHOR;
    else if (addr == PILOT_BODY + 0x88 || addr == OTHER_BODY + 0x88)
        v = scenario == F_FAR ? 0x40400000 : 0;
    else if (addr == PILOT_BODY + 0x90 || addr == OTHER_BODY + 0x90) {
        const float n[] = {0, scenario == F_STEEP ? .3f : 1.f, 0};
        assert(bytes == 12);
        memcpy(out, n, bytes);
        return true;
    } else
        return false;
    assert(bytes <= 8);
    memcpy(out, &v, bytes);
    return true;
}

static uint8_t test_land_trace(uintptr_t world, uint32_t mask, const LandVector *pos,
                               const LandVector *delta, uintptr_t filter, LandVector *result,
                               LandVector *normal, uint32_t *surface, uint32_t *material,
                               float *frac, uint8_t *more) {
    assert(scenario && world == MAP_TEST && mask == 0x02000061 && filter == FILTER);
    assert(!(((uintptr_t)pos | (uintptr_t)delta | (uintptr_t)result | (uintptr_t)normal) & 15));
    assert(!frac && !more && pos->w == 1.f && delta->w == 0.f);
    assert(*surface == 0xffffff && *material == UINT32_MAX);
    ++rays;
    if (scenario == F_INVALID)
        return 3;
    if (delta->y > .1f && fabsf(delta->x) + fabsf(delta->z) < .01f)
        return scenario == F_OVERHANG;
    if (fabsf(delta->x) + fabsf(delta->z) > .01f)
        return hypotf(delta->x, delta->z) < 18.f ? scenario == F_CROSSBAR : scenario == F_SIDE;
    assert(delta->y < 0.f);
    if (scenario == F_DROP || (scenario == F_CLIFF && rays == 5))
        return 0;
    if (scenario == F_ANCHOR && delta->y > -23.5f && (pos->x > 205.f || pos->x < 195.f))
        return 0;
    *result = (LandVector){pos->x, floor_y, pos->z, 1};
    *normal = (LandVector){0, 1, 0, 0};
    if (rays == 2 && scenario == F_CEILING)
        result->y += 9;
    if (rays == 2 && scenario == F_OTHER_FLOOR)
        result->y -= 5;
    if (rays == 3 && scenario == F_BUMP)
        result->y += 1.5f;
    if (rays == 3 && scenario == F_GARBAGE)
        normal->x = NAN;
    if (scenario == F_STEEP)
        *normal = (LandVector){.8f, .6f, 0, 0};
    return 1;
}
