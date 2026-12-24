/* The CPU fixtures cover construction, native deduplication and mapped
   f312 semantics. These checks cover explicit starts, incomplete/stale
   reads and both peers' behavior using the runtime reader and worker. */
static uint64_t enqueue_milestone(unsigned side, unsigned index) {
    select_rig(side);
    uint64_t token = story.input.token;
    const Area *a = story_map(active->c.mission);
    const SequenceArea *s = sequence_area(a);
    const MilestoneRule *r = &milestones[milestone_span(a)->first + index];
    uint8_t *mgr = active->talks, *cmd = active->command, *query = active->query,
            *row = active->geom_cell;
    uintptr_t owner = (uintptr_t)cmd;
    uint16_t id = (uint16_t)active->c.mission;
    put64(cmd, 0, IMAGE + 0x3b84108);
    ptr(cmd, 8, mgr);
    put32(cmd, 0x18, s->script);
    put32(cmd, 0x1c, id);
    put64(query, 0, IMAGE + 0x3b82e10);
    ptr(query, 8, mgr);
    put32(query, 0x10, s->script);
    put32(query, 0x14, id);
    ptr(mgr, 0x40, query);
    ptr(mgr, 0x48, cmd);
    put32(mgr, 0x50, s->script);
    put32(mgr, 0x54, id);
    put32(mgr, 0x74, key(a));
    assert(mission_source(memory, IMAGE, id, owner, false));
    assert(mission_source(memory, IMAGE, id, (uintptr_t)query, true));
    put32(query, 0x14, id + 1);
    assert(!mission_source(memory, IMAGE, id, (uintptr_t)query, true));
    put32(query, 0x14, id);
    ptr(mgr, 0x90, row);
    ptr(mgr, 0x98, row);
    ptr(mgr, 0xa0, row + 96);
    StoryTalkCall call = {.code = r->command, .known = 3, .argc = 2, .arg = {r->slot, r->event}};
    MilestoneIntent offer = milestone_start(memory, a, token, owner, &call);
    assert(offer.token == token && offer.rule == r && offer.index == index);
    call.arg[0]++;
    call.arg[1]--;
    assert(!milestone_start(memory, a, token, owner, &call).token); /* same sum, wrong start */
    call.arg[0]--;
    call.arg[1]++;
    call.code = r->command == 214 ? 215 : 214;
    assert(!milestone_start(memory, a, token, owner, &call).token);
    call.code = r->command;
    call.known = 2;
    assert(!milestone_start(memory, a, token, owner, &call).token);
    MilestoneNode *node = &bridge.milestones.row[index];
    uint64_t old = node->scope;
    milestone_registered(memory, a, owner, &offer); /* no new enqueue */
    assert(node->scope == old);
    put32(row, 0, r->slot);
    put32(row, 4, story_map_base(a) + r->event);
    put8(row, 8, 1);
    ptr(mgr, 0x98, row + 32);
    milestone_registered(memory, a, owner, &offer);
    put8(row, 8, 0);
    ptr(mgr, 0x98, row + 64);
    milestone_registered(memory, a, owner, &offer);
    assert(node->scope == old);
    ptr(mgr, 0x98, row + 32);
    milestone_registered(memory, a, owner, &offer);
    uint64_t stamp = node->scope;
    assert((stamp != old || !(old & 255)) && stamp >> 8 == token);
    save_rig();
    return stamp;
}

static bool poll_milestone(unsigned side, unsigned index, bool positive) {
    select_rig(side);
    MilestoneNode *n = &bridge.milestones.row[index];
    TalkResult q = {positive, 23, 2, 77};
    milestone_poll(n, (uintptr_t)active->talks + 1, story.input.token, active->c.now, &q);
    assert(q.value == positive);
    milestone_poll(n, (uintptr_t)active->talks, story.input.token, active->c.now, &q);
    assert(q.type == 2 && q.unused == 23 && q.pad == 77 && (positive || !q.value));
    save_rig();
    return !!q.value;
}

static void milestone_wait(unsigned index) {
    for (unsigned side = 0; side < 2; side++) {
        enqueue_milestone(side, index);
        assert(!poll_milestone(side, index, false));
    }
    for (int j = 0; j < 3; j++) {
        cycle(0, 0);
        assert(!poll_milestone(0, index, false) && !poll_milestone(1, index, false));
    }
    for (unsigned side = 0; side < 2; side++) {
        MilestoneNode *n = &rigs[side].mail.milestones.row[index];
        assert(n->invite && n->invite == n->scope);
    }
}

static void milestone_test(void) {
    unsigned tested = 0, registered = 0, shared = 0, areas_seen = 0;
    for (unsigned j = 0; j < AREAS; j++) {
        const MilestoneSpan *s = milestone_span(&areas[j]);
        assert(s && s->count <= MS_LIMIT);
        if (!s->count)
            continue;
        areas_seen++;
        for (unsigned i = 0; i < CONTRACTS; i++) {
            if (contracts[i].area == j) {
                moment_live(contracts[i].id);
                break;
            }
        }
        MilestoneWire corrupt = {0};
        corrupt.row[s->count].phase = MS_POLL;
        corrupt.row[s->count].ordinal = 1;
        assert(!milestone_valid(&areas[j], &corrupt));
        for (unsigned i = 0; i < s->count; i++) {
            const MilestoneRule *r = &milestones[s->first + i];
            assert(milestone_index(s, r->event + r->slot) == (int)i);
            unsigned first = tested % 2, second = !first;
            milestone_wait(i);
            assert(!poll_milestone(first, i, true));
            spin(1);
            assert(!poll_milestone(first, i, true) && !poll_milestone(second, i, false));
            assert(!poll_milestone(second, i, true));
            spin(4);
            assert(poll_milestone(second, i, true) && poll_milestone(first, i, true));
            assert(!poll_milestone(first, i, false));
            cycle(0, 0);
            for (unsigned pilot = 0; pilot < 2; pilot++)
                assert(rigs[pilot].out.milestones.row[i].phase == MS_SHARED);
            registered += r->command == 214;
            shared += r->command == 215;
            tested++;
        }
    }
    assert(tested == 416 && registered == 353 && shared == 63 && areas_seen == 49);
    moment_live(2010);
    milestone_wait(0);
    assert(!poll_milestone(0, 0, true));
    /* Negative after a positive was held: the agreement cannot recreate it. */
    assert(!poll_milestone(0, 0, false));
    spin(2);
    assert(!poll_milestone(0, 0, false) && poll_milestone(0, 0, true));
    assert((rigs[0].mail.milestones.row[0].finished & 255) == MS_WITHDRAWN);
    /* No old permission survives a fresh append or a mismatching ordinal. */
    enqueue_milestone(0, 0);
    assert(!poll_milestone(0, 0, false));
    spin(2);
    assert(poll_milestone(0, 0, true));
    assert((rigs[0].mail.milestones.row[0].finished & 255) == MS_UNPAIRED);
    moment_live(2010);
    milestone_wait(0);
    for (unsigned i = 0; i < 17; i++) {
        assert(!poll_milestone(0, 0, true) && !poll_milestone(1, 0, false));
        cycle(0, 0);
    }
    assert(poll_milestone(0, 0, true) && !poll_milestone(1, 0, false));
    assert((rigs[0].mail.milestones.row[0].finished & 255) == MS_TIMEOUT);
    moment_live(2010);
    enqueue_milestone(0, 0);
    assert(poll_milestone(0, 0, true)); /* already set at first read */
    assert((rigs[0].mail.milestones.row[0].finished & 255) == MS_SKIPPED);
    moment_live(2010);
    milestone_wait(0);
    rigs[1].c.synced = false;
    spin(1);
    assert(poll_milestone(1, 0, true));
    moment_live(2010);
    milestone_wait(0);
    assert(!poll_milestone(0, 0, true));
    cycle(CAMPAIGN_DECLINE, 0);
    assert(poll_milestone(0, 0, true));
    moment_live(2010);
    milestone_wait(0);
    select_rig(0);
    MilestoneNode *n = &bridge.milestones.row[0];
    n->scope = (story.input.token << 8) | 255;
    save_rig();
    assert(!(enqueue_milestone(0, 0) & 255));
    assert(!(enqueue_milestone(0, 0) & 255));
    assert(poll_milestone(0, 0, true));
    puts("ESD gates: 416/416 unique handoffs across 49 areas, both lead orders, wrong start/owner, "
         "stale grant, retraction and bounded fallback");
}
