/* Win, control and reload share a single admission. A retry must not
   consume a late win, and a late win must not initiate a second retry. */
static void result_wipe_fixture(unsigned cp) {
    flight(2010);
    if (cp)
        for (unsigned k = 0; k < 2; k++)
            set_checkpoint(rigs + k, 910);
    spin(5);
    rigs[0].c.down = true;
    spin(4);
    rigs[1].c.down = true;
    spin(3);
    assert(admitted(0) && admitted(1) && rigs[0].cache.down_at);
}

static void resolution_cases(void) {
    unsigned prevented = 0, kept = 0, withdrawn = 0;
    for (unsigned cp = 0; cp < 2; cp++)
        for (unsigned who = 0; who < 2; who++) {
            unsigned command = cp ? CAMPAIGN_RETRY : CAMPAIGN_RESTART;
            for (unsigned fault = 0; fault < 7; fault++) {
                result_wipe_fixture(cp);
                switch (fault) {
                    case 0: /* New award without a delivered interpreter edge. */
                        for (unsigned k = 0; k < 2; k++)
                            put32(rigs[k].entries[0], 0, 3);
                        break;
                    case 1:
                        result_clear(who);
                        break;
                    case 2:
                        result_command(
                            who,
                            (StoryTalkCall){.code = 225, .argc = 3, .known = 7, .arg = {0, 1, 1}},
                            ESD_RESULTS);
                        break;
                    case 3:
                        /* Bridge newer than the serialized win. */
                        result_clear(who);
                        select_rig(who);
                        assert(!(story.me.outcome.edges & ESD_CLEAR)
                               && result_preempts_retry(false));
                        break;
                    case 4:
                        /* A clear on the wing arrives during an existing ballot. */
                        cycle(command, command);
                        for (unsigned i = 0; i < 80 && !rigs[0].cache.me.plan.ticket; i++)
                            spin(1);
                        assert(!rigs[1].retries && rigs[0].cache.me.plan.ticket);
                        result_clear(who);
                        break;
                    case 5: /* Start is not a verdict. */
                        result_command(who, (StoryTalkCall){.code = 218}, ESD_BEGIN);
                        break;
                    default:
                        /* An observed result belonging to another admission cannot
                           poison this one, even with the same id, mode and room. */
                        select_rig(who);
                        StoryFrame f = story.peer;
                        ++f.seq;
                        f.outcome.stamp ^= 8;
                        f.outcome.edges = ESD_CLEAR;
                        assert(story_receive(&active->c, STORY_PACKET, &f, sizeof f));
                        assert(!result_preempts_retry(true));
                        /* Do not persist the artificial out-of-order sequence. */
                        break;
                }
                spin(75);
                if (fault >= 5) {
                    for (unsigned k = 0; k < 2; k++)
                        assert(rigs[k].defeats == 1 && !rigs[k].retries);
                    kept++;
                    continue;
                }
                assert(!rigs[0].retries && !rigs[1].retries);
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    assert(!story.down_at && !story.me.defeat && !active->defeats);
                }
                cycle(command, command);
                spin(8);
                assert(!rigs[0].retries && !rigs[1].retries);
                prevented++;
            }
            result_wipe_fixture(cp);
            cycle(command, command);
            for (unsigned j = 0; j < 88 && !rigs[1].retries; j++)
                spin(1);
            assert(!rigs[0].retries && rigs[1].retries == 1);
            if (who) {
                /* Close the writer, then publish a win while the host is
                   waiting. The outstanding release can no longer complete. */
                put32(rigs[0].flow, 0xcc4, 1);
                spin(3);
            }
            result_clear(who);
            if (who)
                put32(rigs[0].flow, 0xcc4, 0);
            if (who) {
                clock_ms += 20;
                step(1, 0);
            }
            spin(16);
            for (unsigned k = 0; k < 2; k++) {
                assert(!admitted(k) && rigs[k].cache.interrupted_retry
                       && rigs[k].cache.me.duo.state == DUO_RECOVER
                       && !rigs[k].cache.departure.pending);
            }
            assert(!rigs[who].controls.waiting);
            assert(!rigs[0].retries && rigs[1].retries == 1);
            for (unsigned k = 0; k < 2; k++)
                rigs[k].c.down = false;
            result_garage();
            spin(8);
            assert(!protectable(0) && !protectable(1));
            for (unsigned k = 0; k < 2; k++)
                put32(rigs[k].entries[0], 0, 3);
            spin(105); /* retain the other copy's commit through its receipt window */
            assert(protectable(0) && protectable(1));
            withdrawn++;
        }
    assert(prevented == 20 && kept == 8 && withdrawn == 4);
    puts("Resolution: 20 terminal vetoes, 8 ordinary wipes, 4 crossed commitments regroup without "
         "replay.");
}
