static unsigned issued, observations;

static bool accept_button(const StoryTalkCall *call) {
    assert(call->query && !call->positive && (call->code == 56 || call->code == 325));
    issued++;
    return true;
}

static void inspect_button(const StoryTalkCall *call) {
    assert(call->handle && call->map == key(story_map(4020)) && call->entity == 2100700700
           && call->model == 9980 && call->placement == 99800002);
    if (call->query && call->code == 325)
        assert(call->button == (active->c.mission == 5100 ? 51000050u : 10000010u));
    observations++;
}

static void talk_test(void) {
    observations = issued = 0;
    flight(4020);
    select_rig(1);
    story_talk_handler(inspect_button);
    story_button_handler(accept_button);
    uint64_t handle = talk_owner(active, 510, true);
    assert(!talk_query(325, true) && observations == 1 && !issued);
    assert(!talk_query(325, false) && observations == 2 && !issued);
    put8(active->component, 0x3e, 1);
    assert(talk_query(325, false) && observations == 3 && issued == 1);
    assert(!talk_query(332, false) && observations == 4 && issued == 1);
    talk_step(249, 0);
    talk_step(251, 0);
    assert(observations == 6);
    put64(active->command, 0x28, handle + 1);
    talk_step(249, 0);
    assert(observations == 6);
    talk_owner(active, 511, true);
    assert(!talk_query(56, false) && observations == 7 && issued == 1);
    put8(active->button_row, 0x30, 6);
    assert(talk_query(56, false) && observations == 8 && issued == 2);
    put64(active->query, 0x28, handle + 1);
    assert(!talk_query(56, false) && observations == 8);
    story_talk_handler(NULL);
    story_button_handler(NULL);
    puts("talk: real handles and placement matching, authorized f325/f56 only, f332 observational");
}

static void bind_wing(Fixture *f) {
    uint64_t prefix = UINT64_C(0xffffffff10200000);
    put64(f->actor, 8, prefix);
    put64(f->wing, 8, prefix + 1);
    put64(f->chars, 0x6538, IMAGE + AC6_PLAYER_BUCKET_TYPE);
    put32(f->chars, 0x6540, 2);
    put32(f->chars, 0x6548, 9);
    ptr(f->chars, 0x6550, f->pilots);
    ptr(f->chars, 0xa588, f->directory);
    ptr(f->directory, 16, f->chars + 0x6538);
    ptr(f->pilots[0], 0, f->actor);
    ptr(f->pilots[1], 0, f->wing);
    put64(f->wing, 0, IMAGE + AC6_PLAYER_TYPE);
    ptr(f->wing, 0x10, f->pilots[1]);
    put8(f->wing, 0x3b2, 1);
    ptr(f->wing, 0x320, f->wing_modules);
    ptr(f->wing, 0x4700, f->wing_data);
    ptr(f->wing_data, 0x1368, f->wing_os);
    ptr(f->wing_modules, 0x68, f->wing_body);
    ptr(f->wing_modules, 0x228, f->wing_tune);
    put64(f->wing_tune, 0, IMAGE + 0x38167d0);
    ptr(f->wing_tune, 8, f->wing);
    ptr(f->wing_tune, 0x10, f->wing_os);
    put32(f->wing_os, 40, 1);
    put64(f->wing_body, 0, IMAGE + AC6_PHYSICS_TYPE);
    ptr(f->wing_body, 8, f->wing);
    f->guest.actor = (uintptr_t)f->wing;
    f->guest.handle = prefix + 1;
    f->c.guest = &f->guest;
    f->c.synced = true;
}

static bool probe_pending(const StoryTalkCall *call) {
    return call->code == 325;
}

static void wing_test(void) {
    flight(4020);
    Fixture *f = &rigs[1];
    bind_wing(f);
    talk_owner(f, 510, true);
    spin(3);
    select_rig(1);
    assert(atomic_load(&scan.live) == story.input.token);
    uint64_t token = story.input.token;
    uintptr_t actor = (uintptr_t)f->target, controller = (uintptr_t)f->component;
    story_button_handler(accept_button);
    story_button_probe(probe_pending);
    assert(!f->component[0x3e]); /* primary not in range */
    f->forbidden = true;
    assert(!talk_query(325, false));
    f->forbidden = false;
    put64(f->wing, 8, 4);
    assert(!talk_query(325, false));
    put64(f->wing, 8, f->guest.handle);
    assert(talk_query(325, false) && atomic_load(&scan.active) == token);
    BorrowedReach b;
    assert(
        !borrow_reach(memory, IMAGE, actor, token, clock_ms, &b)); /* ESD hasn't requested a hold */
    talk_step(249, 0);
    put8(f->component, 0x3d, 1);
    assert(!borrow_reach(memory, IMAGE, (uintptr_t)f->wing, token, clock_ms, &b));
    assert(!borrow_reach(memory, IMAGE, actor, token, clock_ms + 200, &b));
    assert(borrow_reach(memory, IMAGE, actor, token, clock_ms, &b));
    assert(f->component[0x3e] && f->component[0x3f] && story_actor_rate(controller + 16) == 50);
    atomic_store(&scan.live, 0);
    atomic_store(&bridge.active, 0);
    restore_reach(&b);
    assert(!f->component[0x3e] && !f->component[0x3f] && !scoped_rate.owner);
    atomic_store(&scan.live, token);
    atomic_store(&bridge.active, token);
    put32(f->wing_os, 40, 2);
    put8(f->component, 0x3f, 1);
    assert(borrow_reach(memory, IMAGE, actor, token, clock_ms, &b));
    assert(story_actor_rate(controller + 16) == 100);
    put8(f->component, 0x3f, 0);
    restore_reach(&b);
    assert(!f->component[0x3e] && !f->component[0x3f] && !scoped_rate.owner);
    assert(!talk_query(332, true) && !atomic_load(&scan.active));
    assert(!borrow_reach(memory, IMAGE, actor, token, clock_ms, &b));
    story_button_handler(NULL);
    story_button_probe(NULL);
    puts("wing Access: actual seat required, scoped actor and rate, primary cache restored on "
         "cancellation");
}
