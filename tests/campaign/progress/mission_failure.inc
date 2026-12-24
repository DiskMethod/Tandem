static int finish_local(const Campaign *c, uint64_t held) {
    assert(c->down && c->engine && held && held == story.held_life && held == c->held_life);
    assert(story.me.knockout && story.peer.defeat == story.me.knockout
           && terminal_echo(&story.peer));
    assert(story_approved(c) && !result_preempts_retry(false) && !active->retries);
    if (active->block_ko)
        return 0;
    active->defeats++;
    return active->reject_ko ? -1 : 1;
}

static void terminal_radio(unsigned count) {
    StoryTalkCall offer = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}};
    StoryTalkCall failure = {.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}};
    unsigned ok = 0, holds = 0, loss = 0, duplicates = 0;
    for (unsigned n = 0; n < count; n++) {
        unsigned last = n % 2, down = !last;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = 3 + n * 3559;
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            rigs[i].c.finish_down = finish_local;
            assert(tc_open(&line.flow[i], 30203 + n * 9 + i, i == 0, clock_ms));
        }
        travel(4100, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], 7920, i);
        travel(3000, 0, 0);
        assert(admitted(0) && admitted(1));
        rigs[down].c.held_life = 500 + n;
        rigs[down].c.down = true;
        travel(1100, 0, 0);
        assert(rigs[last].cache.me.witness);
        rigs[last].c.owner_ap = PILOT_ZERO_EDGE;
        travel(20, 0, 0);
        rigs[last].c.owner_ap = PILOT_UNREAD;
        select_rig(last);
        callback_clock = active->c.now;
        if (!(n & 2))
            path_record(story.outcome.token, PATH_AP);
        save_rig();
        travel(n & 8 ? 9050 : 1000, 0, 0);
        assert(!rigs[0].defeats && !rigs[1].defeats);
        result_command(last, offer, ESD_OFFER);
        result_command(last, failure, ESD_OTHER);
        if (n & 4)
            line.blocked = 1u << last;
        travel(170, 0, 0);
        line.blocked = 0;
        travel(2600, 0, 0);
        if (n & 2) {
            assert(rigs[down].cache.split_held && !rigs[down].defeats);
            holds++;
        } else {
            assert(!rigs[down].controls.waiting && rigs[down].defeats == 1);
            ok++;
        }
        assert(!rigs[last].defeats && !rigs[last].retries && !rigs[down].retries);
        result_command(down, offer, ESD_OFFER);
        result_command(down, failure, ESD_OTHER);
        travel(1200, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            assert(!rigs[i].retries && !rigs[i].controls.waiting && rigs[i].defeats <= 1);
        loss += line.drop;
        duplicates += line.duplicate;
    }
    printf("Last pilot radio: %u matched, %u incomplete held, %u lost, %u duplicates.\n", ok, holds,
           loss, duplicates);
}

static void survivor_loss_test(void) {
    StoryTalkCall offer = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}};
    StoryTalkCall failed = {.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}};
    StoryTalkCall win = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 1, 1}};
    unsigned matched = 0, refused = 0;
    for (unsigned j = 0; j < CONTRACTS; j++)
        for (unsigned last = 0; last < 2; last++) {
            unsigned lost = !last;
            for (unsigned n = 0; n <= (j == 0 ? 15u : 0u); n++) {
                flight(contracts[j].id);
                cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                spin(6);
                Fixture *s = &rigs[lost], *a = &rigs[last];
                s->c.finish_down = finish_local;
                s->c.down = n != 3;
                s->c.held_life = 667;
                spin(5);
                if (n != 3)
                    assert(a->cache.me.witness && s->cache.held_life == 667);
                if (n != 1)
                    a->c.owner_ap = PILOT_ZERO_EDGE;
                spin(1);
                a->c.owner_ap = PILOT_UNREAD;
                if (n == 3) {
                    s->c.down = true;
                    spin(4);
                }
                if (n != 2) {
                    select_rig(last);
                    callback_clock = active->c.now;
                    path_record(story.outcome.token, PATH_AP);
                    save_rig();
                }
                if (n == 4) {
                    a->c.owner_ap = PILOT_POSITIVE;
                    spin(1);
                    a->c.owner_ap = PILOT_UNREAD;
                }
                if (n == 5) {
                    s->c.down = false;
                    spin(4);
                    s->c.down = true;
                    s->c.held_life++;
                    spin(4);
                }
                if (n == 6)
                    spin(LAST_AP_WINDOW / 120 + 1);
                if (n == 7)
                    result_command(lost, win, ESD_CLEAR);
                if (n == 8)
                    result_command(last, win, ESD_CLEAR);
                if (n == 9)
                    s->c.held_life++;
                if (n == 10)
                    s->c.engine = false;
                if (n == 11)
                    s->block_ko = true;
                if (n == 12)
                    s->reject_ko = true;
                if (n == 13)
                    s->c.finish_down = NULL;
                if (!n && !j)
                    spin(112); /* Delayed failure after the final zero-AP observation. */
                assert(!s->defeats && !a->defeats);
                if (n != 14)
                    result_command(last, offer, ESD_OFFER);
                if (n != 15)
                    result_command(last, failed, ESD_OTHER);
                if (!n && j % 3 == 0) {
                    a->drops = 2;
                    s->c.engine = false;
                    spin(4);
                    s->c.engine = true;
                }
                spin(16);
                assert(!a->defeats && !a->retries && !s->retries);
                if (n) {
                    assert(s->defeats == (n == 12) && s->cache.settlement != 1);
                    if (n == 1 || n == 2 || n == 3 || n == 4 || n == 5 || n == 6
                        || (n >= 9 && n < 14))
                        assert(s->cache.split_held);
                    refused++;
                    continue;
                }
                assert(s->defeats == 1 && s->cache.settlement == 1 && !s->controls.waiting);
                StoryFrame proof = a->out;
                assert(frame_valid(&proof) && terminal_echo(&proof));
                for (unsigned bad = 0; bad < 9; bad++) {
                    StoryFrame f = proof;
                    switch (bad) {
                        case 0:
                            f.witness++;
                            break;
                        case 1:
                            f.knockout = 1;
                            break;
                        case 2:
                            f.outcome.edges = ESD_OFFER;
                            break;
                        case 3:
                            f.outcome.edges = ESD_OTHER;
                            break;
                        case 4:
                            f.outcome.edges |= ESD_CLEAR;
                            break;
                        case 5:
                            f.film = 1;
                            break;
                        case 6:
                            f.retry = PLAN_RESTART;
                            break;
                        case 7:
                            f.handoff = NEXT_CHAIN;
                            break;
                        case 8:
                            f.duo.state = DUO_LOADING;
                            break;
                    }
                    assert(!frame_valid(&f));
                }
                if (!j)
                    spin(113);
                assert(s->defeats == 1 && !s->controls.waiting);
                result_command(lost, offer, ESD_OFFER);
                result_command(lost, failed, ESD_OTHER);
                spin(8);
                assert(s->defeats == 1 && !s->retries && !a->retries && !s->controls.waiting
                       && !a->controls.waiting);
                matched++;
            }
        }
    printf("Native final pilot: %u owner losses, %u refused or stock veto, 9 malformed echoes per "
           "pair.\n",
           matched, refused);
}

/* The fixture supplies native receipts explicitly. It does not render
   a failure screen and a successful settlement cannot create a receipt. */
static void test_team_wipe_reaches_native_defeat(void) {
    survivor_loss_test();
    terminal_radio(32);
    StoryTalkCall offer = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}};
    StoryTalkCall failed = {.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}};
    unsigned rolls = 0;
    for (unsigned j = 0; j < CONTRACTS; j++)
        for (unsigned first = 0; first < 2; first++) {
            flight(contracts[j].id);
            cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
            spin(6);
            StoryFrame bad = rigs[first].out;
            bad.defeat = 1;
            assert(!frame_valid(&bad));
            rigs[first].c.down = true;
            spin(72);
            assert(!rigs[first].defeats && !rigs[!first].defeats);
            rigs[!first].c.down = true;
            rigs[first].drops = 2;
            rigs[!first].block_ko = true;
            spin(10);
            for (unsigned k = 0; k < 2; k++)
                assert(!rigs[k].defeats && !rigs[k].retries);
            rigs[!first].block_ko = false;
            spin(22);
            for (unsigned k = 0; k < 2; k++) {
                assert(rigs[k].defeats == 1 && rigs[k].cache.settlement == 1);
                assert(!rigs[k].retries && !rigs[k].cache.me.plan.ticket
                       && !rigs[k].cache.me.outcome.edges && !rigs[k].controls.waiting);
            }
            result_command(first, offer, ESD_OFFER);
            result_command(first, failed, ESD_OTHER);
            spin(4);
            assert(!rigs[!first].controls.waiting);
            result_command(!first, offer, ESD_OFFER);
            result_command(!first, failed, ESD_OTHER);
            spin(88);
            for (unsigned k = 0; k < 2; k++) {
                select_rig(k);
                assert(failure_edges(own_edges()) && !active->controls.waiting && !active->retries);
                assert(active->defeats == 1 && !story.me.plan.ticket
                       && !story_simulation(&active->c));
            }
            rolls++;
        }
    /* Only the player starts loading from the real menu. The other
       copy can spend time in Assembly before making the same choice. */
    for (unsigned lead = 0; lead < 2; lead++) {
        flight(2010);
        for (unsigned k = 0; k < 2; k++) {
            set_checkpoint(rigs + k, 910);
            rigs[k].c.down = true;
        }
        spin(20);
        for (unsigned k = 0; k < 2; k++) {
            result_command(k, offer, ESD_OFFER);
            result_command(k, failed, ESD_OTHER);
        }
        spin(10);
        local_retry(lead, lead + 8, 0x32000000, -117000);
        spin(102);
        assert(!admitted(lead) && rigs[lead].controls.waiting && !rigs[!lead].controls.waiting);
        local_retry(!lead, !lead + 11, 0x32000000, -117000);
        spin(14);
        for (unsigned k = 0; k < 2; k++) {
            assert(admitted(k) && !rigs[k].retries && !rigs[k].controls.waiting);
            assert(!rigs[k].cache.me.defeat && !rigs[k].cache.settlement);
        }
        flight(2010);
        rigs[lead].reject_ko = true;
        rigs[0].c.down = rigs[1].c.down = true;
        spin(150);
        assert(rigs[lead].defeats == 1 && rigs[lead].cache.settlement == -1);
        assert(!rigs[0].retries && !rigs[1].retries);
    }
    printf("Native loss: %u bilateral outcomes, one survivor, delayed proof, real menu receipts, "
           "zero automatic retries; staggered reload and stock veto.\n",
           rolls);
}
