/* A handoff is only valid on an existing life. Advice cannot touch a
   game object, install a lease, or act as an acknowledgement of AP. */
static void playback_wire(void) {
    tempo_start(true, true);
    unsigned i = ws.active[0];
    WTrack *s = w_track(i);
    const uint32_t life = s->life;
    WNeeds good = {.header = {.source = ctx.peer_epoch,
                              .destination = ctx.epoch,
                              .scene = ctx.peer_scene,
                              .serial = 10,
                              .version = W_VERSION,
                              .count = 1},
                   .row = {{.key = w_slots[i],
                            .life = life,
                            .interest = WP_VIEW | WP_CENTER | WP_SHOT | WP_THREAT | WP_LOCK,
                            .frame = 24,
                            .reserve = 65,
                            .shortage = 21}}};
    size_t n = sizeof(WHeader) + sizeof(WNeed);
    unsigned before = count;
    ctx.engine = false;
    ctx.read = wm_no_read;
    uint64_t at = s->authority;
    uint32_t hp_before = s->applied_hp;
    uint8_t raw[1 + sizeof good];
    memcpy(raw + 1, &good, n);
    for (unsigned j = 0; j < n; j++)
        CHECK(!world_receive(&ctx, W_NEED, raw + 1, j));
    CHECK(!world_receive(&ctx, W_NEED, raw + 1, n + 1));
    CHECK(!world_receive(&ctx, W_NEED, NULL, n));
    CHECK(!world_receive(&ctx, W_NEED + 1, raw + 1, n));
    for (unsigned j = 0; j < 23; j++) {
        WNeeds p = good;
        switch (j) {
            case 0:
                ++p.header.source;
                break;
            case 1:
                ++p.header.destination;
                break;
            case 2:
                ++p.header.version;
                break;
            case 3:
                ++p.header.scene;
                break;
            case 4:
                p.header.serial = 0;
                break;
            case 5:
                p.header.unused = 1;
                break;
            case 6:
                p.header.count = 0;
                break;
            case 7:
                p.header.count = WP_SLOTS + 1;
                break;
            case 8:
                p.row->key = 0;
                break;
            case 9:
                p.row->life = 0;
                break;
            case 10:
                p.row->interest = 128;
                break;
            case 11:
                p.row->interest = WP_RAY;
                break;
            case 12:
                p.row->interest = WP_CENTER;
                break;
            case 13:
                p.row->interest = WP_LIMITED;
                p.row->shortage = 0;
                break;
            case 14:
                p.row->shortage = 64;
                break;
            case 15:
                p.row->frame = 5;
                break;
            case 16:
                p.row->frame = 47;
                break;
            case 17:
                p.row->reserve = 33;
                break;
            case 18:
                p.row->reserve = 87;
                break;
            case 19:
                p.header.count = 2;
                p.row[1] = p.row[0];
                break;
            case 20:
                p.header.count = 2;
                p.row[1] = p.row[0];
                p.row[1].frame++;
                break;
            case 21:
                p.header.count = 2;
                p.row[1] = p.row[0];
                p.row[1].interest |= WP_LIMITED;
                break;
            default:
                p.header.count = 2;
                p.row[1] = p.row[0];
                p.row[1].life = 0;
                break;
        }
        CHECK(!world_receive(&ctx, W_NEED, &p, n + (p.header.count == 2 ? sizeof(WNeed) : 0)));
        CHECK(!ws.audience.advised && !ws.audience.serial && !s->play.advice.serial);
    }
    WNeeds pair = good;
    pair.header.count = 2;
    pair.row[1] = pair.row[0];
    unsigned distant = 0;
    while (distant < W_MAX
           && (distant == i || !w_slots[distant] || w_driven[distant] || w_proxy(distant)
               || w_track(distant)->life))
        ++distant;
    CHECK(distant < W_MAX);
    pair.row[1].key = w_slots[distant];
    CHECK(!world_receive(&ctx, W_NEED, &pair, n + sizeof(WNeed))); /* two selected locks */
    CHECK(!ws.audience.serial);
    pair.row[1].interest = WP_VIEW;
    pair.header.serial--;
    CHECK(world_receive(&ctx, W_NEED, &pair, n + sizeof(WNeed)));
    CHECK(s->play.advice.serial == 9 && !w_track(distant)->play.advice.serial);
    CHECK(world_receive(&ctx, W_NEED, raw + 1, n));
    CHECK(ws.audience.advised == ctx.now && s->play.advice.serial == 10 && !ws.audience.limited);
    CHECK(!wp_interest(&ctx, i, 0)); /* the send alone isn't evidence of movement */
    s->pace.displaced = ctx.now;
    CHECK(wp_interest(&ctx, i, 0) == good.row->interest && s->play.slack == 21);
    CHECK(!wp_interest(&ctx, i, 1501. * 1501.));
    s->life++;
    CHECK(!wp_interest(&ctx, i, 0));
    s->life--;
    ctx.now += WP_LEASE + 1;
    CHECK(world_receive(&ctx, W_NEED, &good, n) && !wp_interest(&ctx, i, 0));
    good.header.serial--;
    CHECK(world_receive(&ctx, W_NEED, &good, n) && !wp_interest(&ctx, i, 0));
    good.header.serial = 11;
    CHECK(world_receive_aged(&ctx, W_NEED, &good, n, WP_LEASE + 1, 0));
    CHECK(!ws.audience.advised);
    good.header.serial++;
    good.row->life++;
    CHECK(world_receive(&ctx, W_NEED, &good, n) && !ws.audience.advised);
    good.header.serial++;
    good.row->life--;
    good.row->interest |= WP_LIMITED;
    CHECK(world_receive_aged(&ctx, W_NEED, &good, n, 80, 0));
    CHECK(ws.audience.advised == ctx.now - 80 && ws.audience.limited);
    CHECK(at == s->authority && s->applied_hp == hp_before && before == count && s->life == life);
    /* Local cost and remote pressure only cap optional service. */
    WAudience *u = &ws.audience;
    u->count = 16;
    u->step = 17;
    u->room = 2;
    CHECK(wp_extra(u) == 4 && wp_additional(u) == 8 && !wp_allowance(&ctx, 10));
    u->limited = false;
    CHECK(wp_allowance(&ctx, 10) == 4);
    u->frame = 42;
    CHECK(wp_allowance(&ctx, 10) == 2);
    ctx.cost = (PlayCost){.mean_us = 250, .last_us = 290, .queued = 25};
    wp_begin(&ctx);
    CHECK(!u->room);
    ctx.cost.queued = 0;
    ctx.now += 20;
    wp_begin(&ctx);
    CHECK(!u->room);
    for (unsigned j = 0; j < 10; j++) {
        ctx.now += 20;
        wp_begin(&ctx);
    }
    CHECK(u->room == 2);
    ctx.cost.last_us = 2600;
    wp_begin(&ctx);
    CHECK(!u->room);
    ws.units = W_BURST + 1;
    s->anchor = s->sampled = 10000;
    CHECK(!wp_anchor(s, 10080) && !wp_anchor(s, 10199) && wp_anchor(s, 10200));
    s->anchor = 9200;
    CHECK(!wp_anchor(s, 10080) && wp_anchor(s, 10081));
    s->phase = W_DEFEAT;
    CHECK(!wp_anchor(s, 10800));
    s->phase = W_ACTIVE;
    ws.units = 1;
    CHECK(!wp_anchor(s, 10800));
    ws.units = W_BURST + 1;
    s->play.serviced = 10300;
    s->anchor = 10000;
    s->sampled = 10290;
    CHECK(!wp_departed(s, 10370) && wp_departed(s, 10371) && wp_anchor(s, 10371));
    s->play.level = 1;
    CHECK(!wp_departed(s, 10371));
    s->play.level = 0;
    CHECK(!wp_departed(s, 10701));
    s->anchor = 10300;
    CHECK(!wp_departed(s, 10680));
    ws.units = 1;
    ctx.read = get;
    ctx.engine = true;
}

static void playback_view(void) {
    tempo_start(false, false);
    unsigned i = ws.active[0];
    WTrack *s = w_track(i);
    WRemote *r = w_remote(i);
    uint64_t key = w_slots[i] ^ ((uint64_t)s->bound_to << 32);
    WNeeds invalid = {
        .header = {.source = ctx.peer_epoch,
                   .destination = ctx.epoch,
                   .scene = ctx.peer_scene,
                   .version = W_VERSION,
                   .count = 1,
                   .serial = 42},
        .row = {{.key = w_slots[i], .life = 12, .interest = WP_SHOT, .reserve = 55, .frame = 15}}};
    CHECK(!world_receive(&ctx, W_NEED, &invalid, sizeof(WHeader) + sizeof(WNeed)));
    world_release_target(&ctx, opener);
    world_release_target(&ctx, key ^ (1ULL << 32));
    CHECK(!s->play.fired);
    world_release_target(&ctx, key);
    CHECK(s->play.fired == ctx.now && s->play.focused == 12);
    ctx.view = (PlayView){.at = ctx.now,
                          .row = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {30, 4, 0}},
                          .half_width = 1,
                          .half_height = .5f,
                          .near_z = 1};
    ctx.look = (PlayLook){.epoch = ctx.epoch, .at = ctx.now, .point = {30, 4, 100}};
    CHECK(wp_cone(&ctx, (float[]){30, 4, 100, 1}) == (WP_VIEW | WP_CENTER | WP_RAY));
    CHECK(wp_cone(&ctx, (float[]){30, 4, 44, 1}) == (WP_VIEW | WP_CENTER | WP_RAY));
    CHECK(wp_cone(&ctx, (float[]){35, 4, 44, 1}) == (WP_VIEW | WP_CENTER));
    CHECK(wp_cone(&ctx, (float[]){30, 4, 134, 1}) == (WP_VIEW | WP_CENTER));
    CHECK(wp_cone(&ctx, (float[]){122, 4, 100, 1}) == WP_VIEW);
    CHECK(!wp_cone(&ctx, (float[]){30, 55, 100, 1}));
    CHECK(!wp_cone(&ctx, (float[]){30, 4, -80, 1}) && !wp_cone(&ctx, (float[]){30, 4, NAN, 1}));
    ctx.down = true;
    CHECK(wp_cone(&ctx, (float[]){30, 4, 100, 1}) == (WP_VIEW | WP_CENTER));
    ctx.down = false;
    ctx.view.at--;
    CHECK(!wp_cone(&ctx, (float[]){30, 4, 100, 1}));
    ctx.view.at++;
    ctx.look.epoch++;
    CHECK(wp_cone(&ctx, (float[]){30, 4, 100, 1}) == (WP_VIEW | WP_CENTER));
    ctx.look.epoch--;
    memcpy(s->pace.position, (float[]){30, 4, 100, 1}, 16);
    CHECK((wp_interest(&ctx, i, 1) & WP_SHOT));
    ctx.now += WP_HOT + 1;
    CHECK(!(wp_interest(&ctx, i, 1) & WP_SHOT));
    ctx.now -= WP_HOT + 1;
    WPQueue line = {0};
    for (unsigned j = 36; j; j--)
        wp_choose(&line, j, (double)j);
    CHECK(line.size == WP_QUEUE && line.total == 36 && line.item[0].key == 1
          && line.item[WP_QUEUE - 1].key == WP_QUEUE);
    CHECK(wp_visible_run(640. * 640., 0, false));
    CHECK(wp_visible_run(740. * 740., 0, true) && !wp_visible_run(740. * 740., 0, false));
    CHECK(!wp_visible_run(760. * 760., 0, true) && wp_visible_run(760. * 760., WP_VIEW, true));
    CHECK(!wp_visible_run(1600. * 1600., WP_VIEW, true));
    s->play.life = s->bound_to;
    s->play.moved = ctx.now;
    r->glide.count = 1;
    s->play.interest = (uint8_t)wp_interest(&ctx, i, 0);
    CHECK(s->play.slack == WP_STARVE);
    wp_begin(&ctx);
    wp_admit(&ctx, i, 0);
    ws.step_count = 3;
    ws.step_q8 = 42 * 256;
    unsigned before = count;
    ctx.cost.queued = 25;
    wp_feedback(&ctx);
    CHECK(count == before);
    ctx.cost.queued = 0;
    wp_feedback(&ctx);
    CHECK(count == before + 1 && kind[before] == W_NEED);
    WNeeds need = {0};
    CHECK(length[before] == sizeof(WHeader) + sizeof(WNeed));
    memcpy(&need, emitted + before, length[before]);
    CHECK(need.row->key == opener && need.row->life == 12 && need.row->frame == 42
          && need.row->shortage == WP_STARVE && (need.row->interest & WP_SHOT));
    ctx.now += WP_PERIOD - 1;
    wp_feedback(&ctx);
    CHECK(count == before + 1);
    ctx.now++;
    wp_feedback(&ctx);
    CHECK(count == before + 2);
    ctx.now += WP_PERIOD;
    ctx.synced = false;
    wp_feedback(&ctx);
    CHECK(count == before + 2);
    ctx.synced = true;
    r->latest.lifetime++;
    wp_feedback(&ctx);
    CHECK(count == before + 2);
    ctx.now += WP_PERIOD;
    r->latest.lifetime--;
    s->terminal = true;
    wp_feedback(&ctx);
    CHECK(count == before + 2);
}

static void playback_quiet(void) {
    WGlide g = {.eased_at = 100, .delay = 86, .prior_q8 = 46 * 256};
    /* Delay growth at 120 Hz cannot rewind the playout clock. */
    double last = 0;
    for (unsigned j = 100; j < 500; j++) {
        double p = j - wg_delay_q8(&g, j) / 256.;
        CHECK(p > last && (j == 100 || p - last <= 1.001));
        last = p;
    }
    CHECK(wg_effective(&g, 500) == 86);
    g.delay = 34;
    g.prior_q8 = 86 * 256;
    for (unsigned j = 101; j < 550; j++)
        CHECK(wg_delay_q8(&g, j - 1) >= wg_delay_q8(&g, j)
              && wg_delay_q8(&g, j - 1) - wg_delay_q8(&g, j) <= 48);
}

static void playback_brake(void) {
    for (unsigned h = 0; h < 2; h++) {
        tempo_start(h, h);
        const unsigned i = ws.active[0];
        WTrack *s = w_track(i);
        const uint64_t start = 3500;
        ctx.now = w_test_time = start;
        s->pace.displaced = s->play.moved = 0;
        CHECK(!wp_trackable(&ctx, i));
        if (h)
            s->pace.displaced = start;
        else
            s->play.moved = start;
        CHECK(wp_trackable(&ctx, i));
        /* No new receipt, selection or movement evidence is manufactured
           by retaining the rank. In particular, this does not renew AP. */
        uint64_t auth = s->authority;
        uint32_t observed = s->last_frame;
        ctx.now += W_AUTH_MS;
        wp_begin(&ctx);
        wp_admit(&ctx, i, 0);
        CHECK(s->play.level == 1);
        ctx.now++;
        wp_begin(&ctx);
        wp_admit(&ctx, i, 0);
        CHECK(s->play.level == 3);
        ctx.now = start + WP_COOL;
        CHECK(wp_trackable(&ctx, i) && !w_recent(ctx.now, auth, W_AUTH_MS));
        ++ctx.now;
        CHECK(!wp_trackable(&ctx, i) && s->authority == auth && s->last_frame == observed);
    }
}

static void playback_overlap(const WDGoal *g) {
    WDCell *b = steer_bucket(CMD), *actor = NULL;
    unsigned before = atomic_load(&steering.lost_motor);
    for (unsigned j = 0; j < WD_WAYS; j++)
        if (atomic_load(&b[j].key) == CMD)
            actor = b + j;
    CHECK(actor && g->ref.command == CMD);
    WDCell *other = actor == b ? b + 1 : b;
    CHECK(steer_take(other));
    WDGoal copy;
    CHECK(steer_get(CMD, &copy) && copy.issued == g->issued);
    CHECK(steer_slot(CMD, g->issued) == actor);
    /* The same motor still yields the stock path on contention.
       The publisher may not fork a second copy even in a free way. */
    CHECK(!steer_read(CMD, &copy, true) && !steer_slot(CMD, g->issued));
    CHECK(atomic_load(&steering.lost_motor) == before + 1);
    steer_release(actor);
    CHECK(steer_get(CMD, &copy) && !copy.sampled);
    steer_release(other);
}

static void playback_selection(void) {
    tempo_start(false, false);
    const uintptr_t fcs = START + 0x90000, candidate = fcs + 0x4000, point = fcs + 0x5000;
    u8(fcs + 0x3180, 1);
    u64(fcs + 0x3030, candidate);
    u64(candidate + 0xa0, point);
    u8(point + 0x75, 1);
    u64(point + 0x80, HA);
    const unsigned i = ws.active[0];
    WTrack *s = w_track(i);
    WAudience *u = &ws.audience;
    ctx.view.at = ctx.now;
    u->room = 2;
    wp_selection(&ctx);
    CHECK(u->selected == i + 1 && (wp_interest(&ctx, i, 1) & WP_LOCK));
    CHECK(wp_interest(&ctx, i, 700. * 700.) & WP_LOCK);
    CHECK(!(wp_interest(&ctx, i, 1501. * 1501.) & WP_LOCK));
    CHECK(wp_preference(WP_LOCK) > wp_preference(WP_VIEW | WP_CENTER | WP_RAY));
    for (unsigned mode = 0; mode < 10; mode++) {
        switch (mode) {
            case 0:
                ctx.down = true;
                break;
            case 1:
                ctx.view.at--;
                break;
            case 2:
                ctx.host = true;
                break;
            case 3:
                ctx.engine = false;
                break;
            case 4:
                u->room = 0;
                break;
            case 5:
                u64(point + 0x80, H1);
                break;
            case 6:
                s->bound_to++;
                break;
            case 7:
                s->inert = true;
                break;
            case 8:
                missing = point + 0x80;
                break;
            default:
                u8(point + 0x75, 0);
                break;
        }
        wp_selection(&ctx);
        CHECK(!u->selected);
        ctx.down = false;
        ctx.view.at = ctx.now;
        ctx.host = false;
        ctx.engine = true;
        u->room = 2;
        u64(point + 0x80, HA);
        s->bound_to = 12;
        s->inert = false;
        missing = 0;
        u8(point + 0x75, 1);
        wp_selection(&ctx);
        CHECK(u->selected == i + 1);
    }
    /* A pressure turn still budgets only the standard visits; keeping
       a second-line deadline is not itself another read. */
    u->room = 0;
    u->count = 0;
    wp_admit(&ctx, i, 11);
    CHECK(s->play.level == 3 && u->count == 1 && !wp_extra(u) && !wp_additional(u));
    s->play.level = 0;
    u->count = WP_SLOTS;
    wp_admit(&ctx, i, 16);
    CHECK(!s->play.level);
    u->room = 1;
    wp_admit(&ctx, i, 19);
    CHECK(!s->play.level);
    u->room = 2;
    wp_admit(&ctx, i, 23);
    CHECK(s->play.level == 3 && u->count == WP_SLOTS);
    /* A distant line-of-sight candidate can be observed for F9, but
       may not expand the native rate-control radius. */
    s->pace.position[0] = 32;
    s->pace.position[1] = 4;
    s->pace.position[2] = 820;
    s->pace.at = s->authority = s->verified = s->play.moved = ctx.now;
    ctx.view = (PlayView){.at = ctx.now,
                          .row = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {30, 4, 0}},
                          .half_width = 1,
                          .half_height = .5f,
                          .near_z = 1};
    ctx.cost = (PlayCost){.mean_us = 100, .last_us = 116};
    u->throttle = u->turn = 0;
    memset(ws.rates, 0, sizeof ws.rates);
    wt_tick(&ctx);
    CHECK(s->pace.meter && (s->play.interest & WP_LOCK) && s->play.level == 3);
    CHECK(!ws.rates[0].observed && !ws.rates[1].observed && !tempo_calls);
    s->pace.position[2] = 1530;
    wt_tick(&ctx);
    CHECK(!s->pace.meter && !s->play.level);
}

static void playback_phase(WPacket pkt, unsigned mode) {
    count = 0;
    initialize(false);
    ws.step_count = 3;
    ws.step_q8 = 42 * 256;
    unsigned i = ws.active[0];
    for (unsigned n = 0; n <= 8; n++) {
        drive_push(&pkt, 142 + 42 * n, 42 * n, 0);
        if (!n || n == 8)
            continue;
        w_test_time += 31;
        _Alignas(16) float a[4], b[4];
        CHECK(DRIVE_CHECK() > 0 && DRIVE_UNIT(a) == a && DRIVE_LENGTH(b) == b && !memcmp(a, b, 16)
              && DRIVE_SPEED() > 0);
        f32(BODY + 0x60, a[0]);
    }
    WDGoal g;
    CHECK(steer_get(CMD, &g) && g.first_end == g.issued + 64 && g.expires == g.issued + 92);
    playback_overlap(&g);
    _Alignas(16) float a[4], b[4];
    w_test_time = g.issued + 31;
    if (mode != 1) {
        CHECK(DRIVE_CHECK() > 0 && DRIVE_UNIT(a) == a && DRIVE_LENGTH(b) == b);
        if (mode != 2)
            CHECK(DRIVE_SPEED() > 0);
    }
    if (mode == 3)
        atomic_store(&steering.completed[i], g.issued - 1);
    if (mode == 4)
        steer_retire(i);
    if (mode == 5 || mode == 6 || mode == 7) {
        ctx.now = w_test_time = g.issued + 49;
        pkt.header.serial++;
        pkt.row->point[0] += 2520;
        if (mode == 6)
            pkt.row->health--;
        if (mode == 7)
            pkt.row->point[0] += 200000;
        CHECK(world_receive_aged(&ctx, W_MOTION, &pkt, sizeof(WHeader) + sizeof(WFrame) + 1, 0,
                                 1120));
        CHECK(w_track(i)->authority == g.present); /* still needs a real game visit */
    }
    if (mode >= 8) {
        /* Identical 42 ms engine turns, variable ordering of the
           consumers. One observed turn, not a short or long stride. */
        atomic_store(&steering.turn, g.present + (mode == 10 ? 80 : 42));
    }
    w_test_time = g.issued + (mode == 8 ? 46 : mode == 9 ? 83 : 73);
    float v = DRIVE_CHECK();
    if (mode == 0 || mode == 5 || mode >= 8) {
        CHECK(v > 0 && DRIVE_UNIT(a) == a && DRIVE_LENGTH(b) == b && !memcmp(a, b, 16));
        CHECK(DRIVE_SPEED() > 0 && atomic_load(&steering.completed[i]) == g.issued);
        if (mode == 5)
            CHECK(drive_step.goal.measured > 0);
        if (mode == 8 || mode == 9)
            CHECK(drive_step.goal.aligned && drive_step.goal.advance == 42);
        if (mode == 10)
            CHECK(!drive_step.goal.aligned);
    } else
        CHECK(!v);
    w_test_time = g.expires;
    CHECK(!DRIVE_CHECK());
    CHECK(hp() == 90);
}

static void playback_residuals(void) {
    Campaign c = {.now = 1000};
    WTrack t = {.guide_seen = 966,
                .last_motion = 984,
                .play = {.rolling = true, .had_gap = true, .moved = 975}};
    WRemote r = {.when = 993,
                 .glide = {.count = 3,
                           .point = {{.point = {1000}, .source = 110},
                                     {.point = {1500}, .source = 127, .quiet_edge = true},
                                     {.point = {2020}, .source = 144, .quiet_edge = true}}}};
    CHECK(steer_assist(&c, &t, &r, 2.7 * 2.7) == 25.f);
    CHECK(!steer_assist(&c, &t, &r, NAN) && !steer_assist(&c, &t, &r, .25 * .25)
          && !steer_assist(&c, &t, &r, 3.51 * 3.51));
    for (unsigned mode = 0; mode < 15; mode++) {
        WTrack local = t;
        WRemote q = r;
        switch (mode) {
            case 0:
                local.play.had_gap = false;
                break;
            case 1:
                local.play.rolling = false;
                break;
            case 2:
                local.play.pressure = 970;
                break;
            case 3:
                local.play.moved = 812;
                break;
            case 4:
                local.guide_seen = 0;
                break;
            case 5:
                local.last_motion = 949;
                break;
            case 6:
                local.inert = true;
                break;
            case 7:
                q.held = true;
                break;
            case 8:
                q.when = 943;
                break;
            case 9:
                q.glide.count = 2;
                break;
            case 10:
                q.glide.point[1].quiet_edge = false;
                break;
            case 11:
                q.glide.point[2].point[0] = 1500;
                break;
            case 12:
                q.glide.point[2].point[0] = 1000;
                break;
            case 13:
                q.glide.point[2].point[1] = 2000;
                break;
            default:
                local.reaction.waiting = true;
                break;
        }
        CHECK(!steer_assist(&c, &local, &q, 2.7 * 2.7));
    }
    CHECK(!steer_relief(&c, &t, 0) && steer_relief(&c, &t, 20));
    for (unsigned j = 1; j <= 240; j++) {
        c.now++;
        CHECK(!steer_relief(&c, &t, 25));
    }
    c.now++;
    CHECK(steer_relief(&c, &t, 25));
}

static void playback_test(WPacket pkt) {
    playback_wire();
    playback_view();
    playback_quiet();
    playback_brake();
    playback_selection();
    for (unsigned mode = 0; mode < 11; mode++)
        playback_phase(pkt, mode);
    playback_residuals();
    puts("Playback: typed viewer feedback, costs, cone, selected target, clock slew, 11 consumer "
         "phases, no AP extensions.");
}
