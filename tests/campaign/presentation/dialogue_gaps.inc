/* A dialog is scoped to the actual mission ESD, not every actor query in
   the same area. Only one f58(0) / f22() pair exists per choice area. */
static void choice_source_test(void) {
    const uint16_t ids[] = {2020, 2025, 2170};
    for (unsigned k = 0; k < 3; k++) {
        flight(ids[k]);
        select_rig(k & 1);
        const Area *area = story_map(story.me.live);
        const SequenceArea *s = sequence_area(area);
        uint8_t *mgr = active->talks, *q = active->query;
        put64(q, 0, IMAGE + 0x3b82e10);
        ptr(q, 8, mgr);
        put32(q, 0x10, s->script);
        put32(q, 0x14, story.me.live);
        ptr(mgr, 0x40, q);
        put32(mgr, 0x50, s->script);
        put32(mgr, 0x54, story.me.live);
        put32(mgr, 0x74, key(area));
        uintptr_t owner = (uintptr_t)q;
        assert(dialog_source(memory, IMAGE, bridge.active, owner));
        const unsigned fields[] = {0, 8, 0x10, 0x14, 0x40, 0x50, 0x54, 0x75};
        for (unsigned i = 0; i < 8; i++) {
            uint8_t *p = (i < 4 ? q : mgr) + fields[i];
            *p ^= 1;
            assert(!dialog_source(memory, IMAGE, bridge.active, owner));
            *p ^= 1;
        }
        if (k < 2) {
            /* Even a valid second contract on this map is another owner. */
            put32(q, 0x14, ids[!k]);
            put32(mgr, 0x54, ids[!k]);
            assert(!dialog_source(memory, IMAGE, bridge.active, owner));
        }
        StoryFrame f = story.me;
        f.dialog = PROMPT_TAKEN;
        assert(!frame_valid(&f));
        f = story.me;
        f.answer = 1;
        assert(!frame_valid(&f));
        f = story.me;
        f.handoff = 3;
        assert(!frame_valid(&f));
        f = story.me;
        f.due = 9999;
        assert(!frame_valid(&f));
        f = story.me;
        f.veto = f.dialog = f.agreed = f.answer = 1;
        assert(!frame_valid(&f));
    }
    StoryTalkCall call = {.query = 1, .code = 58, .known = 1, .argc = 1};
    assert(dialog_call(&call));
    call.arg[0] = 1;
    assert(!dialog_call(&call));
    call.arg[0] = 0;
    call.known = 0;
    assert(!dialog_call(&call));
    call.code = 22;
    assert(!dialog_call(&call));
    call.argc = 0;
    assert(dialog_call(&call));
    call.query = 0;
    assert(!dialog_call(&call));
}

static void choice_request_test(void) {
    for (unsigned absent = 0; absent < 2; absent++) {
        flight(absent ? 2170 : 2025);
        for (unsigned i = 0; i < 2; i++) {
            result_command(i, (StoryTalkCall){.code = 218}, ESD_BEGIN);
            select_rig(i);
            uintptr_t owner = (uintptr_t)active->command;
            uint64_t token = story.input.token, attempt = story.outcome.token;
            ptr(active->command, 0x10, active->body);
            ptr(active->body, 0xc0, active->misc);
            put32(active->misc, 0x18, 14);
            question_requested(memory, IMAGE, owner, token, attempt);
            assert(!bridge.question);
            put32(active->misc, 0x18, 15);
            question_requested(memory, IMAGE, owner, token, attempt ^ (UINT64_C(1) << 24));
            question_requested(memory, IMAGE, owner, token ^ (UINT64_C(1) << 8), attempt);
            assert(!bridge.question);
            question_requested(memory, IMAGE, owner, token, attempt);
            assert(bridge.question == token);
            save_rig();
            assert(choose(i, 58, 0, 1) == 1); /* prior response, prompt never seen open */
            assert(!rigs[i].mail.answer);
        }
        spin(3);
        assert(rigs[0].out.dialog == PROMPT_REQUEST && rigs[1].out.dialog == PROMPT_REQUEST);
        choose(!absent, 58, 1, 0);
        choose(!absent, 58, 0, 2);
        spin(115);
        assert(rigs[absent].cache.input.choice_warned && !rigs[absent].mail.answer);
        assert(!rigs[!absent].mail.release);
        choose(absent, 58, 1, 0);
        assert(choose(absent, 58, 0, 0) == 1); /* no response value yet */
        spin(4);
        assert(!rigs[absent].out.answer && !rigs[!absent].mail.release);
        assert(choose(absent, 58, 0, 2) == 1);
        spin(8);
        for (unsigned side = 0; side < 2; side++) {
            assert(!choose(side, 58, 0, 2));
            assert(choose(side, 22, 2, 0) == 2);
            assert(!choose(side, 58, 0, 1)); /* stale request cannot reopen */
        }
    }
}

static void choice_gap_test(void) {
    choice_source_test();
    choice_request_test();
    for (unsigned early = 0; early < 2; early++)
        for (unsigned behavior = 0; behavior < 3; behavior++) {
            flight(early ? 2025 : 2170);
            Fixture *lead = &rigs[early], *late = &rigs[!early];
            assert(choose(early, 58, 1, 0) == 1);
            assert(choose(early, 58, 0, 2) == 1);
            spin(35);
            assert(lead->cache.me.answer == 2 && !late->cache.me.answer);
            assert(!lead->cache.input.choice_warned && !late->cache.input.choice_warned);
            cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
            spin(90);
            assert(!lead->mail.release && !late->mail.release && !late->cache.me.dialog);
            assert(lead->cache.input.choice_warned && late->cache.input.choice_warned);
            assert(strstr(lead->cache.status, "Missing") && strstr(late->cache.status, "Missing"));
            assert(lead->cache.issue == ISSUE_CHOICE_MISSING
                   && late->cache.issue == ISSUE_CHOICE_MISSING);
            unsigned n = lead->notes, m = late->notes;
            spin(26);
            assert(n == lead->notes && m == late->notes);
            if (!behavior) {
                /* The other copy reaches its real prompt more than 15 s
                   later. No timeout should have guessed either response. */
                choose(!early, 58, 1, 0);
                choose(!early, 58, 0, 2);
                spin(9);
                for (unsigned side = 0; side < 2; side++) {
                    assert(!choose(side, 58, 0, 2));
                    assert(choose(side, 22, 2, 0) == 2);
                }
                spin(4);
                assert(lead->out.dialog == PROMPT_TAKEN && late->out.dialog == PROMPT_TAKEN);
            } else {
                /* Either screen can veto, including the one with no prompt. */
                cycle(behavior == 1 ? CAMPAIGN_DECLINE : 0, behavior == 2 ? CAMPAIGN_DECLINE : 0);
                spin(5);
                assert(strstr(lead->cache.status, "declined")
                       && strstr(late->cache.status, "declined"));
                assert(lead->cache.issue == ISSUE_CHOICE_VETO
                       && late->cache.issue == ISSUE_CHOICE_VETO);
                choose(!early, 58, 1, 0);
                choose(!early, 58, 0, 2);
                spin(5);
                assert(!lead->mail.release && !late->mail.release);
                cycle(early ? 0 : CAMPAIGN_RETRY, early ? CAMPAIGN_RETRY : 0);
                spin(5);
                cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                spin(12);
                assert(lead->retries == 1 && late->retries == 1);
                enter(lead, early ? 2025 : 2170, 18);
                enter(late, early ? 2025 : 2170, 26);
                spin(8);
                assert(!lead->out.dialog && !late->out.answer && !lead->mail.release
                       && !late->mail.taken);
            }
        }
    puts("Decisions: exact query owners and operands, either absent prompt, late native response, "
         "veto and paired retry");
}

static int gap_poll(unsigned side, int query, int value, int choice) {
    select_rig(side);
    callback_clock = active->c.now;
    TalkResult result = {.type = 2, .value = value};
    coordinate_dialog(story.input.token, query, &result, choice);
    save_rig();
    return result.value;
}

static void result_radio_test(unsigned count) {
    unsigned missed = 0, duplicates = 0, interruptions = 0;
    for (unsigned j = 0; j < count; j++) {
        unsigned lead = j & 1;
        bool chain = (j & 2) != 0;
        unsigned id = chain ? 4030 : (j & 4) ? 2170 : 2025;
        reset();
        memset(&line, 0, sizeof line);
        line.rng = (j + 1) * 7919;
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.send = radio_send;
            rigs[i].c.epoch = 1;
            assert(tc_open(&line.flow[i], 21007 + j * 7 + i, i == 0, clock_ms));
        }
        travel(3600, 0, 0);
        for (unsigned i = 0; i < 2; i++)
            enter(&rigs[i], id, i);
        travel(2300, 0, 0);
        assert(admitted(0) && admitted(1));
        if (chain) {
            for (unsigned i = 0; i < 2; i++) {
                put32(rigs[i].entries[0], 4, 4030);
                result_clear(i);
            }
            result_follow(0);
            result_follow(1);
            travel(220, 0, 0);
            unmap_sortie(&rigs[lead]);
            travel(220, 0, 0);
            line.blocked = 1u << lead;
            enter(&rigs[lead], 4200, 11);
            travel(120, 0, 0);
            unmap_sortie(&rigs[!lead]);
            travel(1240, 0, 0);
            line.blocked = 0;
            travel(1020, 0, 0);
            assert(!admitted(0) && !admitted(1));
            enter(&rigs[!lead], 4200, 19);
            travel(2380, 0, 0);
            if (!admitted(0) || !admitted(1)) {
                /* A loss burst can coincide with the final sample.
                   Neither endpoint should be in recovery or flying
                   through stale data. Require prompt resumption once
                   both echoes advance, without another load. */
                uint64_t h = duo_silence(&rigs[0].cache.departure, rigs[0].c.now);
                uint64_t g = duo_silence(&rigs[1].cache.departure, rigs[1].c.now);
                assert((h >= DUO_HICCUP || g >= DUO_HICCUP) && h < DUO_GRACE && g < DUO_GRACE);
                assert(rigs[0].cache.me.duo.state == DUO_FLYING
                       && rigs[1].cache.me.duo.state == DUO_FLYING);
                for (unsigned i = 0; i < 75 && (!admitted(0) || !admitted(1)); i++)
                    travel(20, 0, 0);
                interruptions++;
            }
            assert(admitted(0) && admitted(1));
            for (unsigned i = 0; i < 2; i++) {
                assert(!rigs[i].cache.me.handoff && rigs[i].cache.me.due == 4030
                       && !rigs[i].launches);
                assert((rigs[i].cache.me.duo.ticket & 255) == DUO_CHAIN);
                put32(rigs[i].entries[0], 0, 3);
            }
            travel(1120, 0, 0);
            assert(!rigs[0].cache.me.due && !rigs[1].cache.me.due);
            assert(!rigs[0].cache.peer.due && !rigs[1].cache.peer.due);
        } else {
            for (unsigned i = 0; i < 2; i++)
                assert(gap_poll(i, 58, 1, 0) == 1);
            travel(550, 0, 0);
            line.blocked = 1u << lead;
            travel(1650, 0, 0);
            for (unsigned i = 0; i < 2; i++) {
                assert(!rigs[i].mail.active && rigs[i].mail.listening);
                assert(gap_poll(i, 58, 0, i + 1) == 1); /* answer during a brief link gap */
                assert(gap_poll(i, 58, 0, 0) == 1);     /* stock response field cleared */
                assert(!rigs[i].mail.release);
            }
            line.blocked = 0;
            travel(2000, 0, 0);
            assert(!rigs[0].mail.release && !rigs[1].mail.release);
            travel(2100, 0, CAMPAIGN_CONFIRM);
            for (unsigned i = 0; i < 2; i++) {
                assert(!gap_poll(i, 58, 0, i + 1));
                assert(gap_poll(i, 22, i + 1, 0) == 1);
                assert(gap_poll(i, 22, i + 1, 0) == (int)i + 1);
            }
            travel(1100, 0, 0);
            assert(rigs[0].cache.me.dialog == PROMPT_TAKEN
                   && rigs[1].cache.me.dialog == PROMPT_TAKEN);
        }
        missed += line.drop;
        duplicates += line.duplicate;
    }
    printf("Choice/continuation radio: %u two-clock runs, %u missed packets, %u duplicates, %u "
           "late echoes resumed\n",
           count, missed, duplicates, interruptions);
}
