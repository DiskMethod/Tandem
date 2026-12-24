static void settlement_cases(void) {
    ODPath trace = {0};
    WLive sample = {.q = {0, 0, 0, 1}};
    od_path(&trace, &sample, 100);
    sample.q[3] = -1;
    od_path(&trace, &sample, 116);
    CHECK(trace.turn == 0.);
    sample.q[3] = 0;
    sample.q[1] = 1;
    sample.pos[1] = 5.f;
    od_path(&trace, &sample, 132);
    CHECK(trace.turn > 3.14 && trace.turn < 3.15 && trace.distance == 5000.
          && trace.vertical == 5000. && trace.peak == 5000 && trace.samples == 2);
    sample.pos[1] = 100.f;
    od_path(&trace, &sample, 1200);
    CHECK(trace.samples == 2 && trace.peak == 5000);
    const float start[4] = {10, 0, 0, 1};
    const float converging[4] = {22, 0, 0, 1};
    OURequest q = {.frame = {.kind = OU_WALK, .point = {77000, 0, 0}, .serial = 8},
                   .reference = {77000, 0, 0},
                   .life = 11,
                   .placement = 4,
                   .interval = 3,
                   .area = 8,
                   .stamp = 100};
    OUReceipt r = {.ready = true,
                   .native_turn = true,
                   .before = {10, 0, 0},
                   .after = {23, 0, 0},
                   .goal = {77000, 0, 0},
                   .ticket = 1,
                   .life = 11,
                   .placement = 4,
                   .interval = 3,
                   .area = 8,
                   .at = 84,
                   .serial = 7};
    CHECK(ou_reversed(&q, &r, start));
    CHECK(!ou_reversed(&q, &r, converging));
    for (unsigned i = 0; i < 11; i++) {
        OUReceipt bad = r;
        switch (i) {
            case 0:
                bad.area++;
                break;
            case 1:
                bad.placement++;
                break;
            case 2:
                bad.interval++;
                break;
            case 3:
                bad.life++;
                break;
            case 4:
                bad.at -= 60;
                break;
            case 5:
                bad.ready = false;
                break;
            case 6:
                bad.native_turn = false;
                break;
            case 7:
                bad.serial++;
                break;
            case 8:
                bad.after[0] = 9;
                break;
            case 9:
                bad.goal[0] += 26000;
                break;
            case 10:
                bad.after[0] = 10.5f;
                break;
        }
        CHECK(!ou_reversed(&q, &bad, start));
    }
    OUSettlement s = {0};
    CHECK(!ou_settle(&s, &q, &r, start));
    for (unsigned i = 0; i < 3; i++) {
        q.frame.serial++;
        q.stamp += 16;
        r.ticket++;
        r.serial++;
        r.at += 16;
        CHECK(ou_settle(&s, &q, &r, start) == (i == 2));
        for (unsigned j = 0; j < 8; ++j)
            CHECK(ou_settle(&s, &q, &r, start) == (i == 2));
    }
    /* The re-entry path is rate-limited, not one 67 metre correction.
       No native turnover, duplicate posts or alternate consumer for yaw. */
    float actual[4] = {10, 0, 0, 1};
    unsigned frames = 0;
    while (s.since && frames < 60) {
        double gap = 77. - actual[0];
        double part = ou_catchup(q.stamp + 16, q.stamp, gap * gap);
        CHECK(part > 0. && part <= 1. && part * gap <= 4.321);
        actual[0] += (float)(gap * part);
        q.frame.serial++;
        q.stamp += 16;
        ou_settle(&s, &q, NULL, actual);
        ++frames;
    }
    CHECK(frames >= 16 && frames < 30 && !s.since && actual[0] == 77.f);
    /* Repeated reads of one successful write, different command and
       body trajectories, a new interval or a special actor: no switch. */
    for (unsigned i = 0; i < 10; i++) {
        q.frame.serial++;
        q.stamp += 16;
        r.at = q.stamp - 16;
        r.serial = q.frame.serial - 1;
        CHECK(!ou_settle(&s, &q, &r, start));
    }
    for (unsigned kind = OU_WALK; kind <= OU_SEQUENCE; ++kind) {
        q.frame.kind = kind;
        if (kind == OU_WALK)
            q.reference[0] += 19000;
        else
            q.reference[0] = 77000;
        for (unsigned i = 0; i < 8; i++) {
            r.ticket++;
            r.serial = q.frame.serial++;
            r.at = q.stamp;
            q.stamp += 16;
            CHECK(!ou_settle(&s, &q, &r, start));
        }
    }
    q.frame.kind = OU_WALK;
    s.since = q.stamp;
    q.interval++;
    CHECK(!ou_settle(&s, &q, NULL, start) && !s.since);
    CHECK(ou_catchup(2100, 100, 8100.) <= .1021);
    puts("Movement: response measured across turns, bounded body correction and stable return.");
}

/* Exercise worker -> receipt -> immutable lease -> actual body setter.
   Moving the replica back between observations emulates a local physics
   owner rejecting corrections, rather than dropped network samples. */
static void settlement_handoff(void) {
    unsigned i = ws.active[0];
    WTrack *t = w_track(i);
    int n = or_seat(od.map, i);
    CHECK(n >= 0);
    ODDock *d = od.slot + n;
    uint32_t rev = atomic_load(&w_revision);
    WLive live;
    CHECK(w_live(&ctx, &t->ref, &live));
    ODLease lease = {.index = i,
                     .ref = t->ref,
                     .remote = CMD,
                     .incarnation = t->bound_to,
                     .revision = rev,
                     .expires = w_test_time + 1500};
    atomic_store(&od.ready, true);
    od.life[n] = t->life;
    od.mission = ws.mission;
    od.read = get;
    u64(t->ref.control + 0x58, CMD);
    atomic_store(&d->actor, t->ref.actor);
    atomic_store(&d->remote, CMD);
    atomic_store(&d->engaged, 1);
    OURequest *q = &lease.course;
    q->frame.kind = OU_WALK;
    q->interval = 17;
    q->life = 92;
    q->area = 5;
    WRemote update = {.when = ctx.now, .latest = {.flags = W_ACTIVE, .rotation = {0, 32767}}};
    for (unsigned j = 0; j < 3; j++) {
        q->reference[j] = q->frame.point[j] = live.pos[j] * 1000. + (j ? 0 : 67000.);
        update.latest.point[j] = (int32_t)(q->reference[j] - ctx.center[j] * 1000.);
    }
    unsigned before = pos_calls, turns = q_calls;
    t->movement.kind = MOVE_DRIVE;
    t->last_motion = ctx.now - 16;
    for (unsigned step = 0; step < 4; ++step) {
        q->frame.serial = lease.serial = 32 + step;
        q->frame.sent = q->stamp = 2000 + 16 * step;
        lease.body_translation = od_body_translation(d, &lease, &live, &d->settlement);
        CHECK(lease.body_translation == (step == 3));
        CHECK(od_post(d, &lease) && od_owns(i, &t->ref));
        w_pose(&ctx, i, &live, &update);
        CHECK(pos_calls == before + (step == 3) && q_calls == turns);
        if (!lease.body_translation) {
            ODTravel request = {.serial = lease.serial,
                                .handle = lease.ref.handle,
                                .actor = t->ref.actor,
                                .body = t->ref.body,
                                .cmd = CMD,
                                .revision = rev,
                                .step = {13.f}};
            memcpy(request.from, live.pos, sizeof request.from);
            ou_propose(d, &lease, &request, .016f, q->stamp);
            float after[4];
            memcpy(after, live.pos, sizeof after);
            after[0] += request.supplement[0];
            ou_receipt(d, &request, live.pos, after, true);
            CHECK(d->previous.ready);
        }
    }
    WLive after;
    CHECK(w_live(&ctx, &t->ref, &after) && after.pos[0] - live.pos[0] > 4.f
          && after.pos[0] - live.pos[0] < 4.4f);
    atomic_store(&d->moving, false);
    atomic_store(&d->taken, lease.serial);
    od_record_step(d, &lease, .016f);
    CHECK(!atomic_load(&d->moving));
    atomic_store(&d->serial, 0);
    atomic_store(&od.ready, false);
}
