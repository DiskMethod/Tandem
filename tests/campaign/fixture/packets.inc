static void wire_test(void) {
    flight(2010);
    select_rig(0);
    StoryFrame f = rigs[1].out;
    f.seq += 100;
    assert(!story_receive(&active->c, 65, &f, sizeof f));
    assert(!story_receive(&active->c, 64, &f, sizeof f - 1));
    assert(!story_receive(&active->c, 64, NULL, sizeof f));
#define BAD(field, value)                                     \
    do {                                                      \
        StoryFrame g = f;                                     \
        g.field = (value);                                    \
        assert(!story_receive(&active->c, 64, &g, sizeof g)); \
    } while (0)
    BAD(room, f.room + 1);
    BAD(host, 1);
    BAD(mode, 9);
    BAD(hit[MAX_INPUTS - 1], 1);
    BAD(cycle, 10001);
    BAD(live, 9001);
    BAD(menu_mask, UINT64_MAX);
    BAD(on[0], UINT64_MAX);
    BAD(marker, 911);
    BAD(table, 0);
    BAD(plan.stage, PLAN_RELEASED);
    BAD(answer, 1);
    BAD(scene, 1000);
    BAD(clip, 1);
    BAD(skip, 5);
    BAD(duo.state, 100);
    BAD(duo.ticket, 0);
    BAD(duo.activity, 255);
    BAD(pause, 1);
    BAD(opened, 1);
    BAD(route_veto, 1);
    BAD(route_veto, 2);
    BAD(duo.armed, 1);
    BAD(duo.armed, 2);
#undef BAD
    assert(story_receive(&active->c, 64, &f, sizeof f));
    assert(!story_receive(&active->c, 64, &f, sizeof f));
    active->c.linked = false;
    story_tick(&active->c);
    assert(!story_approved(&active->c) && !bridge.active && !bridge.armed);
    puts("wire: malformed, unknown, duplicate, role, room, flags, map and disconnect");
}
