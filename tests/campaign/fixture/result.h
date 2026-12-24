#ifndef TEST_CAMPAIGN_FIXTURE_RESULT_H
#define TEST_CAMPAIGN_FIXTURE_RESULT_H

static void result_command(unsigned side, StoryTalkCall call, uint8_t expect) {
    select_rig(side);
    callback_clock = active->c.now;
    uint64_t token = story.outcome.token;
    assert(token && (uint16_t)token == story.me.live);
    const Area *a = story_map(story.me.live);
    const SequenceArea *s = sequence_area(a);
    Fixture *f = active;
    uint8_t *mgr = f->talks, *cmd = f->command;
    put64(cmd, 0, IMAGE + 0x3b84108);
    ptr(cmd, 8, mgr);
    put32(cmd, 0x18, s->script);
    put32(cmd, 0x1c, story.me.live);
    ptr(mgr, 0x48, cmd);
    put32(mgr, 0x50, s->script);
    put32(mgr, 0x54, story.me.live);
    put32(mgr, 0x74, key(a));
    uintptr_t owner = (uintptr_t)cmd;
    assert(outcome_code(call.code));
    assert(outcome_source(memory, IMAGE, (uint16_t)token, owner));
    /* Actor ESD, same-map alternative, wrong area and stale owner all excluded. */
    const unsigned offset[] = {0, 8, 0x18, 0x1c, 0x48, 0x50, 0x54, 0x75};
    for (unsigned i = 0; i < 8; i++) {
        uint8_t *ptr = (i < 4 ? cmd : mgr) + offset[i];
        *ptr ^= 1;
        assert(!outcome_source(memory, IMAGE, (uint16_t)token, owner));
        *ptr ^= 1;
    }
    assert(outcome_edge(token, &call) == expect);
    outcome_record(token, expect);
    outcome_record(token, expect);
    call.query = 1;
    assert(!outcome_edge(token, &call));
    call.query = 0;
    call.argc = 5;
    assert(!outcome_edge(token, &call));
    save_rig();
}

#endif
