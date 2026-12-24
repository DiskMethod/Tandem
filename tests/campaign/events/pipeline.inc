/* Exchange tests are intentionally about message order, not assertions
   about which combinations of story branches a player can encounter. */
static void pipeline_test(unsigned runs) {
    unsigned losses = 0, duplicates = 0, stages = 0, peak = 0;
    const Area *a = story_map(5040);
    const WaveSpan *s = wave_span(a);
    const WaveRule *show = wave_find(5040, 3812, WO_FADE, 5711);
    const WaveRule *stream = wave_find(5040, 3812, WO_ALLOW, 5711);
    assert(show->count == 23 && stream->count == 23);
    for (unsigned j = 0; j < runs; j++) {
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 19327u + j * 1777u;
        for (unsigned side = 0; side < 2; side++) {
            Fixture *f = rigs + side;
            f->c.send = radio_send;
            f->c.epoch = 1;
            f->c.guest = &f->guest;
            f->c.synced = true;
            assert(tc_open(&line.flow[side], 10957u + j * 31 + side, !side, clock_ms));
        }
        travel(4800, 0, 0);
        for (unsigned side = 0; side < 2; side++)
            enter(rigs + side, 5040, 2 * j + side);
        travel(2400, 0, 0);
        assert(admitted(0) && admitted(1));
        unsigned early = j & 1, late = !early, which = j % 23;
        unsigned late_seat = wave_arms[s->base + show->begin + which].placement;
        rigs[late].wave_state[late_seat] = WO_ABSENT;
        /* Exercise all 46 receipts at 25 Hz through a lossy transport.
           One actor arrives after the order. 22 siblings must stay put. */
        for (unsigned side = 0; side < 2; side++) {
            wave_local(side, show, 0);
            wave_local(side, stream, 0);
        }
        unsigned elapsed = 0;
        for (unsigned frame = 1; frame <= 145; frame++) {
            if (frame == 17)
                rigs[late].wave_state[late_seat] = WO_DIFFERENT;
            clock_ms += 40;
            radio_step(early, 0);
            radio_step(late, 0);
            if (!elapsed && rigs[late].cache.input.waves.confirmed)
                elapsed = frame * 40;
        }
        assert(elapsed > 680 && elapsed < 5200);
        if (elapsed > peak)
            peak = elapsed;
        assert(rigs[late].wave_calls[late_seat] == 1 && !rigs[early].wave_calls[late_seat]);
        for (unsigned side = 0; side < 2; side++) {
            WaveWork *work = &rigs[side].cache.input.waves;
            assert(work->confirmed == (side == late) && work->issued == (side == late));
            assert(work->native + work->confirmed == 46);
            if (work->expired)
                fprintf(stderr, "Run %u side %u, missing receipts %u\n", j, side, work->expired);
            assert(!work->expired);
        }
        for (unsigned k = 0; k < 4; k++) {
            /* Additional script handoffs: a positive occupancy predicate,
               mapped ESD completion, and both common film-end variants. */
            unsigned index = k == 0   ? moment_site(5040, MOMENT_RESIDENT, 2020, 0)
                             : k == 1 ? j % milestone_span(a)->count
                                      : a->n_input + k - 2;
            if (k == 1) {
                for (unsigned side = 0; side < 2; side++)
                    (void)enqueue_milestone(side, index);
                for (unsigned frame = 0; frame < 75; frame++) {
                    assert(!poll_milestone(0, index, false) && !poll_milestone(1, index, false));
                    travel(20, 0, 0);
                    if (rigs[0].mail.milestones.row[index].invite
                        && rigs[1].mail.milestones.row[index].invite)
                        break;
                }
                for (unsigned side = 0; side < 2; side++)
                    assert(rigs[side].mail.milestones.row[index].invite);
            }
            unsigned open[2] = {0};
            for (unsigned t = 0; t < 2800; t += 20) {
                for (unsigned side = 0; side < 2; side++)
                    if (!open[side]) {
                        bool local = side == early || t >= 240 + 40 * (j % 6);
                        if (!k && !rigs[side].mail.moments.armed)
                            fprintf(stderr, "Run %u side %u t=%u arm gap=%u state=%u, scope=%u\n",
                                    j, side, t, (unsigned)(rigs[side].c.now - rigs[side].cache.rx),
                                    rigs[side].cache.me.duo.state,
                                    (unsigned)rigs[side].mail.active);
                        bool ok = !k       ? check_moment(side, index, !t, local)
                                  : k == 1 ? poll_milestone(side, index, local)
                                           : film_observation(side, index, !t, local);
                        if (ok) {
                            if (!local || t < 240 + 40 * (j % 6))
                                fprintf(stderr,
                                        "Early native release: run=%u stage=%u side=%u at=%u "
                                        "local=%u armed=%d\n",
                                        j, k, side, t, local, !!rigs[side].mail.moments.armed);
                            assert(local && t >= 240 + 40 * (j % 6));
                            open[side] = t;
                        }
                    }
                travel(20, 0, 0);
                if (open[0] && open[1])
                    break;
            }
            assert(open[0] && open[1]);
            stages++;
            early = !early;
            travel(200, 0, 0);
        }
        losses += line.drop;
        duplicates += line.duplicate;
    }
    printf("Pipeline: %u bursts of 46 actions at 25 Hz; slowest late member confirmed at %u ms; "
           "%u shared stages; %u losses and %u duplicates.\n",
           runs, peak, stages, losses, duplicates);
}
