/* Public game accessors are replaced here; our actual reader, scope
   checks and loan return run over a local movie and its real layout. */
#include <stdarg.h>
static _Alignas(8) uint8_t field_view[FE_FADE + 16], fade_rows[FE_COUNT][0x100];
static _Alignas(8) uint8_t test_guns[AUTO_BODY + 0xa0], gun[HUD_LIMIT][0xa0];
static unsigned gun_bits, gun_calls, gun_moves, gun_start, gun_block;
static bool auto_visible, expect_multi;
static uintptr_t group[FE_COUNT];
static AcVector registry;
static unsigned visits, sets, bits;
static bool in_camera;
static unsigned missing_fade, alias_fade, lookups;

static AcWidget *lookup_fade(uintptr_t parent, AcWidget *w, const char *key, ...) {
    CHECK(locked && parent == (uintptr_t)field_view + FE_ROOT && !title_ref);
    if ((uintptr_t)key == IMAGE_BASE + AUTO_NAME) {
        title_ref = (uintptr_t)w;
        invalid_child = false;
        memcpy(w, test_guns + AUTO_BODY + 8, sizeof *w);
        return w;
    }
    if ((uintptr_t)key == IMAGE_BASE + (expect_multi ? MULTI_FORMAT : SIGHT_FORMAT)) {
        va_list a;
        va_start(a, key);
        int num = va_arg(a, int);
        va_end(a);
        CHECK(num >= 0 && num <= HUD_LIMIT);
        gun_calls++;
        title_ref = (uintptr_t)w;
        unsigned idx = (unsigned)num - gun_start;
        invalid_child = idx >= HUD_LIMIT || idx == gun_block;
        if (!invalid_child)
            memcpy(w, gun[idx] + 8, sizeof *w);
        return w;
    }
    unsigned n = 0;
    while (n < FE_COUNT && (uintptr_t)key != IMAGE_BASE + fade_path[n])
        n++;
    CHECK(n < FE_COUNT);
    lookups++;
    title_ref = (uintptr_t)w;
    invalid_child = (missing_fade & (1u << n)) != 0;
    if (!invalid_child) {
        if (n == alias_fade)
            n = 0;
        memcpy(w, fade_rows[n] + 16, sizeof *w);
    }
    return w;
}

static bool shot(void) {
    return in_camera;
}

static unsigned fade_part(uintptr_t p) {
    CHECK(locked);
    for (unsigned i = 0; i < FE_PERSONAL; i++)
        if ((uintptr_t)fade_rows[i] + 16 == p)
            return i;
    CHECK(false);
    return 0;
}

static uint8_t fade_seen(uintptr_t p) {
    if (p == (uintptr_t)test_guns + AUTO_BODY + 8) {
        CHECK(locked);
        return auto_visible;
    }
    for (unsigned i = 0; i < HUD_LIMIT; i++)
        if (p == (uintptr_t)gun[i] + 8) {
            CHECK(locked);
            return (gun_bits >> i) & 1;
        }
    visits++;
    return (bits >> fade_part(p)) & 1;
}

static void fade_set(uintptr_t p, uint8_t b) {
    if (p == (uintptr_t)test_guns + AUTO_BODY + 8) {
        CHECK(locked && b != auto_visible);
        auto_visible = b;
        return;
    }
    for (unsigned i = 0; i < HUD_LIMIT; i++)
        if (p == (uintptr_t)gun[i] + 8) {
            CHECK(locked && b == !(gun_bits & (1u << i)));
            gun_bits ^= 1u << i;
            gun_moves++;
            return;
        }
    unsigned mask = 1u << fade_part(p);
    CHECK(b == !(bits & mask));
    bits ^= mask;
    sets++;
}

static uintptr_t init_fade(void) {
    alias_fade = FE_COUNT;
    missing_fade = lookups = 0;
    fade_names = prior_fade = (AcFadeVisit){0};
    memset(field_view, 0, sizeof field_view);
    uintptr_t obj = (uintptr_t)field_view;
    setq(obj, 0, IMAGE_BASE + HUD_VIEW);
    setq(obj, 16, IMAGE_BASE + 0x39b1768);
    setq(obj, FE_ROOT, IMAGE_BASE + HUD_MOVIE);
    setq(obj, FE_ROOT + 0x40, pool);
    setd(obj, FE_ROOT + 0x48, 74);
    setq(obj, FE_ROOT + 0x50, uid);
    setq(obj, FE_FADE, (uintptr_t)&registry);
    registry = (AcVector){0, (uintptr_t)group, (uintptr_t)group + sizeof group,
                          (uintptr_t)group + sizeof group};
    for (unsigned i = 0; i < FE_COUNT; i++) {
        uintptr_t at = group[i] = (uintptr_t)fade_rows[i];
        setq(at, 0, IMAGE_BASE + (i % 2 ? 0x39ab038 : 0x39ab060));
        setq(at, 16, IMAGE_BASE + HUD_MOVIE);
        setq(at, 0x50, pool);
        setd(at, 0x58, 74);
        setq(at, 0x60, at + 0x78);
    }
    in_camera = true;
    online = false;
    bits = (1u << FE_COUNT) - 1;
    sets = visits = 0;
    return obj;
}

static void sight_test(void) {
    sight_ready = true;
    uintptr_t h = (uintptr_t)test_guns;
    uint32_t patterns[] = {0, UINT32_MAX, 0x80000000, 0x7ff00005};
    unsigned cases = 0;
    for (gun_start = 0; gun_start < 2; gun_start++)
        for (unsigned size = 1; size <= HUD_LIMIT; size++) {
            uintptr_t root = init_fade();
            setq(root, HUD_CONTROLS, h);
            setq(h, SIGHT_COUNT, size);
            sight_points.names = sight_points.prior = (AcSights){0};
            gun_calls = gun_moves = 0;
            gun_block = HUD_LIMIT;
            for (unsigned i = 0; i < HUD_LIMIT; i++) {
                uintptr_t m = (uintptr_t)gun[i];
                setq(m, 8, IMAGE_BASE + HUD_MOVIE);
                setq(m, 0x48, pool);
                setd(m, 0x50, 74);
                setq(m, 0x58, m + 0x80);
                setq(h, SIGHT_POOL + sizeof(AcHudSlot) * i, (uintptr_t)gun[HUD_LIMIT - 1 - i]);
            }
            /* Empty personal fade loan may still need to return the pips. */
            bits = 0;
            for (unsigned j = 0; j < 4; j++) {
                gun_bits = patterns[j];
                watch_surface(root, false);
                CHECK(!locked && !title_ref && gun_calls == 33 && !prior_fade.changed
                      && gun_bits == (patterns[j] & ~(UINT32_MAX << (32 - size))));
                in_camera = j != 3;
                watch_surface(root, true);
                CHECK(gun_bits == patterns[j] && !sight_points.prior.changed && !locked);
                cases++;
            }
            watch_surface(root, false);
            CHECK(!sight_points.identified);
        }
    CHECK(cases == 256);
    gun_start = 0;
    gun_moves = 0;
    gun_bits = UINT32_MAX;
    in_camera = true;
    uintptr_t root = (uintptr_t)field_view;
    for (unsigned i = 0; i < HUD_LIMIT; i++) {
        gun_block = i;
        clock_ms += 501;
        watch_surface(root, false);
        watch_surface(root, true);
        CHECK(!gun_moves && !title_ref);
    }
    gun_block = HUD_LIMIT;
    clock_ms += 501;
    setq(h, SIGHT_COUNT, 33);
    watch_surface(root, false);
    CHECK(!gun_moves);
    setq(h, SIGHT_COUNT, 32);
    setq(h, SIGHT_POOL, (uintptr_t)gun[0]);
    watch_surface(root, false);
    CHECK(!gun_moves);
    setq(h, SIGHT_POOL, (uintptr_t)gun[31]);
    watch_surface(root, false);
    CHECK(gun_moves == 32 && !gun_bits);
    setq((uintptr_t)gun[4], 0x58, (uintptr_t)gun[4] + 0x88);
    watch_surface(root, true);
    CHECK(gun_moves == 63 && gun_bits == (UINT32_MAX ^ 16u) && !locked && !title_ref);
    setq(h, SIGHT_COUNT, 0);
    uintptr_t auto_root = h + AUTO_BODY;
    setq(auto_root, 8, IMAGE_BASE + HUD_MOVIE);
    setq(auto_root, 0x48, pool);
    setd(auto_root, 0x50, 74);
    setq(auto_root, 0x58, auto_root + 0x80);
    expect_multi = true;
    for (unsigned i = 0; i < HUD_LIMIT; i++)
        setq(h, MULTI_POOL + i * sizeof(AcHudSlot), (uintptr_t)gun[i]);
    setq(h, MULTI_POOL + 0x308, HUD_LIMIT);
    gun_calls = 0;
    for (unsigned round = 0; round < 256; round++) {
        gun_bits = round * 0x04120421u;
        auto_visible = round & 1;
        watch_surface(root, false);
        CHECK(!gun_bits && !auto_visible && gun_calls == 33 && !title_ref
              && sight_missiles.identified && sight_automatic.identified);
        watch_surface(root, true);
        CHECK(gun_bits == round * 0x04120421u && auto_visible == (round & 1) && !title_ref
              && !locked);
    }
    watch_surface(root, false);
    setq(auto_root, 0x58, auto_root + 0x88);
    watch_surface(root, true);
    CHECK(!auto_visible && gun_bits == 255 * 0x04120421u);
    expect_multi = false;
    sight_ready = false;
    init_fade();
    puts("Spectator locks: 256 sight sets, missing/duplicate/refreshed pips and wrong count "
         "refused.");
    puts("Spectator weapons: 256 multi-lock and auto-sight updates; changed movie on release "
         "skipped.");
}

static void spectator_hud_test(void) {
    CHECK(fade_schema());
    widgets = (AcWidgets){lookup_fade, verify_widget, label_widget, clear_widget,
                          end_widget,  format_app,    drop_pair};
    for (wrong_label = 0; wrong_label < FE_COUNT; wrong_label++)
        CHECK(!fade_schema());
    watch_ops = (AcWatch){fade_seen, fade_set, shot};
    uintptr_t owner = init_fade();
    const unsigned mask = (1u << FE_PERSONAL) - 1;
    for (unsigned round = 0; round < 66; round++) {
        unsigned first = (round * 7919u) & ((1u << FE_COUNT) - 1);
        bits = first;
        watch_surface(owner, false);
        CHECK(!locked && bits == (first & ~mask) && prior_fade.changed == (first & mask));
        CHECK(atomic_load(&ac_meter.watching) == 1 + FE_COUNT * 2);
        in_camera = round != 65;
        watch_surface(owner, true);
        CHECK(!locked && bits == first && !prior_fade.changed);
        CHECK(lookups == FE_COUNT && !title_ref);
    }
    unsigned saved = sets;
    watch_surface(owner, false);
    CHECK(!atomic_load(&ac_meter.watching) && sets == saved);
    for (unsigned i = 0; i < FE_COUNT; i++) {
        init_fade();
        registry.end = registry.begin + i * 8;
        missing_fade = 1;
        watch_surface(owner, false);
        CHECK(!visits && !sets && !prior_fade.changed);
        init_fade();
        setq(group[i], 0, IMAGE_BASE + 0x39ab010);
        watch_surface(owner, false);
        CHECK(!visits && !sets);
        init_fade();
        setd(group[i], 0x58, 0);
        watch_surface(owner, false);
        CHECK(!visits && !sets);
        init_fade();
        setq(group[i], 0x60, group[(i + 1) % FE_COUNT] + 0x78);
        watch_surface(owner, false);
        CHECK(!visits && !sets);
    }
    init_fade();
    online = true;
    watch_surface(owner, false);
    CHECK(!visits && !sets);
    init_fade();
    watch_surface(owner, false);
    CHECK(sets == FE_PERSONAL && bits == mask + 1);
    setq(group[1], 0x60, group[1] + 0x80); /* replaced asset, same view */
    watch_surface(owner, true);
    CHECK(bits == ((1u << FE_COUNT) - 1 - 2) && !prior_fade.changed);
    init_fade();
    watch_surface(owner, false);
    setq(owner, FE_ROOT + 0x50, uid + 8);
    watch_surface(owner, true);
    CHECK(sets == FE_PERSONAL && !prior_fade.changed && !locked);
    /* Actual game field builds exposed only 15 of the 18 controls.
       Test every choice of omitted names, with BossGauges *first*
       wherever present and all other items in reverse order. */
    unsigned shapes = 0;
    for (unsigned i = 0; i < FE_COUNT; i++)
        for (unsigned j = i + 1; j < FE_COUNT; j++)
            for (unsigned k = j + 1; k < FE_COUNT; k++) {
                init_fade();
                missing_fade = 1u << i | 1u << j | 1u << k;
                unsigned n = 0;
                for (unsigned v = FE_COUNT; v; v--)
                    if (!(missing_fade & (1u << (v - 1))))
                        group[n++] = (uintptr_t)fade_rows[v - 1];
                CHECK(n == 15);
                registry.end = registry.begin + n * 8;
                unsigned original = bits & ~missing_fade;
                bits = original;
                unsigned drops = view_ends;
                watch_surface(owner, false);
                CHECK(bits == (original & ~mask) && !locked && !title_ref && lookups == FE_COUNT);
                CHECK(view_ends == drops + FE_COUNT && atomic_load(&ac_meter.watching) == 31);
                watch_surface(owner, true);
                CHECK(original == bits && !prior_fade.changed && !locked);
                shapes++;
            }
    CHECK(shapes == 816);
    init_fade();
    alias_fade = FE_PERSONAL;
    watch_surface(owner, false);
    CHECK(!sets && !prior_fade.changed && lookups == FE_COUNT && !title_ref);
    alias_fade = FE_COUNT;
    watch_surface(owner, false);
    CHECK(lookups == FE_COUNT && !sets);
    clock_ms += 501;
    watch_surface(owner, false);
    CHECK(lookups == 2 * FE_COUNT && bits == mask + 1);
    watch_surface(owner, true);
    CHECK(bits == 2 * mask + 1);
    sight_test();
    watch_ops = (AcWatch){0};
    puts("Spectator names: 816 sparse 15-slot rosters, reversed order, alias refusal, refresh and "
         "return.");
    puts("Spectator HUD: 66 native visibility sets, 72 partial/replaced vectors refused, boss "
         "excluded, controls returned.");
}
