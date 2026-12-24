/* A long attack can last through the first local score offer. Receipt,
   not a blind timer, gates rest. Superseded authority still expires. */
static void f_slow_turn(void) {
    for (unsigned side = 0; side < 2; side++)
        for (unsigned mode = 0; mode < 4; mode++) {
            f_start(true);
            unsigned i = ws.active[0];
            WAttention *a = &w_track(i)->attention;
            u64(AGENT + 0x2348, side ? H0 : H1);
            game.xyz1000[0] = side ? 300000 : 10000;
            ctx.peer_xyz[0] = side ? 10000 : 300000;
            uintptr_t node = side ? B1 : B0;
            WFrame f;
            WImpact v = {0};
            for (unsigned n = 1; n <= 90; n++) {
                ctx.now = w_test_time = 100 + 100 * n;
                w_publish_party(&ctx);
                if (n == 53 && mode == 1)
                    game.xyz1000[0] = ctx.peer_xyz[0] = 200000;
                CHECK(w_capture(&ctx, i, &f, &v));
                if (n == 52) {
                    CHECK(a->window && !a->rest);
                    if (mode == 0)
                        CHECK(f_score(node, .1f) > 0);
                    if (mode == 2) {
                        f_normal = 2.f;
                        CHECK(f_score(node, .1f) == 2.f);
                        f_normal = 0;
                    }
                    if (mode == 3) {
                        w_test_time += W_AUTH_MS + 1;
                        CHECK(!f_score(node, .1f));
                        w_test_time = ctx.now;
                    }
                }
                if (n == 54) {
                    if (mode < 2)
                        CHECK(!a->window && !f_score(node, .1f));
                    else
                        CHECK(a->window && !a->rest);
                }
            }
            CHECK(!a->window && !f_score(node, .1f));
            CHECK(mode == 1 ? !a->rest : a->rest != 0);
        }
    puts("Long focus: 8 delayed evaluations, withdrawal, native scores and expired authority "
         "controls.");
}
