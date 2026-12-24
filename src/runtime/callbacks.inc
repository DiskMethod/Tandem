/* Game and menu update boundaries. Keep disk and Steam waits outside these callbacks. */
enum { LIST_STEP = 0x39c4da8, LIST_UPDATE = 0x1029980 };

static void game_update(uintptr_t step, uintptr_t context) {
    ((Step)(flight.c.image + GUEST_STEP_UPDATE))(step, context);
    if (!step || !context)
        return;
    if (!TryAcquireSRWLockExclusive(&guard)) {
        atomic_fetch_add(&flight.missed, 1);
        return;
    }
    if (flight.installed && flight.ready) {
        LARGE_INTEGER start = {0}, done = {0};
        QueryPerformanceCounter(&start);
        refresh(step);
        QueryPerformanceCounter(&done);
        pace_update((uint64_t)start.QuadPart, (uint64_t)done.QuadPart);
    }
    ReleaseSRWLockExclusive(&guard);
}

bool pair_owns_update(uintptr_t image, TandemRead read) {
    uintptr_t actual;
    return flight.installed && flight.c.image == image && GET(image, GUEST_STEP_TABLE, actual)
           && actual == (uintptr_t)game_update;
}

static void list_update(uintptr_t view, float dt, uintptr_t controls) {
    ((Menu)(flight.c.image + LIST_UPDATE))(view, dt, controls);
    if (!view || !TryAcquireSRWLockExclusive(&guard))
        return;
    Campaign *campaign = &flight.c;
    uint64_t now = campaign_millis();
    uintptr_t vt;
    TandemRead read = campaign->read;
    if (flight.ready && flight.menu && GET(view, 0, vt) && vt == campaign->image + 0x39c4d08
        && now >= flight.heartbeat && now - flight.heartbeat < 950) {
        flight.last_menu = now;
        observe_game(now);
        action(true);
        campaign->mission_view = view;
        story_guarded(campaign, &flight.pending_decision);
        campaign->mission_view = 0;
        campaign->action = 0;
    }
    ReleaseSRWLockExclusive(&guard);
}

/* CSMenuMan keeps updating through AC6 pause. Consume a local, one-shot
   return on this game callback, never the network/transport worker.
   If busy, let the next real update try; never block or re-enter. */
static void after_menu(uintptr_t image, TandemRead read, uintptr_t root) {
    ac_menu_end();
    if (!story_retire_pending() || !TryAcquireSRWLockExclusive(&guard))
        return;
    uint64_t now = campaign_millis();
    if (flight.ready && flight.story && flight.c.image == image && flight.c.read == read
        && now >= flight.heartbeat && now - flight.heartbeat < 800 && now >= flight.sampled
        && now - flight.sampled < 450) {
        Campaign here = flight.c;
        here.engine = true;
        here.now = now;
        story_retire_menu(&here, root);
    }
    ReleaseSRWLockExclusive(&guard);
}

static void registration(void) {
    Campaign *campaign = &flight.c;
    uintptr_t image = campaign->image, v[4];
    TandemRead read = campaign->read;
    uint64_t h;
    unsigned before = flight.registrations;
    if (!flight.installed && GET(image, GUEST_STEP_TABLE, v) && v[0] == image + GUEST_STEP_UPDATE
        && v[1] == image + GUEST_LABEL && v[2] == image + GUEST_STEP_FINISH
        && v[3] == image + GUEST_FINISH_LABEL && GET(image, GUEST_STEP_UPDATE, h)
        && h == 0xc74830ec83485740ULL)
        flight.installed =
            campaign_slot(image, GUEST_STEP_TABLE, GUEST_STEP_UPDATE, (void *)game_update, true);
    if (!flight.menu && GET(image, LIST_UPDATE, h) && h == 0x5641575655c48b48ULL
        && GET(image, LIST_STEP - 8, v) && v[0] == image + 0xd27cf0 && v[1] == image + LIST_UPDATE
        && v[2] == image + 0xc870f0)
        flight.menu = campaign_slot(image, LIST_STEP, LIST_UPDATE, (void *)list_update, true);
    if (!flight.world && (flight.world = world_install(image, read)))
        report("runtime.director", world_director_available(), 0, 0);
    if (!flight.recovery)
        flight.recovery = recovery_install(image, read);
    if (!camera_available() && camera_install(image, read))
        report("pilot.lens", 1, 0, 0);
    if (!flight.story)
        flight.story = story_install(image, read);
    if (flight.story && !flight.field && (flight.field = field_install(image, read)))
        report("field.ready", 1, 0, 0);
    if (!flight.panel)
        flight.panel = display_install(image, read);
    if (!flight.focus && (flight.focus = cockpit_install(image, read)))
        report("panel.focus", 1, 0, 0);
    flight.registrations = !!flight.installed | ((unsigned)flight.menu << 1)
                           | ((unsigned)flight.world << 2) | ((unsigned)flight.panel << 3)
                           | ((unsigned)flight.recovery << 4) | ((unsigned)flight.story << 5);
    if (before != flight.registrations)
        report("runtime.bind", flight.registrations, display_error(), 0);
}
