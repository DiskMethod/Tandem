#ifndef TEST_CAMPAIGN_FIXTURE_SPEECH_H
#define TEST_CAMPAIGN_FIXTURE_SPEECH_H

/* CPU test of both actual ESD dispatchers is separate. These fixtures
   start and read through the production channel guard and peer frames. */
static uint64_t request_cue(unsigned side, unsigned k, unsigned cue) {
    select_rig(side);
    callback_clock = active->c.now;
    uint8_t *mgr = active->talks, *cmd = active->command, *query = active->query;
    uint8_t *chan = active->radio_channel, *hub = active->radio_hub;
    uintptr_t owner = (uintptr_t)cmd;
    uint16_t id = (uint16_t)active->c.mission;
    const Area *a = story_map(id);
    const SequenceArea *s = sequence_area(a);
    RadioRule plain = {.line = (10000u + a->mst) * 10000u + cue};
    const RadioRule *r = k ? radio_rule(a, k) : &plain;
    uint64_t subject = side ? UINT64_MAX : 0x10001234, token = story.input.token;
    assert(r && radio_key(a, r->line) == k);
    put64(cmd, 0, IMAGE + 0x3b84108);
    ptr(cmd, 8, mgr);
    ptr(cmd, 0x10, chan);
    put32(cmd, 0x18, s->script);
    put32(cmd, 0x1c, id);
    put64(cmd, 0x28, subject);
    put64(query, 0, IMAGE + 0x3b82e10);
    ptr(query, 8, mgr);
    ptr(query, 0x18, chan);
    put32(query, 0x10, s->script);
    put32(query, 0x14, id);
    put64(query, 0x28, subject);
    ptr(mgr, 0x40, query);
    ptr(mgr, 0x48, cmd);
    put32(mgr, 0x50, s->script);
    put32(mgr, 0x54, id);
    put32(mgr, 0x74, key(a));
    assert(mission_source(memory, IMAGE, id, owner, false));
    assert(mission_source(memory, IMAGE, id, (uintptr_t)query, true));
    put32(chan, 0, s->script);
    put32(chan, 4, UINT32_MAX);
    put64(chan, 0x48, subject);
    put64(hub, 0x51e8, subject);
    put32(hub, 0x51f0, s->script);
    radio_retire();
    StoryTalkCall call = {.code = 1, .argc = 4, .known = 15, .arg = {(int)r->line, -1, -1, 1}};
    for (unsigned i = 0; i < 4; i++) {
        call.known ^= 1u << i;
        assert(!radio_begin(memory, a, token, owner, &call).token);
        call.known ^= 1u << i;
    }
    RadioIntent start = radio_begin(memory, a, token, owner, &call);
    assert(start.key == k && start.manager == (uintptr_t)mgr && start.subject == subject);
    uint64_t old = bridge.radio.node.scope;
    put32(chan, 4, r->line);
    put8(chan, 0x2d, 1);
    put8(chan, 0x3c, 0);
    assert(!radio_begin(memory, a, token, owner, &call).token); /* already playing */
    radio_registered(memory, IMAGE, a, owner, &start);
    assert(bridge.radio.node.scope == old);
    put8(chan, 0x3c, 1);
    put32(hub, 0x51f0, s->script + 1);
    radio_registered(memory, IMAGE, a, owner, &start);
    assert(bridge.radio.node.scope == old);
    put32(hub, 0x51f0, s->script);
    radio_registered(memory, IMAGE, a, owner, &start);
    uint64_t stamp = bridge.radio.node.scope;
    save_rig();
    return stamp;
}

static uint64_t request_line(unsigned side, unsigned k) {
    return request_cue(side, k, 0);
}

static bool line_done(unsigned side, bool positive, bool retired) {
    select_rig(side);
    callback_clock = active->c.now;
    if (retired) {
        put32(active->radio_channel, 4, UINT32_MAX);
        put8(active->radio_channel, 0x2d, 0);
    }
    StoryTalkCall call = {.query = 1, .code = 57, .argc = 1, .known = 1, .arg = {0}};
    TalkResult q = {positive, 200, 2, 400};
    uint64_t token;
    if (bridge_alive(&token))
        radio_poll(memory, (uintptr_t)active->query, token, story_map(active->c.mission), &call,
                   &q);
    else if (positive)
        radio_retire();
    assert(q.type == 2 && q.unused == 200 && q.pad == 400 && (positive || !q.value));
    save_rig();
    return !!q.value;
}

#endif
