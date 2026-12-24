/* Keep distance (the pilot's situation) and observed native cadence
   independent. A pilot can be kilometres away in a full-rate scene. */
static unsigned tempo_calls;

static void tempo_request(uintptr_t actor, int32_t period) {
    CHECK(actor == NPC && !period && !(integer(NPC + 0x364) & 1));
    i32(actor + 0x190, 0);
    tempo_calls++;
}

static void tempo_start(bool host, bool away) {
    count = 0;
    initialize(host);
    ctx.peer_scene = ctx.scene;
    ws.peer_scene = ctx.scene;
    unsigned i = ws.active[0];
    if (!host) {
        f_push(123, 10, W_PLAYER, 12);
        step(123);
        CHECK(w_track(i)->bound_to == 12);
    }
    game.xyz1000[0] = away ? 2400000 : 32000;
    ctx.peer_xyz[0] = away ? 32000 : 2400000;
    memset(ws.rates, 0, sizeof ws.rates);
    tempo_calls = 0;
    i32(NPC + 0x188, 0);
    i32(NPC + 0x18c, -2);
    i32(NPC + 0x190, -2);
    ctx.now = w_test_time = 135;
    w_path.cadence = tempo_request;
}

/* Only the original rate sample is permitted. All comparisons must use
   existing rows, never a second scan or a new game call. */
static unsigned audience_reads;

static bool audience_read(uintptr_t address, void *out, size_t n) {
    CHECK(address >= NPC + 0x188 && (address - NPC - 0x188) % 0x800 == 0 && n == 12);
    int32_t rates[] = {0, -2, -2};
    memcpy(out, rates, n);
    audience_reads++;
    return true;
}

static void audience_test(void) {
    unsigned ids[16], used = 0;
    for (unsigned i = 0; i < W_MAX && used < W_COUNT(ids); i++)
        if (w_slots[i] && !w_bar(i) && !w_proxy(i) && !w_driven[i])
            ids[used++] = i;
    CHECK(used == W_COUNT(ids));
    for (unsigned h = 0; h < 2; h++)
        for (unsigned mode = 0; mode < 3; mode++) {
            w_path.cadence = NULL;
            tempo_start(h, h);
            w_clear_service();
            ctx.read = audience_read;
            ctx.now = w_test_time = 2000;
            ctx.down = mode == (h ? 1u : 2u);
            ctx.peer_down = mode == (h ? 2u : 1u);
            game.xyz1000[0] = h == (mode == 2) ? 1950000 : 0;
            ctx.peer_xyz[0] = h == (mode == 2) ? 0 : 1950000;
            CHECK(wt_viewer(&ctx)[0] == 1950000);
            ws.units = used;
            ws.sweep = 5;
            for (unsigned j = 0; j < used; j++) {
                bool moving = j >= 8;
                unsigned i = ws.active[j] = ids[j];
                WTrack *t = w_track(i);
                *t = (WTrack){.ref = {.actor = NPC + 0x800 * j},
                              .phase = W_ACTIVE,
                              .life = 11,
                              .bound_to = 11,
                              .sent = true,
                              .seen = ws.sweep,
                              .verified = 1990,
                              .authority = 1990,
                              .bound = 1100,
                              .applied_hp = 100,
                              .sampled = 1980};
                WLive v = {.ap = {.current = 100},
                           .q = {0, 0, 0, 1},
                           .seat = {.actor = NPC, .status = 4, .want = 4},
                           .pos = {1951.f + j}};
                t->pace.at = 1960;
                memcpy(t->pace.position, v.pos, sizeof v.pos);
                memcpy(t->pace.orientation, v.q, sizeof v.q);
                if (moving)
                    v.pos[0] += 20.f;
                wt_position(&ctx, t, &v);
                WFrame f = {.flags = W_ACTIVE, .health = 100, .lifetime = 11, .key = w_slots[i]};
                WRemote *p = w_remote(i);
                *p = (WRemote){.when = 1990, .before = 1950, .previous = f, .latest = f};
                if (moving)
                    p->latest.point[0] += 20000;
                CHECK(wt_resting(&ctx, i) == !moving);
            }
            audience_reads = 0;
            wt_tick(&ctx);
            CHECK(!tempo_calls && audience_reads == 8 && ws.crowded_views == 1
                  && ws.parked_views == 8 && ws.unselected_views == 8);
            for (unsigned j = 0; j < used; j++) {
                WTrack *t = w_track(ids[j]);
                CHECK(t->pace.priority == (j >= 8 && j < 12) && t->pace.nearby == (j >= 12));
            }
            unsigned i = ids[0];
            WTrack *t = w_track(i);
            WRemote *p = w_remote(i);
            if (h) {
                /* An in-place shot and a body edge clear the resting discount. */
                p->latest.arms[0].entries = 1;
                wt_activity(&ctx, t, &p->latest);
                CHECK(!wt_resting(&ctx, i));
                t->pace.active_at = 0;
                p->latest.body_epoch = 1;
                wt_activity(&ctx, t, &p->latest);
                CHECK(!wt_resting(&ctx, i));
                t->pace.active_at = 0;
                p->latest.health = 90;
                wt_activity(&ctx, t, &p->latest);
                CHECK(!wt_resting(&ctx, i));
                t->pace.active_at = 0;
                WLive turn = {.ap = {.current = 100},
                              .seat = {.actor = NPC, .status = 4, .want = 4},
                              .pos = {1951.f},
                              .q = {0, 1, 0, 0}};
                ctx.now++;
                wt_position(&ctx, t, &turn);
                CHECK(!wt_resting(&ctx, i));
            } else {
                for (unsigned invalid = 0; invalid < 12; invalid++) {
                    WRemote fresh = *p;
                    switch (invalid) {
                        case 0:
                            p->previous.lifetime--;
                            break;
                        case 1:
                            p->previous.placement++;
                            break;
                        case 2:
                            p->before = p->when;
                            break;
                        case 3:
                            p->prior_lag = 900;
                            break;
                        case 4:
                            p->latest.rotation[1] = 3;
                            break;
                        case 5:
                            p->previous.flags = 0;
                            break;
                        case 6:
                            p->latest.health--;
                            break;
                        case 7:
                            p->previous.body_epoch++;
                            break;
                        case 8:
                            p->latest.arms[2].entries++;
                            break;
                        case 9:
                            p->latest.flags |= W_ACS_HELD;
                            break;
                        case 10:
                            p->glide.moved_at = 1990;
                            break;
                        case 11:
                            p->latest.key++;
                            break;
                    }
                    CHECK(!wt_resting(&ctx, i));
                    *p = fresh;
                }
                p->latest.point[1] += 350;
            }
            audience_reads = 0;
            wt_tick(&ctx);
            CHECK(t->pace.priority && audience_reads == 8 && !tempo_calls);
        }
    puts("Audience: both roles, either knockout, 8 parked + 8 moving, 8 inspections, action wake "
         "and 36 continuity controls.");
}

static void tempo_test(void) {
    unsigned admitted = 0, rejected = 0;
    for (unsigned host = 0; host < 2; host++)
        for (unsigned remote = 0; remote < 2; remote++) {
            for (int period = 0; period <= 30; period += 5) {
                w_path.cadence = NULL;
                tempo_start(host, remote);
                unsigned i = ws.active[0];
                i32(NPC + 0x188, period);
                wt_tick(&ctx);
                CHECK(ws.rates[remote].observed == 1 && !ws.rates[!remote].observed);
                CHECK(tempo_calls == (period > 0) && ws.rates[remote].confirmed == tempo_calls);
                CHECK(w_track(i)->distance <= 20. * 20.
                      && w_track(i)->pace.priority == (host == remote));
                CHECK(integer(NPC + 0x188) == period && integer(NPC + 0x18c) == -2);
                /* Stock clears its demand. Test the NEXT observed period;
                   confirming the input field is not a full-rate readback. */
                i32(NPC + 0x188, 0);
                i32(NPC + 0x190, -2);
                ctx.now += 17;
                wt_tick(&ctx);
                CHECK(tempo_calls == 2u * (period > 0) && ws.rates[remote].full == (period > 0));
                int32_t x = game.xyz1000[0];
                game.xyz1000[0] = ctx.peer_xyz[0];
                ctx.peer_xyz[0] = x;
                i32(NPC + 0x190, -2);
                ctx.now += 17;
                wt_tick(&ctx);
                CHECK(tempo_calls == 3u * (period > 0) && ws.rates[!remote].observed == 1);
                CHECK(w_track(i)->pace.priority == (host != remote));
                game.xyz1000[0] = ctx.peer_xyz[0] = 2000000;
                i32(NPC + 0x190, -2);
                ctx.now += 17;
                wt_tick(&ctx);
                CHECK(tempo_calls == 3u * (period > 0) && w_track(i)->distance > 1500. * 1500.);
                admitted++;
            }
            for (unsigned invalid = 0; invalid < 17; invalid++) {
                w_path.cadence = NULL;
                tempo_start(host, remote);
                i32(NPC + 0x188, 5);
                WTrack *t = w_track(ws.active[0]);
                switch (invalid) {
                    case 0:
                        u8(NPC + 0x364, 1);
                        break;
                    case 1:
                        i32(NPC + 0x188, -1);
                        break;
                    case 2:
                        i32(NPC + 0x18c, -1);
                        break;
                    case 3:
                        i32(NPC + 0x190, -1);
                        break;
                    case 4:
                        u8(SEAT + 10, 2);
                        break;
                    case 5:
                        u64(NPC + 8, HA + 2);
                        break;
                    case 6:
                        u8(SEAT + 8, 3);
                        break;
                    case 7:
                        t->inert = true;
                        break;
                    case 8:
                        t->terminal = true;
                        break;
                    case 9:
                        i32(DATA + 0x278, 0);
                        break;
                    case 10:
                        ctx.peer_down = ctx.down = true;
                        break;
                    case 11:
                        allied = true;
                        break;
                    case 12:
                        t->pace.at = 0;
                        break;
                    case 13:
                        ctx.engine = false;
                        break;
                    case 14:
                        t->ref.actor = PARTNER;
                        break;
                    case 15:
                        i32(NPC + 0x190, 0);
                        break;
                    case 16:
                        u64(BODY + 8, PILOT);
                        break;
                }
                wt_tick(&ctx);
                CHECK(!tempo_calls);
                allied = false;
                rejected++;
            }
        }
    audience_test();
    w_path.cadence = NULL;
    printf("Distance policy: %u near/far swaps, %u fixed, paused, already requested, replaced and "
           "noncombat vetoes; smooth long range unchanged.\n",
           admitted, rejected);
}
