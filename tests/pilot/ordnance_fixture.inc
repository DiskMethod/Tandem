/* Synthetic interface to the private, compiled shot scanner and queue.
   The original campaign tests still run; only this test TU supplies
   simulated actor stamps. No simulation branch is in the game. */
static uint64_t cy_playing;

void world_wing_origin(const Campaign *ctx, uint32_t code, uint32_t release, int32_t behavior,
                       int32_t projectile, const LaunchMembers *members) {
    REQUIRE(ctx == &c && !ctx->host && members && members->count && code != UINT32_MAX && release
            && behavior > 0 && projectile > 0);
}

static unsigned cy_born;

uint64_t world_launch_order(const Campaign *ctx, uint64_t key, unsigned slot, bool birth) {
    (void)birth;
    if (ctx != &c || key != 0x562b || slot >= 4)
        return 0;
    return cy_playing;
}

void od_birth(const Campaign *ctx, const LaunchView *v, unsigned count, unsigned series,
              bool accepted) {
    REQUIRE(ctx == &c && v && count);
    if (accepted) {
        REQUIRE(series > 0);
        cy_born++;
    }
}

static void cy_attempt(void) {
    new_attempt(false);
    c.report = drop_report;
    c.pin = &pin;
    c.guest = &remote;
    c.synced = true;
    remote.handle = 72;
    put(MANAGER + 0x20, 8, BASE);
    put(MANAGER + 0x28, 8, 0);
    put(MANAGER + 0xb9, 1, 0);
    put(PC + 8, 8, 71);
    put(RC + 8, 8, 72);
    put(NPC + 8, 8, 77);
}

static inline void cy_check_orders(const CShot *pilot, const CShot *npc) {
    const uint64_t label = (UINT64_C(7) << 32) | 678;
    CShot observed = *npc;
    observed.order = label;
    CShot requested = observed;
    requested.target = CS_PARTNER;
    REQUIRE(observed.actor == 0x562b && observed.target == CS_PILOT && cs_valid(&requested));
    CSalvo full = {.version = CS_VERSION, .to = c.epoch, .count = CS_BATCH};
    for (unsigned i = 0; i < CS_BATCH; i++) {
        full.v[i] = requested;
        full.v[i].serial = 10 + i;
    }
    REQUIRE(sizeof full == 1920 && cs_salvo(&full, sizeof full, false, c.epoch));
    REQUIRE(!cs_salvo(&full, sizeof full, true, c.epoch));
    for (size_t z = 0; z < sizeof full; z++)
        REQUIRE(!cs_salvo(&full, z, false, c.epoch));
    full.version--;
    REQUIRE(!cs_salvo(&full, sizeof full, false, c.epoch));
    full.version++;
    CShot invalid = *pilot;
    invalid.order = label;
    REQUIRE(!cs_valid(&invalid));
    invalid = requested;
    invalid.order = 1;
    REQUIRE(!cs_valid(&invalid));
    invalid.order = UINT64_C(7) << 32;
    REQUIRE(!cs_valid(&invalid));
    invalid.order = UINT64_MAX;
    REQUIRE(!cs_valid(&invalid));
    invalid = requested;
    invalid.slot = 4;
    REQUIRE(!cs_valid(&invalid));
    /* Same order and rack, but a different physical ray. Never infer
       a new release; never claim this proves angle or collision. */
    for (unsigned n = 0; n < 16; n++) {
        cy_attempt();
        CShot x = requested;
        for (unsigned k = 0; k < 3; k++)
            x.front[k] = -x.front[k];
        remember(&observed, c.now);
        switch (n) {
            case 0:
                break;
            case 1:
                x.order++;
                break;
            case 2:
                x.order = 0;
                break;
            case 3:
                x.target = CS_PILOT;
                break;
            case 4:
                x.slot--;
                break;
            case 5:
                x.actor ^= UINT64_C(1) << 32;
                break;
            case 6:
                x.node++;
                break;
            case 7:
                x.dummy++;
                break;
            case 8:
                x.hand--;
                break;
            case 9:
                x.bone++;
                break;
            case 10:
                x.flags ^= CS_OFFSET;
                break;
            case 11:
                x.behavior++;
                break;
            case 12:
                x.match++;
                break;
            case 13:
                state.observed[0].revision++;
                break;
            case 14:
                x.origin[1] += 52001;
                break;
            case 15:
                c.now += 191;
                break;
        }
        REQUIRE(predicted(&x, c.now) == (n ? CS_ABSENT : CS_DIFFERENT_RAY));
        REQUIRE(predicted(&x, c.now) == CS_ABSENT);
        REQUIRE(!calls && !projected);
    }
    cy_attempt();
    remember(&observed, c.now);
    CShot other = requested;
    other.order += UINT64_C(1) << 32;
    REQUIRE(predicted(&other, c.now + 1) == CS_ABSENT);
    REQUIRE(predicted(&requested, c.now + 3) == CS_PREDICTED);
    REQUIRE(predicted(&requested, c.now + 4) == CS_ABSENT);

    /* Receipt arrives before the native group. The queue may reserve
       a few scans of an already-playing exact action. The head is never
       submitted twice, even on a duplicate reliable event. */
    enum { NATURAL, DIFFERENT, NO_BIRTH, WRONG, RETIRED, STALE, UNREAD, REVISION, INTERRUPT, END };

    for (unsigned n = 0; n < END; n++) {
        cy_attempt();
        cy_playing = label;
        CSalvo f = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {requested}};
        if (n == DIFFERENT)
            for (unsigned k = 0; k < 3; k++)
                f.v[0].front[k] = -f.v[0].front[k];
        if (n == WRONG)
            cy_playing++;
        if (n == RETIRED)
            cy_playing = 0;
        uint64_t due = c.now + 24;
        REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), due));
        REQUIRE(launch_receive(&c, CP_LAUNCH, &f, cs_bytes(1), due) && state.n == 1);
        if (n == UNREAD)
            state.queue[0].deferred = true;
        c.now = due + (n == STALE ? 20 : 0);
        launch_tick(&c);
        bool waited =
            n == NATURAL || n == DIFFERENT || n == NO_BIRTH || n == REVISION || n == INTERRUPT;
        REQUIRE(state.checked_next == waited && state.n == waited && calls == !waited);
        if (!waited)
            continue;
        launch_tick(&c);
        REQUIRE(!calls && state.n == 1);
        if (n == NATURAL || n == DIFFERENT) {
            group(0, 77, 0x18001, 1, true);
            put(MANAGER + 0x28, 8, BASE);
        }
        if (n == REVISION)
            state.queue[0].revision++;
        if (n == INTERRUPT)
            put(MANAGER + 0xb9, 1, 1);
        c.now += 17;
        launch_tick(&c);
        if (n == NO_BIRTH) {
            REQUIRE(state.n == 1 && !calls);
            c.now += 17;
            launch_tick(&c);
            REQUIRE(state.n == 1 && !calls);
            c.now += 2;
            launch_tick(&c);
        }
        REQUIRE(!state.n && calls == (n == NO_BIRTH));
        REQUIRE(state.collapsed == (n == NATURAL || n == DIFFERENT));
        REQUIRE(state.arrived_next == state.collapsed && state.diverged == (n == DIFFERENT));
        REQUIRE(!projected);
        c.now += 17;
        launch_tick(&c);
        REQUIRE(!state.n && calls == (n == NO_BIRTH));
        if (n == NO_BIRTH) {
            mature(1, 0x4001, 5);
            c.now += 17;
            launch_tick(&c);
            REQUIRE(projected == 1 && receipt.order == label);
        }
    }
    cy_playing = 0;
    cy_attempt();
    cy_attempt();
    cy_playing = 0;
    CSalvo delayed = {.version = CS_VERSION, .to = c.epoch, .count = 1, .v = {requested}};
    REQUIRE(launch_receive(&c, CP_LAUNCH, &delayed, cs_bytes(1), c.now + 25));
    clock_result = CUT_WAIT;
    c.now += 26;
    launch_tick(&c);
    REQUIRE(state.n == 1 && !calls && state.waiting == 1);
    clock_result = CUT_READY;
    c.now += 12;
    launch_tick(&c);
    REQUIRE(!state.n && calls == 1 && state.reached == 1);
    REQUIRE(launch_receive(&c, CP_LAUNCH, &delayed, cs_bytes(1), c.now + 25) && !state.n);
    puts("Ordnance: complete 1920-byte batch, truncations, causal deferral and one submission.");
}
