/* Exercise the shipment's two story endpoints. No addresses, saved games
   or recorded player positions are required. Capture the requested reload
   separately from what each local copy of AC6 actually loaded. */
static void forget_slot(Fixture *f) {
    put64(f->flow, 0xe90, 0);
    put32(f->flow, 0xea0, UINT32_MAX);
    put32(f->flow, 0xea4, 0);
    put32(f->flow, 0xeb0, UINT32_MAX);
}

static void delayed_ko_test(void) {
    for (unsigned k = 0; k < 2; k++) {
        /* The survivor had already reached this marker. The other pilot
           doesn't learn of it until after getting knocked out. */
        flight(2010);
        rigs[!k].drops = 6;
        set_checkpoint(&rigs[!k], 910);
        spin(3);
        rigs[k].c.down = true;
        spin(2);
        set_checkpoint(&rigs[k], 910);
        spin(10);
        select_rig(k);
        assert(!story_recovery(&active->c));
        assert(story.me.knockout && story.peer.witness == story.me.knockout);
        assert(story.peer.cp_history & checkpoint_bit(2010, 910));
        StoryFrame bad = story.peer;
        bad.cp_history |= 1u << 6;
        assert(!frame_valid(&bad));
        bad = story.peer;
        bad.down = 1;
        assert(!frame_valid(&bad));
        bad.knockout = 1;
        assert(!frame_valid(&bad));
        bad = story.me;
        bad.knockout = 0;
        assert(!frame_valid(&bad));
        /* A later checkpoint is still eligible after a brief pose gap. */
        rigs[!k].drops = 4;
        spin(4);
        set_checkpoint(&rigs[!k], 911);
        spin(3);
        set_checkpoint(&rigs[k], 911);
        spin(4);
        select_rig(k);
        assert(story_recovery(&active->c) == 911);

        /* No "alive" heartbeat between the first rescue and a second
           KO survives the network. While the downed pilot's report is
           delayed the survivor has already reached a second CP. */
        flight(3043);
        rigs[k].c.down = true;
        spin(4);
        for (unsigned i = 0; i < 2; i++)
            set_checkpoint(&rigs[i], 699);
        spin(6);
        select_rig(k);
        assert(story_recovery(&active->c) == 699);
        uint16_t first = story.peer.witness;
        rigs[k].drops = 2;
        rigs[!k].drops = 4;
        rigs[k].c.down = false;
        set_checkpoint(&rigs[!k], 697);
        spin(1);
        rigs[k].c.down = true;
        spin(2);
        set_checkpoint(&rigs[k], 697);
        spin(10);
        select_rig(k);
        assert(!story_recovery(&active->c) && story.peer.witness != first
               && story.me.knockout == story.peer.witness
               && (story.peer.cp_history & checkpoint_bit(3043, 697)));
        for (unsigned i = 0; i < 2; i++)
            set_checkpoint(&rigs[i], 696);
        spin(5);
        select_rig(k);
        assert(story_recovery(&active->c) == 696);
        story.peer.witness = first;
        assert(!story_recovery(&active->c));

        /* CP_EMPTY during retirement of a known marker is not the same
           thing as no marker ever having existed in this attempt. */
        flight(2010);
        set_checkpoint(&rigs[k], 911);
        spin(4);
        for (unsigned i = 0; i < 2; i++) {
            forget_slot(&rigs[i]);
            rigs[i].c.down = true;
        }
        spin(85);
        for (unsigned i = 0; i < 2; i++)
            assert(!rigs[i].retries && rigs[i].defeats == 1);
        cycle(k ? 0 : CAMPAIGN_RESTART, k ? CAMPAIGN_RESTART : 0);
        spin(6);
        assert(!rigs[0].retries && !rigs[1].retries);
        cycle(k ? CAMPAIGN_CONFIRM : 0, k ? 0 : CAMPAIGN_CONFIRM);
        spin(8);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].retries == 1 && !rigs[i].cp_retries);

        /* A CP change after the team falls never creates a new vote. */
        flight(2010);
        for (unsigned i = 0; i < 2; i++) {
            set_checkpoint(&rigs[i], 910);
            rigs[i].c.down = true;
        }
        spin(23);
        set_checkpoint(&rigs[k], 911);
        spin(3);
        set_checkpoint(&rigs[!k], 911);
        spin(14);
        assert(!rigs[0].retries && !rigs[1].retries);
        spin(20);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].defeats == 1 && !rigs[i].retries);
        cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
        spin(10);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].cp_retries == 1 && rigs[i].cache.me.marker == 911);
    }
    puts("KO receipts: late old checkpoint blocked, next accepted, disappeared marker requires "
         "consent, no retry on CP change");
}

static void spectator_witness_test(void) {
    for (unsigned i = 0; i < 2; i++) {
        flight(7920);
        rigs[i].c.down = true;
        spin(9);
        select_rig(i);
        Campaign *c = &active->c;
        c->scene = c->peer_scene = 0x0a000000;
        c->synced = false;
        assert(story_watch_live(c) && !story_tag_live(c) && !story_spectator_witness(c));
#define WATCH_EXIT(what)              \
    do {                              \
        select_rig(i);                \
        c = &active->c;               \
        what;                         \
        assert(!story_watch_live(c)); \
    } while (0)
        WATCH_EXIT(c->down = false);
        c->down = true;
        WATCH_EXIT(c->peer_down = true);
        c->peer_down = false;
        WATCH_EXIT(c->scene++);
        c->scene--;
        WATCH_EXIT(c->linked = false);
        c->linked = true;
        WATCH_EXIT(c->now += 451);
        c->now -= 451;
        WATCH_EXIT(story.peer.witness++);
        WATCH_EXIT(story.me.pause = 1);
        WATCH_EXIT(story.peer.pause = 1);
        WATCH_EXIT(story.me.film = 1);
        WATCH_EXIT(story.peer.film = 1);
        WATCH_EXIT(story.me.down = 0);
        WATCH_EXIT(story.peer.down = 1);
        WATCH_EXIT(story.peer.epoch++);
        WATCH_EXIT(story.departure.anchor.ticket++);
        WATCH_EXIT(story.me.outcome.stamp++);
        WATCH_EXIT(story.exit.active = true);
        WATCH_EXIT(story.me.plan.kind = PLAN_RESTART);
        WATCH_EXIT(story.peer.plan.kind = PLAN_RETRY);
#undef WATCH_EXIT
        select_rig(i);
        assert(story_watch_live(c));
    }
    puts("Follow permission: named KO on both roles, 36 stale or conflicting facts denied.");
    for (unsigned k = 0; k < 2; k++) {
        flight(2010);
        select_rig(k);
        assert(!story_spectator_witness(&active->c));
        rigs[k].c.synced = false;
        rigs[k].pose_gap = true;
        rigs[k].c.scene = 0x32000000;
        rigs[k].c.peer_scene = 0x0a000000;
        rigs[!k].c.down = true;
        spin(8);
        select_rig(k);
        Campaign *c = &active->c;
        assert(!c->peer_down && !c->guest && story_spectator_witness(c));
        ++c->peer_epoch;
        assert(!story_spectator_witness(c));
        --c->peer_epoch;
        ++story.departure.anchor.host;
        assert(!story_spectator_witness(c));
        --story.departure.anchor.host;
        ++story.departure.anchor.wing;
        assert(!story_spectator_witness(c));
        --story.departure.anchor.wing;
        story.peer.plan.kind = PLAN_RETRY;
        assert(!story_spectator_witness(c));
        story.peer.plan.kind = 0;
        c->now += 451;
        assert(!story_spectator_witness(c));
        c->now -= 451;
        c->linked = false;
        assert(!story_spectator_witness(c));
        c->linked = true;
        put32(active->movie_data, 0x150, 1);
        assert(!story_spectator_witness(c));
        put32(active->movie_data, 0x150, 0);
        assert(story_spectator_witness(c));
        rigs[k].c.down = true;
        spin(64);
        assert(!rigs[0].retries && !rigs[1].retries);
        assert(rigs[0].defeats == 1 && rigs[1].defeats == 1);
    }
    puts("spectator witness: either cell and role, exact admitted attempts only, stale, camera, "
         "link and retry vetoes");
}

static void wrong_pad_test(void) {
    for (unsigned early = 0; early < 2; early++)
        for (unsigned test = 0; test < 4; test++) {
            unsigned late = !early;
            bool checkpoint = test & 1, wrong_cell = test & 2;
            flight(2010);
            if (checkpoint) {
                for (unsigned i = 0; i < 2; i++)
                    set_checkpoint(&rigs[i], 910);
                spin(4);
                cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
            } else
                cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
            spin(7);
            assert(rigs[0].retries == 1 && rigs[1].retries == 1);
            uint32_t cell = 0x32000000;
            unseat(0);
            unseat(1);
            spin(3);
            enter(&rigs[early], 2010, 4);
            rigs[early].c.scene = cell;
            rigs[early].state.xyz1000[0] = 10000;
            spin(17);
            enter(&rigs[late], 2010, 12);
            rigs[late].c.scene = cell + wrong_cell;
            rigs[late].state.xyz1000[0] = wrong_cell ? 10000 : 1500000;
            spin(24);
            for (unsigned i = 0; i < 2; i++) {
                const StoryFrame *m = &rigs[i].cache.me;
                assert((m->duo.ticket & 255) == (checkpoint ? DUO_CHECKPOINT : DUO_RESTART));
                assert(m->duo.arrival.host == 100 && m->duo.arrival.wing == 101);
                assert(!admitted(i) && rigs[i].controls.waiting);
                assert(rigs[i].cache.departure.mismatch == (wrong_cell ? 2 : 3));
                StoryFrame invalid = *m;
                invalid.duo.arrival.ticket ^= 1u << 8;
                assert(!frame_valid(&invalid));
                invalid = *m;
                invalid.duo.arrival = (DuoArrival){0};
                assert(!frame_valid(&invalid));
                invalid = *m;
                invalid.duo.arrival.cell = 0;
                invalid.duo.state = DUO_READY;
                assert(!frame_valid(&invalid));
                invalid = *m;
                invalid.epoch = 100 + i;
                assert(!frame_valid(&invalid));
            }
            rigs[late].state.xyz1000[0] = 10000;
            rigs[late].c.scene = cell;
            spin(7);
            assert(!admitted(0) && !admitted(1)); /* moving is not a reload */
            local_retry(late, 18, cell, 10150);
            spin(10);
            for (unsigned i = 0; i < 2; i++)
                assert(admitted(i) && !rigs[i].controls.waiting
                       && (rigs[i].cache.me.duo.ticket & 255) == DUO_NATIVE
                       && rigs[i].retries == 1);
        }
    puts("voted retry: 8 mismatched CP/full loads refused, stale generation and forged arrival "
         "refused, one genuine retry repairs pair");
}

static void interrupted_sample_test(void) {
    for (unsigned k = 0; k < 2; k++)
        for (unsigned vote = 0; vote < 2; vote++)
            for (unsigned mismatch = 0; mismatch < 2; mismatch++) {
                flight(2010);
                if (vote) {
                    cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
                    spin(9);
                }
                unseat(0);
                unseat(1);
                spin(3);
                enter(&rigs[0], 2010, 11);
                enter(&rigs[1], 2010, 12);
                spin(2);
                assert(rigs[k].cache.departure.trial_at);
                /* Local film starts before the second sample. Do not stitch
                   pre/post film coordinates or match a different final pad. */
                put32(rigs[k].movie_data, 0x150, 1);
                spin(30);
                assert(!rigs[k].cache.departure.trial_at && !admitted(k));
                put32(rigs[k].movie_data, 0x150, 0);
                rigs[k].state.xyz1000[0] = mismatch ? 28000 : 5200;
                spin(2);
                assert(!admitted(k));
                spin(10);
                for (unsigned side = 0; side < 2; side++)
                    assert(admitted(side) == !mismatch);
            }
    puts("arrival: interrupted native and voted spawn samples resampled after film, differing pads "
         "remain blocked");
}

static void voted_catalog_test(void) {
    unsigned starts = 0, checkpoints = 0;
    for (unsigned row = 0; row < CONTRACTS; row++)
        for (unsigned replay = 0; replay < 2; replay++) {
            const Contract *x = &contracts[row];
            const Area *a = &areas[x->area];
            assert(a->n_marker <= CP_MARK_BITS);
            for (unsigned n = 0; n <= a->n_marker; n++) {
                unsigned early = (row + n + replay) & 1, late = !early;
                reset();
                spin(5);
                for (unsigned i = 0; i < 2; i++) {
                    enter(&rigs[i], x->id, i);
                    rigs[i].state.replay = (int8_t)replay;
                }
                spin(6);
                if (!admitted(0) || !admitted(1)) {
                    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                    spin(5);
                }
                assert(admitted(0) && admitted(1));
                for (unsigned i = 0; i < 2 && n; i++)
                    set_checkpoint(&rigs[i], markers[a->marker + n - 1].id);
                spin(4);
                unsigned command = n ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
                cycle(command, command);
                spin(8);
                for (unsigned i = 0; i < 2; i++) {
                    assert(rigs[i].retries == 1 && rigs[i].cp_retries == (n != 0));
                    unseat(i);
                }
                spin(3);
                for (unsigned j = 0; j < 2; j++) {
                    unsigned i = j ? late : early;
                    enter(&rigs[i], x->id, i ? 11 : 6);
                    rigs[i].state.replay = (int8_t)replay;
                    rigs[i].c.center[0] = i ? 4096.f : 0.f;
                    rigs[i].state.xyz1000[0] = i ? 4100500 : 0;
                    spin(j ? 12 : 16);
                    if (!j)
                        assert(!admitted(0) && !admitted(1) && rigs[i].controls.waiting);
                }
                for (unsigned i = 0; i < 2; i++) {
                    assert(admitted(i) && rigs[i].retries == 1 && !rigs[i].controls.waiting);
                    assert((rigs[i].cache.me.duo.ticket & 255)
                           == (n ? DUO_CHECKPOINT : DUO_RESTART));
                }
                if (n)
                    checkpoints++;
                else
                    starts++;
            }
        }
    printf("retry catalog: %u voted full restarts + %u CP retries with unequal loading, "
           "generations and origins\n",
           starts, checkpoints);
}

/* B00660 can clear before failing. A pre-existing refusal at either
   endpoint must be seen before the other copy issues its own request. */
static void retry_preflight_test(void) {
    unsigned refused = 0;
    reset();
    select_rig(0);
    for (unsigned i = 0; i < CONTRACTS; i++) {
        unsigned prefix = retry_starts[i].prefix;
        uint32_t cell = (prefix / 100 << 24) | (prefix % 100 << 16);
        assert(restart_cell(&active->c, contracts[i].id) == cell);
        /* Even another entirely valid physical map is wrong for this
           mission. Detect this before AC6 clears the old checkpoint. */
        put32(active->backend.param + 16, route_at(i) + 8, prefix == 1000 ? 50000000 : 10000000);
        assert(!restart_cell(&active->c, contracts[i].id));
    }
    for (unsigned side = 0; side < 2; side++)
        for (unsigned test = 0; test < 16; test++) {
            flight(2010);
            bool cp = test >= 8 && test <= 14;
            if (cp)
                for (unsigned k = 0; k < 2; k++)
                    set_checkpoint(&rigs[k], 910);
            spin(3);
            Fixture *f = &rigs[side];
            uint8_t *p = f->backend.param + 16;
            switch (test) {
                case 0:
                    put32(p, route_at(0) + 8, UINT32_MAX);
                    break;
                case 1:
                    put16(p, route_at(0) + 4, 111);
                    break;
                case 2:
                    put8(p, route_at(0) + 20, 2);
                    break;
                case 3:
                    put8(p, route_at(0) + 21, 1);
                    break;
                case 4:
                    put32(p, 41924, 111);
                    break;
                case 5:
                    put64(p, 72 + 24 * 110, route_at(1));
                    break;
                case 6:
                    put64(f->backend.file, 0x80, 0);
                    break;
                case 7:
                    put32(f->backend.param, 0, 64);
                    break;
                case 8:
                    put64(f->profiles, 0x80, 0);
                    break;
                case 9:
                    put64(f->backend.root, 8, 0);
                    break;
                case 10:
                    put32(f->backend.pilot_data, 0x278, 0);
                    break;
                case 11:
                    put32(f->backend.record, 0x48, 2020);
                    break;
                case 12:
                    put32(f->flow, AC6_SELECTION, 2020);
                    break;
                case 13:
                    ptr(f->session, 0x70, f->misc);
                    break;
                case 14:
                    put64(f->helper, 0x10, 0);
                    break;
                case 15:
                    put32(p, route_at(0) + 8, 50000000);
                    break;
            }
            unsigned command = cp ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
            cycle(command, command);
            spin(30);
            assert(!rigs[0].retries && !rigs[1].retries && f->cache.retry_blocked);
            refused++;
        }
    /* An owner returning in the preflight window doesn't need another
       button press. Revoke READY if a valid destination then changes. */
    for (unsigned side = 0; side < 2; side++) {
        flight(2010);
        Fixture *f = &rigs[side];
        put64(f->profiles, 0x80, 0);
        cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
        spin(6);
        assert(!rigs[0].retries && !rigs[1].retries);
        ptr(f->profiles, 0x80, f->backend.tree);
        spin(8);
        assert(rigs[0].retries == 1 && rigs[1].retries == 1);
    }
    flight(2010);
    cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
    assert(rigs[1].cache.me.plan.stage == PLAN_READY);
    put32(rigs[1].backend.param + 16, route_at(0) + 8, 50000000);
    spin(8);
    assert(!rigs[0].retries && !rigs[1].retries);
    /* Reading the native queue is telemetry. Only actual matching
       generations and compatible arrivals can reopen the flight. */
    for (unsigned cp = 0; cp < 2; cp++) {
        flight(2010);
        Fixture *f = &rigs[0];
        if (cp)
            set_checkpoint(f, 910);
        select_rig(0);
        RetryTarget t;
        assert(retry_ready_at(&f->c, 2010, MODE_STORY, cp ? 910 : 0, 0, !cp, &t));
        assert(t.cell == (cp ? key(story_map(2010)) : 0x0a000000u)
               && !retry_queue(&f->c, &t, 2010));
        put8(f->flow, 0x10, 1);
        put32(f->flow, 0x14, t.cell);
        put32(f->flow, AC6_SELECTION, 2010);
        put32(f->flow, 0xb4, t.marker);
        assert(retry_queue(&f->c, &t, 2010) == 1);
        put32(f->flow, 0xb4, t.marker + 1);
        assert(retry_queue(&f->c, &t, 2010) == 2);
        put32(f->flow, 0xb4, t.marker);
        put32(f->flow, 0x14, t.cell + 1);
        assert(retry_queue(&f->c, &t, 2010) == 2);
    }
    printf("retry preflight: %u one-sided refusals with zero requests, transient owner, changed "
           "map and queue evidence\n",
           refused);
}

static void retry_writer_test(void) {
    unsigned waited = 0, declined = 0;
    for (unsigned side = 0; side < 2; side++) {
        for (unsigned bit = 0; bit < 14; bit++) {
            flight(2010);
            Fixture *f = &rigs[side];
            for (unsigned i = 0; i < 2; i++)
                set_checkpoint(&rigs[i], 910);
            spin(4);
            put32(f->flow, 0xcb4, 1u << bit);
            cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
            spin(7);
            if (bit < 13) {
                assert(f->cache.retry_reason == 5 && !rigs[0].retries && !rigs[1].retries);
                put32(f->flow, 0xcb4, 0);
                spin(8);
                waited++;
            }
            /* Bit 13 is *not* part of AC6's observed 13-slot mask. */
            assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
        }
        flight(2010);
        Fixture *f = &rigs[side];
        put32(f->flow, 0xcc4, 1);
        for (unsigned i = 0; i < 2; i++)
            rigs[i].c.down = true;
        cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
        spin(8);
        assert(!rigs[0].retries && !rigs[1].retries && f->cache.retry_reason == 5);
        put32(f->flow, 0xcc4, 0);
        spin(10);
        assert(rigs[0].retries == 1 && rigs[1].retries == 1);
        waited++;
        flight(2010);
        put32(f->flow, 0xcc4, 2);
        cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
        spin(78);
        assert(!rigs[0].retries && !rigs[1].retries && f->cache.me.plan.stage == PLAN_CANCELED);
        put32(f->flow, 0xcc4, 0);
        spin(35);
        assert(!rigs[0].retries && !rigs[1].retries);
        for (unsigned mismatch = 0; mismatch < 4; mismatch++) {
            flight(2010);
            if (mismatch == 0)
                put32(f->journal, 12, 2);
            if (mismatch == 1)
                put32(f->entries[1], 0, 3);
            if (mismatch == 2)
                put32(f->entries[1], 0, 4);
            if (mismatch == 3)
                for (unsigned i = 0; i < 2; i++)
                    put32(rigs[i].journal, 8, 0);
            /* Don't let an old cached journal mask changed local data. */
            for (unsigned i = 0; i < 2; i++)
                rigs[i].cache.book_at = clock_ms;
            cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
            spin(30);
            assert(!rigs[0].retries && !rigs[1].retries && f->cache.retry_reason == 4);
            declined++;
        }
    }
    for (unsigned writer = 0; writer < 2; writer++) {
        flight(2010);
        cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
        assert(rigs[1].cache.me.plan.stage == PLAN_READY);
        if (writer)
            put32(rigs[1].flow, 0xcc4, 1);
        else
            put32(rigs[1].entries[3], 0, 3);
        spin(9);
        assert(!rigs[0].retries && !rigs[1].retries);
    }
    /* A jointly unopened first mission is distinct from losing both
       books in an established run, and still permits a team retry. */
    reset();
    for (unsigned i = 0; i < 2; i++)
        put32(rigs[i].journal, 8, 0);
    spin(6);
    enter(&rigs[0], 2010, 0);
    enter(&rigs[1], 2010, 1);
    spin(8);
    cycle(CAMPAIGN_RESTART, CAMPAIGN_RESTART);
    spin(10);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1);
    printf("retry journals: %u transient writers resumed, permanent busy & %u ledger disagreements "
           "refused, READY races and first paired load\n",
           waited, declined);
}

/* Real transport envelopes and story frames, local clocks 76 s apart.
   An accepted reload can be followed by a long teardown on one side;
   the local pause stops engine stepping, not the story worker. */
static void retry_radio_test(unsigned count) {
    unsigned outages = 0, native_losses = 0, losses = 0, duplicates = 0;
    for (unsigned run = 0; run < count; run++) {
        unsigned early = run & 1, slow = !early;
        bool outage = (run & 2) != 0, checkpoint = (run & 4) != 0;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 347749u * (run + 1);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 910077 + run * 11 + i, !i, clock_ms));
        }
        travel(4400, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 2010, i);
        travel(2000, 0, 0);
        assert(admitted(0) && admitted(1));
        if (checkpoint)
            for (unsigned i = 0; i < 2; i++)
                set_checkpoint(&rigs[i], 911);
        travel(900, 0, 0);
        rigs[early].c.down = true;
        travel(1200, 0, 0);
        /* One-way path loss as the second pilot is knocked out. A
           restored stream is not permission to unpause the old fight. */
        if (outage)
            line.blocked = 1u << ((run >> 3) & 1);
        rigs[slow].c.down = true;
        if (outage) {
            outages++;
            travel(12200, 0, 0);
            line.blocked = 0;
            travel(2400, 0, 0);
            for (unsigned i = 0; i < 2; i++)
                assert(!admitted(i) && rigs[i].controls.waiting && !rigs[i].retries
                       && rigs[i].cache.me.duo.state == DUO_RECOVER);
            unsigned action = checkpoint ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
            travel(840, early ? 0 : action, early ? action : 0);
            assert(!rigs[0].retries && !rigs[1].retries);
            travel(20, early ? CAMPAIGN_CONFIRM : 0, early ? 0 : CAMPAIGN_CONFIRM);
        } else {
            travel(2400, 0, 0);
            for (unsigned i = 0; i < 2; i++)
                assert(rigs[i].defeats == 1 && !rigs[i].retries);
            unsigned action = checkpoint ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
            travel(20, action, action);
            native_losses++;
        }
        unsigned started[2] = {0, 0};
        for (unsigned step = 1; step <= 500; step++) {
            travel(20, 0, 0);
            for (unsigned i = 0; i < 2; i++)
                if (!started[i] && rigs[i].retries) {
                    started[i] = step;
                    unseat(i);
                }
            if (started[0] && started[1])
                break;
        }
        assert(started[0] && started[1]);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].retries == 1 && rigs[i].cp_retries == checkpoint);
        travel(1700, 0, 0);
        enter(&rigs[early], 2010, 9 + early);
        rigs[early].c.scene = 0x32000000;
        rigs[early].state.xyz1000[0] = 9100000;
        travel(40, 0, 0);
        rigs[early].state.xyz1000[0] = -120000;
        travel(run & 8 ? 13500 : 7900, 0, 0);
        assert(!admitted(0) && !admitted(1) && rigs[early].controls.waiting);
        enter(&rigs[slow], 2010, 16 + slow);
        rigs[slow].c.scene = 0x32000000;
        rigs[slow].state.xyz1000[0] = -118000;
        travel(2200, 0, 0);
        for (unsigned i = 0; i < 2; i++) {
            assert(admitted(i) && !rigs[i].controls.waiting && rigs[i].retries == 1);
            assert(rigs[i].cache.me.duo.arrival.host == 100
                   && rigs[i].cache.me.duo.arrival.wing == 101);
            assert(!rigs[i].cache.me.down && !rigs[i].cache.peer.down);
        }
        /* A joint ticket must actually reopen the mission input path. */
        assert(input(slow, ASSET_BUTTON, true));
        travel(740, 0, 0);
        assert(input(early, ASSET_BUTTON, false) && !input(early, ASSET_BUTTON, false));
        losses += line.drop;
        duplicates += line.duplicate;
    }
    printf("regroup transport: %u bilateral wipes, %u outage recoveries, %u lost/blocked, %u "
           "duplicates; new door interaction once per run\n",
           native_losses, outages, losses, duplicates);
}

/* The guest accepted while the host writer changed after READY. A
   preflight-only test misses this short, one-sided restart window. */
static void committed_writer_test(void) {
    unsigned continued = 0, refused = 0;
    for (unsigned cp = 0; cp < 2; cp++)
        for (unsigned fault = 0; fault < 11; fault++) {
            flight(2010);
            for (unsigned i = 0; i < 2 && cp; i++)
                set_checkpoint(rigs + i, 910);
            spin(4);
            unsigned command = cp ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
            cycle(command, command);
            for (unsigned i = 0; i < 12 && !rigs[1].retries; i++)
                spin(1);
            Fixture *f = rigs;
            assert(!f->retries && rigs[1].retries == 1 && f->cache.me.plan.stage == PLAN_RELEASED);
            unsigned offset = fault == 10 ? 0xcbc : fault == 1 ? 0xcb4 : 0xcc4;
            put32(f->flow, offset, fault == 10 ? 0 : 1);
            unseat(1);
            spin(3);
            assert(!f->retries && f->cache.me.plan.stage == PLAN_RELEASED
                   && f->cache.retry_reason == 5);
            switch (fault) {
                case 0:
                case 1:
                    break;
                case 2:
                    put32(f->journal, 12, 3);
                    break;
                case 3:
                    put32(f->profiles, 0x170, 2);
                    break;
                case 4:
                    put32(f->entries[0], 0, 4);
                    break;
                case 5:
                    put32(f->backend.record, 0x48, 2020);
                    break;
                case 6:
                    put32(f->flow, AC6_SELECTION, 2020);
                    break;
                case 7:
                    ++f->c.epoch;
                    break;
                case 8:
                    spin(68);
                    break;
                case 9:
                    if (cp)
                        set_checkpoint(f, 911);
                    else
                        put32(f->backend.param + 16, route_at(0) + 8, UINT32_MAX);
                    break;
            }
            put32(f->flow, offset, fault == 10 ? UINT32_MAX : 0);
            spin(14);
            assert(rigs[1].retries == 1);
            if (fault < 2 || fault == 10) {
                assert(f->retries == 1 && f->cp_retries == cp);
                ++continued;
            } else {
                assert(!f->retries);
                ++refused;
            }
        }
    assert(continued == 6 && refused == 16);
    puts("D6 committed retry: 6 short queue or writer gaps rejoined and 16 changed or expired "
         "releases vetoed.");
}

static void test_checkpoint_verification(void) {
    delayed_ko_test();
    spectator_witness_test();
    wrong_pad_test();
    interrupted_sample_test();
    voted_catalog_test();
    retry_preflight_test();
    retry_writer_test();
    committed_writer_test();
    retry_radio_test(32);
}
