/* Integrated two-endpoint KO test. Run the real story, vital, camera and
   landing logic in the same order as the engine. Double only game-owned
   objects, the local frame clock, engine calls and packets. No Steam,
   real display, game memory, launcher or save access. */
#include "runtime/context.h"

typedef struct {
    uint8_t body[0x600], actor[0x4800], ctrl[0x200], modules[0xb0], data[0x400], damage[16];
} TestPilot;

typedef struct {
    TestPilot ac[2];
    uint8_t enemy[16], hit[0x300], candidate[32], camera[0x40];
    _Alignas(16) uint8_t lens[0x180];
    GuestSeat pin;
    bool level_floor;
    uint8_t terrain[0x80], map[0x20], space[0x28], method[0x150];
} TestPilotScene;

static bool pilot_floor_read(uintptr_t p, void *out);
#define TANDEM_PILOT_SCENE
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/loading.h"
#include "tests/campaign/fixture/result.h"
#include "tests/campaign/fixture/unseat.h"
#include "tests/campaign/interactions/launch_pad.inc"
#include "pilot/combat/damage.c"

void launch_price(const Campaign *ctx, const LaunchImpact *hit, unsigned id) {
    (void)ctx;
    (void)hit;
    (void)id;
}

#define scope(c) optics_scope(c)
#include "pilot/camera/spectator.c"
#undef scope
#define TERRAIN_TEST
#define current(c, a, p, x) current_foot(c, a, p, x)
#include "pilot/combat/revival.c"
#undef current

static bool pilot_floor_read(uintptr_t p, void *out) {
    if (!active->scene.level_floor)
        return false;
    if (p == IMAGE + LAND_MAP) {
        put64(out, 0, (uintptr_t)active->scene.terrain);
        return true;
    }
    for (unsigned j = 0; j < sizeof land_abi / sizeof *land_abi; j++)
        if (p == IMAGE + land_abi[j].at) {
            put64(out, 0, land_abi[j].word);
            return true;
        }
    return false;
}

static uint8_t test_land_trace(uintptr_t world, uint32_t mask, const LandVector *pos,
                               const LandVector *delta, uintptr_t filter, LandVector *result,
                               LandVector *normal, uint32_t *surface, uint32_t *material,
                               float *frac, uint8_t *more) {
    assert(active->scene.level_floor && world == (uintptr_t)active->scene.map && mask == LAND_MASK
           && !filter && surface && material && !frac && !more);
    if (pos->y + delta->y >= 0.f)
        return 0;
    *result = (LandVector){pos->x, 0, pos->z, 1};
    *normal = (LandVector){0, 1, 0, 0};
    return 1;
}

/* Each update owns one simulated pilot. Keep pointers and lens history local. Aggregate counters
 * are not votes. */
#define BANK(x) unsigned char x[sizeof(x)]

typedef struct {
    BANK(life);
    BANK(lease);
    BANK(local_ko);
    BANK(stamp);
    BANK(knocked);
    BANK(settled);
    BANK(ap_sample);
    BANK(arrival);
    BANK(placement);
    BANK(optics);
    BANK(borrow);
    BANK(slate);
    BANK(hud);
    CBeacon echo;
    CPose pose;
    ViewSample view;
    uint64_t pose_epoch;
    unsigned seq, normal, idle, placements, restores, kos, checkpoints, waits, losses;
    bool beacon, camera;
} Endpoint;

#undef BANK
static Endpoint endpoints[2], *here;

static void lens_step(uintptr_t step, uintptr_t ctx) {
    assert(step && ctx);
    ViewPose v = {.v = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {8, 15, -22, 1}}};
    for (unsigned j = 0; j < 3; j++)
        v.v[3][j] += active->state.xyz1000[j] * .001f;
    memcpy(active->scene.lens + 16, &v, sizeof(v));
}

static void choose_endpoint(unsigned i) {
    select_rig(i);
    here = &endpoints[i];
#define LOAD(x) memcpy(&x, here->x, sizeof(x))
    LOAD(life);
    LOAD(lease);
    LOAD(local_ko);
    LOAD(stamp);
    LOAD(knocked);
    LOAD(settled);
    LOAD(ap_sample);
    LOAD(arrival);
    LOAD(placement);
    LOAD(optics);
    LOAD(borrow);
    LOAD(slate);
    LOAD(hud);
#undef LOAD
    atomic_flag_clear(&optics.sync);
    atomic_flag_clear(&hud.lock);
    optics.image = IMAGE;
    optics.read = memory;
    optics.installed = true;
    optics.original = lens_step;
}

static void save_endpoint(void) {
#define SAVE(x) memcpy(here->x, &x, sizeof(x))
    SAVE(life);
    SAVE(lease);
    SAVE(local_ko);
    SAVE(stamp);
    SAVE(knocked);
    SAVE(settled);
    SAVE(ap_sample);
    SAVE(arrival);
    SAVE(placement);
    SAVE(optics);
    SAVE(borrow);
    SAVE(slate);
    SAVE(hud);
#undef SAVE
    save_rig();
}

static bool local_send(uint16_t type, const void *data, size_t n, bool reliable) {
    if (type == STORY_PACKET)
        return send_frame(type, data, n, reliable);
    if (type == CP_RECOVERY) {
        assert(n == sizeof(CBeacon));
        memcpy(&here->echo, data, n);
        assert(cr_valid(&here->echo));
        here->beacon = true;
        return true;
    }
    assert(type == CP_CAMERA && n == sizeof(ViewSample) && !reliable);
    memcpy(&here->view, data, n);
    here->camera = true;
    return true;
}

static void count_event(const char *s, int64_t a, int64_t b, int64_t d) {
    if (!strcmp(s, "pilot.down"))
        here->kos++;
    if (!strcmp(s, "pilot.checkpoint"))
        here->checkpoints++;
    if (!strcmp(s, "pilot.rally-wait")) {
        assert(a == 2010 && b == 910 && d == 1);
        here->waits++;
    }
}

static uint32_t ap(TestPilot *p) {
    uint32_t x;
    memcpy(&x, p->data + 0x278, 4);
    return x;
}

static void hit(uintptr_t damage, uintptr_t source, uintptr_t result) {
    TestPilot *p = &active->scene.ac[0];
    assert(damage == (uintptr_t)p->damage && source == (uintptr_t)active->scene.enemy
           && result == (uintptr_t)active->scene.hit && p->data[0x384] == 4);
    uint32_t n;
    memcpy(&n, active->scene.hit + 0x248, 4);
    put32(p->data, 0x278, n >= ap(p) ? 1 : ap(p) - n);
}

static void minimum(uintptr_t actor, int32_t n) {
    TestPilot *p = &active->scene.ac[0];
    assert((n == 1 || n == -1) && actor == (uintptr_t)p->actor);
    put8(p->data, 0x384, n == 1 ? 4 : 0);
    put32(p->data, 0x2c4, n == 1 ? 1 : 0);
}

static void repair(uintptr_t address, int32_t n, uint8_t mode) {
    assert(!mode && n >= 0 && n <= 9000);
    if (!n) {
        assert(address == (uintptr_t)active->scene.ac[0].data && ap(&active->scene.ac[0]) == 1);
        assert(story.me.defeat == story.peer.knockout && story.peer.defeat == story.me.knockout);
        here->losses++;
    } else if (address == (uintptr_t)active->scene.ac[0].data)
        here->restores++;
    else
        assert(address == (uintptr_t)active->scene.ac[1].data);
    put32((void *)address, 0x278, (unsigned)n);
}

static uint8_t available(uintptr_t target) {
    assert(target == (uintptr_t)active->scene.candidate);
    return 1;
}

static void neutral(uintptr_t ctrl, float dt) {
    assert(ctrl == (uintptr_t)active->scene.ac[0].ctrl && dt > 0);
    here->idle++;
}

static void normal(uintptr_t ctrl, float dt) {
    assert(ctrl == (uintptr_t)active->scene.ac[0].ctrl && dt > 0);
    here->normal++;
}

static void clear_input(uintptr_t ctrl) {
    assert(ctrl == (uintptr_t)active->scene.ac[0].ctrl);
}

uint64_t campaign_millis(void) {
    return clock_ms;
}

bool cockpit_editing(void) {
    return false;
}

bool player_linked(void) {
    return active->c.guest != NULL;
}

bool world_rival(uintptr_t d, uintptr_t s) {
    (void)d;
    (void)s;
    return false;
}

bool assembly_protected(uintptr_t image, TandemRead read, uintptr_t actor) {
    assert(image == IMAGE && read == memory && actor);
    return false;
}

bool world_impact(const Campaign *c, bool wing, WingImpact *out) {
    (void)c;
    (void)wing;
    (void)out;
    return false;
}

bool world_valid_impact(const WingImpact *p) {
    (void)p;
    return false;
}

bool world_restore_impact(const Campaign *c, const WingImpact *p) {
    (void)c;
    (void)p;
    return false;
}

bool actor_position(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t *body,
                    int32_t out[3]) {
    assert(image == IMAGE && read == memory);
    unsigned i = actor != (uintptr_t)active->scene.ac[0].actor;
    assert(actor == (uintptr_t)active->scene.ac[i].actor);
    *body = (uintptr_t)active->scene.ac[i].body;
    memcpy(out, i ? active->state.candidate_xyz : active->state.xyz1000, 12);
    return true;
}

bool campaign_cell(uintptr_t image, TandemRead read, const TandemIdentity *pilot, uint32_t *scene,
                   float *center) {
    assert(image == IMAGE && read == memory && pilot == &active->pilot);
    *scene = active->c.scene;
    memcpy(center, active->c.center, 12);
    return true;
}

bool guest_pair_valid(uintptr_t image, TandemRead read, const TandemIdentity *pilot,
                      const GuestSeat *p) {
    return image == IMAGE && read == memory && pilot == &active->pilot && p == active->c.pin;
}

bool guest_movie_active(uintptr_t image, TandemRead read, const GuestSeat *p) {
    assert(image == IMAGE && read == memory && p == active->c.pin);
    return false;
}

bool world_open_space(const Campaign *c, const int32_t point[3]) {
    return c == &active->c && (active->scene.level_floor || point[0] == 0);
}

bool ground_read(uintptr_t image, TandemRead read, uintptr_t actor, GroundState *out) {
    assert(image == IMAGE && read == memory);
    out->actor = actor;
    return true;
}

bool ground_rest(const GroundState *f) {
    return f->actor != 0;
}

bool ground_moving(const GroundState *f) {
    (void)f;
    return false;
}

static void relocate(uintptr_t actor, const float *p) {
    if (active->scene.level_floor) {
        assert(actor == active->pilot.actor && active->c.down && !active->c.peer_down
               && !story_recovery(&active->c) && ap(&active->scene.ac[0]) == 1 && camera_following()
               && p[0] >= 18.f && p[0] < 42.f);
        ++here->placements;
        for (unsigned i = 0; i < 3; ++i)
            active->state.xyz1000[i] = (int32_t)lroundf(1000 * p[i]);
        return;
    }
    assert(actor == active->pilot.actor && active->c.down && !active->c.peer_down
           && story_recovery(&active->c) == 910 && p[0] == 0 && p[1] == 0 && p[2] == 0);
    ++here->placements;
    memset(active->state.xyz1000, 0, 12);
}

bool guest_bind(uintptr_t image, TandemRead read, GuestABI *v) {
    assert(image == IMAGE && read == memory);
    v->position_guest = relocate;
    return true;
}

static void setup_actors(Fixture *f) {
    for (unsigned j = 0; j < 2; j++) {
        TestPilot *p = &f->scene.ac[j];
        put64(p->actor, 0, IMAGE + AC6_PLAYER_TYPE);
        put64(p->actor, 8, 101 + j);
        ptr(p->actor, 0x320, p->modules);
        ptr(p->modules, 0, p->data);
        ptr(p->modules, 0xa0, p->damage);
        put64(p->damage, 0, IMAGE + 0x3816528);
        ptr(p->damage, 8, p->actor);
        put64(p->data, 0, IMAGE + VITAL_TYPE);
        ptr(p->data, 8, p->actor);
        put32(p->data, 0x278, 9000);
        put32(p->data, 0x27c, 9000);
        put32(p->data, 0x280, 9000);
        ptr(p->actor, 0x4710, p->ctrl);
        put64(p->ctrl, 0, IMAGE + (j ? AC6_NETWORK_CONTROLLER : 0x37e0688));
        ptr(p->ctrl, 0x170, p->actor);
        put64(p->body, 0, IMAGE + AC6_PHYSICS_TYPE);
        ptr(p->body, 8, p->actor);
        put32(p->body, 0x564, 0x40800000);
        put32(p->body, 0x570, 0x40800000);
    }
    TestPilot *a = &f->scene.ac[0], *b = &f->scene.ac[1];
    ptr(f->scene.terrain, 0x78, f->scene.map);
    ptr(f->scene.map, 0x10, f->scene.space);
    ptr(f->scene.space, 0x20, f->scene.method);
    put64(f->scene.method, 0x148, IMAGE + 0x12345);
    f->pilot.actor = (uintptr_t)a->actor;
    f->pilot.physics = (uintptr_t)a->body;
    ptr(f->chars, 0xa5a0, a->actor);
    f->scene.pin = (GuestSeat){.actor = f->pilot.actor,
                               .physics = f->pilot.physics,
                               .local_handle = 101,
                               .session = (uintptr_t)f->session};
    f->guest = (CandidateIdentity){
        .actor = (uintptr_t)b->actor,
        .physics = (uintptr_t)b->body,
        .handle = 102,
        .controller = {.control = (uintptr_t)b->ctrl, .local_effective = (uintptr_t)a->ctrl}};
    put64(f->scene.camera, 0, IMAGE + CC_CAMERA);
    ptr(f->scene.camera, 8, f->scene.lens);
    put32(f->scene.camera, 0x28, 1);
    put64(f->scene.lens, 0, IMAGE + CC_LENS);
    put64(f->scene.candidate, 0, IMAGE + AI_CHR);
}

static void engine_step(unsigned i) {
    choose_endpoint(i);
    Fixture *other = &rigs[!i];
    Endpoint *remote = &endpoints[!i];
    Campaign *c = &active->c;
    c->now = clock_ms;
    c->peer_epoch = other->c.epoch;
    c->peer_mission = other->c.mission;
    c->peer_scene = other->c.scene;
    c->action = 0;
    if (other->fresh) {
        assert(story_receive(c, STORY_PACKET, &other->out, sizeof(other->out)));
        other->fresh = false;
    }
    c->engine = c->world && !atomic_load(&control.waiting);
    c->synced = c->engine && other->c.world && c->scene == c->peer_scene && story_approved(c)
                && remote->pose_epoch == c->peer_epoch;
    c->guest = c->synced ? &active->guest : NULL;
    c->pin = c->synced ? &active->scene.pin : NULL;
    c->peer_down = false;
    c->watch_contact = c->synced && c->down && story_watch_live(c);
    if (c->synced) {
        memcpy(c->peer_xyz, other->state.xyz1000, 12);
        memcpy(active->state.candidate_xyz, c->peer_xyz, 12);
        c->peer_down = (remote->pose.flags & CP_DOWN) != 0;
        recovery_peer(&remote->pose, c->now);
        if (remote->beacon && remote->echo.to == c->epoch && remote->echo.epoch == c->peer_epoch)
            assert(recovery_receive(c, CP_RECOVERY, &remote->echo, sizeof(remote->echo)));
        if (remote->camera && remote->view.to == c->epoch) {
            TcHead h = {.kind = CP_CAMERA, .bytes = sizeof(ViewSample)};
            assert(camera_receive(c, &h, &remote->view, c->now + 30));
        }
    }
    remote->beacon = remote->camera = false;
    if (c->engine) {
        recovery_tick(c);
        c->down = recovery_down();
        recovery_evidence(c);
        here->pose = (CPose){.q = {0, 0, 0, 32767},
                             .clock = ++here->seq,
                             .flags = CP_HERE | (c->guest ? CP_VISITOR : 0)};
        recovery_vitals(c, &here->pose);
        here->pose_epoch = c->epoch;
        assert(cp_valid(&here->pose));
        camera_step(c);
        camera_update(1, 1);
        if (c->down)
            player_spectator(c);
    }
    story_tick(c);
    manage_menu(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root, &owned, c->now);
    save_endpoint();
}

static void run_pair(unsigned ms) {
    for (unsigned n = 0; n < ms; n += 20) {
        clock_ms += 20;
        engine_step(0);
        engine_step(1);
    }
}

static unsigned hazard;

static uint32_t debit_admit(uintptr_t actor, uint8_t mode) {
    assert(actor == (uintptr_t)active->scene.ac[0].actor && !mode);
    return 0;
}

static void debit_apply(uintptr_t address, int32_t delta, uint8_t mode, uint8_t option) {
    TestPilot *p = &active->scene.ac[0];
    assert(address == (uintptr_t)p->data && !mode && !option && delta < 0
           && (int32_t)ap(p) + delta == 1);
    put32(p->data, 0x278, 1);
}

static void hit_pilot(unsigned i) {
    choose_endpoint(i);
    TestPilotScene *s = &active->scene;
    if (hazard) {
        uint32_t route[] = {0x877e11, 0x874ded, 0x869a5a, 0x86b51a};
        put64(s->hit, 0, IMAGE + CR_CONSUMER);
        put64(s->hit, 0x30, IMAGE + route[hazard - 1]);
        assert(debit_check((uintptr_t)s->ac[0].actor, 0, -10000, (uintptr_t)s->hit) == 1);
    } else {
        put32(s->hit, 0x248, 10000);
        assert(
            recovery_contact((uintptr_t)s->ac[0].damage, (uintptr_t)s->enemy, (uintptr_t)s->hit));
    }
    assert(ap(&s->ac[0]) == 1 && !s->ac[0].data[0x384]);
    save_endpoint();
}

static void check_pilot(unsigned i, bool disabled, bool peer_disabled) {
    choose_endpoint(i);
    TestPilotScene *s = &active->scene;
    assert(active->c.down == disabled && recovery_down() == disabled);
    unsigned n = here->normal, k = here->idle;
    controls((uintptr_t)s->ac[0].ctrl, .02f);
    assert(here->idle == k + disabled && here->normal == n + !disabled);
    put64(s->candidate, 8, 101);
    assert(available_target((uintptr_t)s->candidate) != disabled);
    if (active->c.guest) {
        put64(s->candidate, 8, 102);
        assert(available_target((uintptr_t)s->candidate) != peer_disabled);
    }
    save_endpoint();
}

static void fly(unsigned dead, unsigned mode) {
    unsigned survivor = !dead;
    reset();
    memset(endpoints, 0, sizeof(endpoints));
    spin(6);
    load_pad();
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        enter(f, 2010, i);
        setup_actors(f);
        set_checkpoint(f, 911);
        f->c.send = local_send;
        f->c.report = count_event;
        f->c.settle = recovery_settle;
        f->c.finish_down = recovery_finish_down;
    }
    rigs[dead].state.xyz1000[0] = 1400000;
    run_pair(1800);
    assert(admitted(0) && admitted(1));
    check_pilot(0, false, false);
    check_pilot(1, false, false);
    hit_pilot(dead);
    run_pair(1200);
    check_pilot(dead, true, false);
    check_pilot(survivor, false, true);
    choose_endpoint(dead);
    assert(camera_following());
    assert(recovery_watching(&active->c) == life.attempt && life.attempt);
    uint64_t echo = life.last_notice;
    life.last_notice = 0;
    assert(!recovery_watching(&active->c));
    life.last_notice = echo;
    ViewPose watch;
    memcpy(&watch, active->scene.lens + 16, sizeof(watch));
    assert(watch.v[3][0] == 8.f && !here->restores);
    /* One living pilot boards. The disabled pilot's old physical cell
       and lost interpolator must not strand the survivor. */
    rigs[dead].c.scene = 0x32000000;
    run_pair(1400);
    check_pilot(dead, true, false);
    check_pilot(survivor, false, true);
    assert(!input(dead, ACCESS_DONE, false) && !input(survivor, ACCESS_DONE, true));
    run_pair(400);
    assert(!input(survivor, ACCESS_DONE, false));
    assert(input(dead, ACCESS_DONE, false));
    run_pair(350);
    assert(input(survivor, ACCESS_DONE, false));
    run_pair(320);
    assert(rigs[dead].out.boarding_stage == BOARDING_DEPARTED
           && rigs[survivor].out.boarding_stage == BOARDING_DEPARTED);
    check_pilot(dead, true, false);
    assert(!endpoints[dead].restores);
    if (mode != 2) {
        if (mode == 3) {
            /* Both scripts agree; a stale actor in a different cell is
               still not a safe rendezvous. No revival or forced retry. */
            for (unsigned i = 0; i < 2; i++)
                set_checkpoint(&rigs[i], 910);
            run_pair(3500);
            check_pilot(dead, true, false);
            assert(!here->waits);
            run_pair(6000);
            check_pilot(dead, true, false);
            assert(here->waits == 1 && !here->placements && !here->restores && !rigs[0].retries
                   && !rigs[1].retries);
        }
        rigs[survivor].c.scene = 0x32000000;
        /* Inside the new 29 m envelope no move is needed. Repeat the
           former 75 m exemption independently: that now needs an
           actual cleared landing, just like a distant checkpoint. */
        if (!mode)
            rigs[dead].state.xyz1000[0] = 24000;
        if (mode == 4)
            rigs[dead].state.xyz1000[0] = 75000;
        if (mode != 3) {
            run_pair(1100);
            check_pilot(dead, true, false);
            for (unsigned i = 0; i < 2; i++)
                set_checkpoint(&rigs[i], 910);
        }
        run_pair(280);
        check_pilot(dead, true, false);
        rigs[survivor].state.xyz1000[0] = 34000;
        run_pair(900);
        check_pilot(dead, false, false);
        check_pilot(survivor, false, false);
        choose_endpoint(dead);
        assert(!camera_following() && here->restores == 1 && here->checkpoints == 1
               && here->placements == !!mode && ap(&active->scene.ac[0]) == 3000);
        hit_pilot(dead);
        run_pair(1700);
        check_pilot(dead, true, false);
        assert(endpoints[dead].restores == 1);
    }
    hit_pilot(survivor);
    run_pair(300);
    for (unsigned i = 0; i < 2; i++)
        check_pilot(i, true, true);
    run_pair(3800);
    for (unsigned i = 0; i < 2; i++) {
        choose_endpoint(i);
        assert(!camera_following() && !active->retries && !active->cp_retries);
        assert(here->losses == 1 && !ap(&active->scene.ac[0]) && !lease_open());
        result_command(i, (StoryTalkCall){.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}},
                       ESD_OFFER);
        result_command(i, (StoryTalkCall){.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}},
                       ESD_OTHER);
    }
    run_pair(12000);
    for (unsigned i = 0; i < 2; i++) {
        assert(!rigs[i].retries && !rigs[i].controls.waiting && endpoints[i].losses == 1);
        unseat(i);
    }
    run_pair(900);
    for (unsigned j = 0; j < 2; j++) {
        unsigned i = j ? dead : survivor;
        enter(&rigs[i], 2010, 8 + 3 * i);
        setup_actors(&rigs[i]);
        rigs[i].state.xyz1000[0] = 20000 + 250 * (int)i;
        run_pair(j ? 1800 : 2100);
        if (!j)
            assert(!admitted(0) && !admitted(1));
    }
    for (unsigned i = 0; i < 2; i++) {
        assert(admitted(i) && !rigs[i].retries && !rigs[i].controls.waiting);
        check_pilot(i, false, false);
    }
    assert(input(dead, ASSET_BUTTON, true));
    run_pair(400);
    assert(input(survivor, ASSET_BUTTON, false) && !input(survivor, ASSET_BUTTON, false));
}

static void transfer_movie(unsigned lead, unsigned scene, bool slow) {
    if (slow) {
        /* Count a real loading screen with either pilot down, including
           between films while the previous receipt is still present.
           Run past the normal timeout in virtual time. */
        load_layer(!lead, "02_NowLoading_Sortie");
        for (unsigned n = 0; n < 304; ++n) {
            assert(preplay_at(lead, scene, clock_ms));
            run_pair(120);
        }
        assert(rigs[lead].controls.cue_loading && rigs[!lead].out.duo.activity == DUO_LOAD_VIEW);
        load_layer(!lead, "01_MainMenu");
    }
    bool started[2] = {false};
    for (unsigned step = 0; step < 120 && !(started[0] && started[1]); ++step) {
        for (unsigned i = 0; i < 2; ++i)
            if (!started[i] && (i == lead || step >= 16))
                started[i] = !preplay_at(i, scene, clock_ms);
        assert(step >= 16 || !started[lead]);
        run_pair(20);
    }
    assert(started[0] && started[1]);
    put32(rigs[lead].movie_data, 0x150, 0);
    run_pair(400);
    put32(rigs[!lead].movie_data, 0x150, 0);
    run_pair(1200);
}

static void load_while_watching(unsigned dead, bool split) {
    unsigned live = !dead;
    reset();
    memset(endpoints, 0, sizeof(endpoints));
    spin(6);
    load_pad();
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        enter(f, 2010, i);
        setup_actors(f);
        f->c.send = local_send;
        f->c.report = count_event;
        f->c.settle = recovery_settle;
        f->c.finish_down = recovery_finish_down;
    }
    rigs[dead].state.xyz1000[0] = 817000;
    run_pair(1800);
    hit_pilot(dead);
    run_pair(1200);
    if (dead) {
        choose_endpoint(dead);
        active->c.action = CAMPAIGN_SPECTATE;
        camera_step(&active->c);
        active->c.action = 0;
        assert(!camera_following());
        save_endpoint();
    }
    assert(!input(live, ACCESS_DONE, true));
    /* Until terrain arrives the disabled client's script is unloaded.
       No spectator input is simulated, only a local poll once close. */
    for (unsigned n = 0; n < 40; ++n) {
        run_pair(50);
        assert(!input(live, ACCESS_DONE, false));
    }
    assert(!endpoints[dead].placements && !endpoints[live].placements);
    rigs[dead].scene.level_floor = true;
    unsigned passenger = 0, survivor = 0;
    for (unsigned n = 1; n <= 60 && !survivor; ++n) {
        run_pair(50);
        if (rigs[dead].state.xyz1000[0] < 50000 && !passenger && input(dead, ACCESS_DONE, false))
            passenger = n;
        if (input(live, ACCESS_DONE, false))
            survivor = n;
    }
    run_pair(200);
    assert(passenger && survivor > passenger && endpoints[dead].placements == 1
           && !endpoints[live].placements && !endpoints[dead].restores);
    check_pilot(dead, true, false);
    assert(rigs[dead].out.boarding_stage == BOARDING_DEPARTED
           && rigs[live].out.boarding_stage == BOARDING_DEPARTED);
    /* There is no prior checkpoint. The first movie changes physical
       maps, the second ends there. Neither movie is a rescue. */
    transfer_movie(dead, 10000010, !split);
    rigs[live].c.scene = 0x32000000;
    run_pair(600);
    check_pilot(dead, true, false);
    if (split) {
        /* A matching number in the hangar and outside is NOT the
           same checkpoint. Don't warn about a normal loading skew. */
        for (unsigned i = 0; i < 2; ++i) {
            set_checkpoint(&rigs[i], 911);
            put32(rigs[i].flow, 0xeb0, rigs[i].c.scene);
        }
        run_pair(2400);
        assert(!rigs[dead].cache.input.split.told && !rigs[live].cache.input.split.told);
        run_pair(5000);
        for (unsigned i = 0; i < 2; ++i) {
            choose_endpoint(i);
            assert(story.me.marker == 911 && story.peer.marker == 911 && !common_checkpoint()
                   && !story.input.agreed_cp && story.input.split.told
                   && story.issue == ISSUE_STARTS && !story_recovery(&active->c)
                   && !active->cp_retries && !active->retries && !here->restores);
            save_endpoint();
        }
        return;
    }
    rigs[dead].c.scene = rigs[live].c.scene;
    run_pair(900);
    transfer_movie(live, 10000015, true);
    check_pilot(dead, true, false);
    assert(!endpoints[dead].restores);
    for (unsigned i = 0; i < 2; ++i) {
        set_checkpoint(&rigs[i], 911);
        put32(rigs[i].flow, 0xeb0, rigs[i].c.scene);
    }
    run_pair(1600);
    check_pilot(dead, false, false);
    check_pilot(live, false, false);
    assert(endpoints[dead].restores == 1 && endpoints[dead].placements == 1
           && rigs[dead].cache.input.agreed_cp == 911 && rigs[live].cache.input.agreed_cp == 911
           && !rigs[dead].retries && !rigs[live].retries);
}

static void absent_copy(unsigned dead) {
    unsigned live = !dead;
    reset();
    memset(endpoints, 0, sizeof(endpoints));
    spin(6);
    load_pad();
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        enter(f, 2010, i);
        setup_actors(f);
        set_checkpoint(f, 911);
        f->c.send = local_send;
        f->c.report = count_event;
        f->c.settle = recovery_settle;
        f->c.finish_down = recovery_finish_down;
    }
    run_pair(1800);
    hit_pilot(dead);
    run_pair(1200);
    choose_endpoint(dead);
    assert(camera_following() && slate.count && active->c.watch_contact);
    /* A full-AP survivor respawns after a fall. The remote AC6 can
       retain the same body and handle while its guest AP reads zero. */
    TestPilot *copy = &rigs[dead].scene.ac[1], *owner = &rigs[live].scene.ac[0];
    put32(owner->data, 0x278, 5991);
    put32(copy->data, 0x278, 0);
    run_pair(5000);
    choose_endpoint(live);
    assert(!life.down && life.remote.down && cr_seen(&life, &active->c) && ap(owner) == 5991);
    choose_endpoint(dead);
    assert(life.down && !ap(copy) && !here->restores && !here->placements && !here->losses);
    assert(camera_following() && slate.count && clock_ms - slate.latest < 70);
    CRPair v;
    assert(take(&v) && v.down && !v.ac[1].actor);
    rigs[dead].c.scene = 0x32000000;
    run_pair(1200);
    choose_endpoint(live);
    assert(!cr_seen(&life, &active->c));
    choose_endpoint(dead);
    assert(!camera_following() && !ap(copy));
}

int main(void) {
    install_test();
    loaded = true;
    api = (CRActions){.available = available,
                      .hit = hit,
                      .floor = minimum,
                      .ap = repair,
                      .normal = normal,
                      .idle = neutral,
                      .clear = clear_input};
    debit.check = debit_admit;
    debit.change = debit_apply;
    for (unsigned i = 0; i < 2; i++) {
        load_while_watching(i, false);
        load_while_watching(i, true);
    }
    puts("PASS paired travel: delayed terrain, cold passenger script, two films, shared checkpoint "
         "and both KO roles");
    for (unsigned i = 0; i < 2; i++)
        absent_copy(i);
    puts("PASS camera receipt: either owner survives, five seconds of missing replica AP, no grant "
         "and stale cell cutoff");
    for (hazard = 0; hazard < 5; hazard++)
        for (unsigned role = 0; role < 2; role++)
            for (unsigned mode = 0; mode < 5; mode++)
                fly(role, mode);
    puts("PASS integrated duo: 50 synthetic hit or world damage -> spectator -> transfer -> CP or "
         "separated wipe -> native loss, manual retry -> shared action");
    return 0;
}
