/* Sample one game step and advance each subsystem under the room lock. */
static bool is_movie(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t m, d;
    uint32_t mode;
    return GET(campaign->image, 0x4e17a80, m) && GET(m, 8, d) && GET(d, 0x150, mode) && (mode & 1);
}

static void observe_game(uint64_t now) {
    Campaign *campaign = &flight.c;
    TandemRead read = campaign->read;
    campaign->now = flight.sampled = now;
    observe(campaign->image, read, now, &flight.history, &flight.s);
    TandemIdentity *identity = &flight.history.last;
    uint64_t handle = 0;
    uint32_t scene;
    campaign->world = false;
    campaign->guest = NULL;
    campaign->pin = NULL;
    if (flight.s.gate == GATE_INACTIVE && flight.s.positioned && flight.s.mission > 0
        && identity->mission == flight.s.mission && GET(identity->actor, 8, handle)
        && (uint32_t)handle != UINT32_MAX
        && campaign_cell(campaign->image, campaign->read, identity, &scene, campaign->center)) {
        const TandemIdentity *previous = &flight.identity;
        if (flight.unloaded || !previous->world || previous->actor != identity->actor
            || previous->world != identity->world || previous->manager != identity->manager
            || previous->maps != identity->maps || previous->mission != identity->mission
            || previous->replay != identity->replay || previous->physics != identity->physics
            || handle != flight.handle) {
            ++campaign->epoch;
            flight.identity = *identity;
            flight.handle = handle;
            flight.unloaded = false;
            campaign->down = false;
            campaign->kits = 0;
            flight.eligible = 0;
            report("mission.enter", identity->mission, identity->replay, campaign->epoch);
        }
        if (scene != campaign->scene)
            report("mission.cell", campaign->scene, scene, identity->mission);
        campaign->mission = identity->mission;
        campaign->scene = scene;
        campaign->world = true;
        flight.last_map = now;
    } else if (flight.identity.world && !flight.unloaded) {
        /* A brief gap during streaming is not a new attempt. A verified
           loss of the primary or the map owner IS a teardown, even if the
           allocators later reuse all the same addresses. */
        uintptr_t world, manager, actor;
        if ((GET(campaign->image, AC6_WORLD_RVA, world) && !world)
            || (GET(campaign->image, AC6_CHARS_RVA, manager)
                && (!manager
                    || (manager == flight.identity.manager && GET(manager, 0xa5a0, actor)
                        && !actor)))) {
            flight.unloaded = true;
            campaign->down = false;
            campaign->kits = 0;
            report("mission.exit", campaign->mission, campaign->epoch, 0);
            campaign->mission = -1;
            campaign->scene = 0;
        }
    }
    if (locked_out()) {
        campaign->linked = false;
        campaign->synced = false;
        flight.exit_requested = true;
    }
    player_room(campaign);
    player_target(campaign);
    if (!story_simulation(campaign))
        campaign->synced = false;
}

static void action(bool owner) {
    Campaign *campaign = &flight.c;
    campaign->action = 0;
    if (!flight.action)
        return;
    if (campaign->now > flight.pending_until
        || (!campaign->linked && !campaign_turn_back(flight.action))) {
        flight.action = 0;
        return;
    }
    if (!owner)
        return;
    if (campaign->epoch != flight.action_epoch || campaign->peer_epoch != flight.action_peer) {
        flight.action = 0;
        cockpit_note("The mission changed. Check the current request in CO-OP.", 2600);
        return;
    }
    campaign->action = flight.action;
    flight.action = 0;
    report("panel.action", campaign->action, campaign->mission, campaign->peer_mission);
}

static void refresh(uintptr_t step) {
    Campaign *campaign = &flight.c;
    uint64_t now = campaign_millis();
    if (now < flight.heartbeat || now - flight.heartbeat > 950)
        return;
    flight.last_engine = now;
    ++flight.steps;
    observe_game(now);
    campaign->engine = true;
    action(true);
    bool needs_seat = campaign->world && campaign->linked && campaign->synced && flight.world
                      && flight.recovery && flight.story && flight.field;
    bool movie = campaign->world && is_movie(campaign);
    if (movie)
        campaign->synced = false;
    /* Exchange the pilots' actual assemblies before either side asks the
       native factory for a second actor. The story is a separate barrier. */
    assembly_tick(campaign);
    bool prepared = needs_seat && !movie && assembly_ready(campaign);
    bool approved = prepared && story_approved(campaign);
    if (campaign->world && !movie) {
        bool retiring = flight.exit_requested && (!campaign->linked || !campaign->room);
        if (campaign->linked)
            flight.exit_requested = false;
        if (!flight.paired && approved)
            flight.paired = true;
        seat_update(campaign, step, &flight.history, approved && !retiring, retiring);
    }
    if (locked_out() || !campaign->world || movie)
        ++flight.skipped;
    if (!campaign->linked || locked_out())
        campaign->synced = false;
    if (campaign->guest && campaign->synced)
        assembly_sync(campaign);
    if (campaign->linked && campaign->world
        && (!flight.stock || campaign->now - flight.stock >= 110)) {
        unsigned kits = repair_indicator(campaign);
        if (kits != campaign->kits)
            report("pilot.repair", kits ? (int)kits - 1 : -1,
                   campaign->kits ? (int)campaign->kits - 1 : -1, campaign->mission);
        campaign->kits = kits;
        flight.stock = campaign->now;
    }
    recovery_tick(campaign);
    campaign->down = recovery_down();
    if (!movie)
        player_tick(campaign);
    camera_step(campaign);
    camera_view(campaign);
    campaign->cost.queued =
        flight.outgoing.in - flight.outgoing.out + flight.outgoing.head - flight.outgoing.tail;
    campaign->lookout = story_lookout(campaign);
    campaign->cleanup_wait = story_cleanup_wait(campaign);
    campaign->staged = story_staged(campaign);
    campaign->script_output = story_owns_output;
    campaign->motion_hold = story_intermission();
    world_tick(campaign);
    campaign->script_output = NULL;
    launch_tick(campaign);
    recovery_evidence(campaign);
    campaign->motion_hold = false;
    campaign->staged = NULL;
    campaign->lookout = 0;
    campaign->cleanup_wait = 0;
    field_tick(campaign);
    if (!movie) {
        if (campaign->down)
            player_spectator(campaign);
        else
            player_ascent(campaign);
    }
    flight.eligible = (unsigned)needs_seat | ((unsigned)prepared << 1) | ((unsigned)approved << 2)
                      | ((unsigned)!!campaign->guest << 3) | ((unsigned)player_linked() << 4)
                      | ((unsigned)movie << 5);
    /* This runs after every actor update: a retry can replace the world,
       invalidating the actor pointers sampled at the start of this step. */
    story_guarded(campaign, &flight.pending_decision);
    campaign->action = 0;
    campaign->engine = false;
}
