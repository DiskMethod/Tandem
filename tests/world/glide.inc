/* Same motion, arrival times, reads, HP, NPC and controller. The control
   omits just the sender stamps, reproducing the prior two-arrival path.
   Measure frame travel error, not a simulated FPS or a visual rating. */
static double uneven_motion(WPacket packet, size_t size, bool clocked) {
    initialize(false);
    static const unsigned delay[] = {0, 12, 1, 10, 3, 15, 0, 0, 9, 2, 14, 1};
    unsigned index = ws.active[0], next = 0, n = 0, checks = 0, prior = 0;
    double prev = 0, error = 0;
    for (unsigned step_no = 0; step_no <= 180; step_no++) {
        unsigned t = (step_no * 1000 + 30) / 60;
        ctx.now = w_test_time = 100 + t;
        while (next + delay[n % W_COUNT(delay)] <= t) {
            packet.row[0].point[0] = 30000 + 60 * (int)next;
            packet.row[0].health = next >= 800 ? 60 : 90;
            packet.header.serial++;
            CHECK(world_receive_aged(&ctx, W_MOTION, &packet, size, 0,
                                     clocked ? UINT64_C(8560117) + next : 0));
            n++;
            next = (n * 1000 + 15) / 30;
        }
        step(100 + t);
        CHECK(hp() == (next > 800 ? 60 : 90));
        float pos;
        CHECK(get(BODY + 0x60, &pos, sizeof pos));
        double x = pos * 1000.;
        if (t >= 300) {
            error += fabs((x - prev) - 60. * (t - prior));
            checks++;
            if (clocked)
                CHECK(x >= prev - .1 && x <= 32001. + 60. * t);
        }
        prev = x;
        prior = t;
    }
    CHECK(w_track(index)->last_frame == packet.header.serial);
    if (clocked)
        CHECK(ws.blends > 160 && !ws.reseeded);
    else
        CHECK(!ws.blends);
    return error / checks;
}

static void glide_test(WPacket packet, size_t size) {
    double a = uneven_motion(packet, size, false), b = uneven_motion(packet, size, true);
    printf("Pose spacing: 60 m/s, 30 Hz snapshots, 60 Hz consumer; mean absolute step error %.2f "
           "-> %.2f mm.\n",
           a, b);
    CHECK(a > 200 && b < 50 && b * 5 < a);
    WFrame f = packet.row[0];
    WGlide g = {0};
    WBlend pose;
    for (unsigned i = 0; i < 10; i++) {
        f.point[0] = i * 1000;
        CHECK(!wg_push(&g, &f, &f, 999000 + i * 20, 50 + (i / 2) * 40));
    }
    CHECK(wg_read(&g, 210, 50, &pose));
    CHECK(pose.a[0] == 6000 && pose.b[0] == 7000 && pose.phase == .5);
    CHECK(wg_read(&g, 600, 50, &pose) && pose.b[0] == 9000 && pose.phase == 1.);
    CHECK(!wg_read(&g, 250, 211, &pose));
    WFrame old = f;
    f.lifetime++;
    CHECK(wg_push(&g, &old, &f, 999200, 250));
    CHECK(!wg_read(&g, 250, 50, &pose));
    CHECK(!wg_push(&g, &f, &f, 999220, 270));
    CHECK(wg_push(&g, &f, &f, 999210, 290) && !wg_read(&g, 290, 50, &pose));
    CHECK(!wg_push(&g, &f, &f, 999240, 310));
    f.point[0] += 300000;
    CHECK(wg_push(&g, &f, &f, 999273, 350));
    CHECK(!wg_read(&g, 350, 50, &pose));
    f.flags = W_DEFEAT;
    f.health = 0;
    CHECK(!wg_push(&g, &f, &f, 999300, 370) && !g.count);
    puts("Pose fences: burst, timestamp reversal, rebind, teleport, defeat and no extrapolation.");
}
