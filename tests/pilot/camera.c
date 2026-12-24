#include "pilot/camera/spectator.c"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x)                                                 \
    do {                                                         \
        if (!(x)) {                                              \
            fprintf(stderr, "spectator:%d: %s\n", __LINE__, #x); \
            exit(1);                                             \
        }                                                        \
    } while (0)

enum {
    IMAGE = 0x10000000,
    CAMERA = 0x20000,
    ME = 0x33000,
    THEM = 0x44000,
    WORLD = 0x50000,
    MANAGER = 0x60000,
    SESSION = 0x75000,
    PHYS = 0x90000
};

static _Alignas(16) struct {
    uint64_t vtable, padding;
    ViewPose view;
    uint64_t focus[24];
} lens;

static uint64_t now = 8000;
static uint32_t source = 1, session;
static unsigned sends, updates, notes;
static ViewSample packet;
static uint32_t episode = 1;

uint32_t recovery_spectator_id(const Campaign *c) {
    return c && c->down != c->peer_down ? episode : 0;
}

static bool transfer_pending;

bool story_waiting_for_passenger(const Campaign *c) {
    return transfer_pending && c->down && !c->peer_down;
}

static bool lost;
static int32_t x_shift;

static bool rd(uintptr_t loc, void *p, size_t n) {
    if (loc >= (uintptr_t)&lens && loc + n <= (uintptr_t)(&lens + 1)) {
        memcpy(p, (void *)loc, n);
        return true;
    }
    uint64_t v;
    switch (loc) {
        case IMAGE + CC_ROOT:
            v = CAMERA;
            break;
        case CAMERA:
            v = IMAGE + CC_CAMERA;
            break;
        case CAMERA + 8:
            v = (uintptr_t)&lens;
            break;
        case CAMERA + 0x28:
            v = source;
            break;
        case IMAGE + AC6_SESSION_RVA:
            v = SESSION;
            break;
        case IMAGE + AC6_WORLD_RVA:
            v = WORLD;
            break;
        case IMAGE + AC6_CHARS_RVA:
            v = MANAGER;
            break;
        case MANAGER + 0xa5a0:
            v = ME;
            break;
        case ME:
        case THEM:
            v = IMAGE + AC6_PLAYER_TYPE;
            break;
        case ME + 8:
            v = 56;
            break;
        case THEM + 8:
            v = lost ? 89 : 92;
            break;
        case SESSION + 8:
        case SESSION + 16:
            v = session;
            break;
        default:
            return false;
    }
    CHECK(n == 4 || n == 8);
    memcpy(p, &v, n);
    return true;
}

uint64_t campaign_millis(void) {
    return now;
}

bool campaign_slot(uintptr_t a, uint32_t b, uint32_t d, void *f, bool g) {
    (void)a;
    (void)b;
    (void)d;
    (void)f;
    (void)g;
    return false;
}

bool actor_position(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t *body,
                    int32_t xyz[3]) {
    CHECK(image == IMAGE && read == rd && actor == THEM);
    xyz[0] = 600000 + x_shift;
    xyz[1] = -95000;
    xyz[2] = 121000;
    *body = PHYS;
    return true;
}

bool player_linked(void) {
    return true;
}

static void log_event(const char *s, int64_t a, int64_t b, int64_t d) {
    CHECK(*s);
    (void)a;
    (void)b;
    (void)d;
}

static void notify(const char *s, unsigned n) {
    CHECK(n && s);
    ++notes;
}

static void original(uintptr_t a, uintptr_t b) {
    CHECK(a && b && lens.view.v[3][0] < 1000.f);
    ++updates;
    source = 0;
}

static bool post(uint16_t k, const void *p, size_t n, bool reliable) {
    CHECK(k == CP_CAMERA && !reliable && n == sizeof(packet));
    memcpy(&packet, p, n);
    ++sends;
    return true;
}

static void cone_test(Campaign c, bool following) {
    Viewport original, copy;
    memcpy(&original, &lens.view, sizeof original);
    copy = original;
    copy.angle = (LensField){.values = {[6] = 1.f}};
    copy.aspect = (LensField){.values = {[6] = 16.f / 9}};
    copy.near_plane = (LensField){.values = {[6] = .05f}};
    memcpy(&lens.view, &copy, sizeof copy);
    TandemState sample = *c.state;
    c.state = &sample;
    sample.gate = GATE_INACTIVE;
    c.host = false;
    int32_t *actual = following ? c.peer_xyz : sample.xyz1000;
    for (unsigned i = 0; i < 3; i++)
        actual[i] = (int32_t)lround(copy.view.v[3][i] * 1000.);
    camera_view(&c);
    CHECK(c.view.at == c.now && fabs(c.view.half_height - tan(.5)) < .0001
          && fabs(c.view.half_width - 16. / 9 * tan(.5)) < .0001 && c.view.near_z == .05f);
    for (unsigned j = 0; j < 4; j++)
        CHECK(!memcmp(c.view.row[j], copy.view.v[j], 12));
    CHECK(!memcmp(&lens.view, &copy, sizeof copy));
    c.host = true;
    camera_view(&c);
    CHECK(!c.view.at);
    c.host = false;
    sample.gate = GATE_UNKNOWN;
    camera_view(&c);
    CHECK(!c.view.at);
    sample.gate = GATE_INACTIVE;
    c.synced = false;
    camera_view(&c);
    CHECK(!c.view.at);
    c.synced = true;
    actual[1] += 251000;
    camera_view(&c);
    CHECK(!c.view.at);
    actual[1] -= 251000;
    c.down = !c.down;
    camera_view(&c);
    CHECK(!c.view.at);
    c.down = !c.down;
    copy.aspect.selector = 3;
    memcpy(&lens.view, &copy, sizeof copy);
    camera_view(&c);
    CHECK(!c.view.at);
    copy.aspect.selector = 0;
    copy.angle.values[6] = NAN;
    memcpy(&lens.view, &copy, sizeof copy);
    camera_view(&c);
    CHECK(!c.view.at);
    copy.angle.values[6] = 1;
    copy.view.v[1][1] = 7;
    memcpy(&lens.view, &copy, sizeof copy);
    camera_view(&c);
    CHECK(!c.view.at);
    memcpy(&lens.view, &original, sizeof original);
}

static void marker_test(Campaign c) {
    Viewport q = {.view = {.v = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {600, -83, 21, 1}}}};
    q.angle.values[6] = 1.f;
    q.aspect.values[6] = 16.f / 9;
    q.near_plane.values[6] = .05f;
    memcpy(&lens.view, &q, sizeof(q));
    lens.vtable = IMAGE + CC_LENS;
    cone_test(c, false);
    float x, y;
    ContactMark mark;
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    c.peer_down = true;
    camera_step(&c);
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    c.peer_down = false;
    camera_step(&c);
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_VISIBLE && fabs(mark.u - .5) < .0001
          && fabs(mark.v - .5) < .0001);
    c.synced = false;
    c.tag_gap = true;
    for (unsigned n = 0; n < 7; n++) {
        now += 30;
        c.now = now;
        camera_step(&c);
        camera_update(1, 1);
        CHECK(camera_marker(&mark) == MARK_VISIBLE && !camera_following());
    }
    /* Losing the view, world or actor cannot create a new contact
       during an interruption, even under a new good camera pose. */
    c.peer_epoch++;
    camera_step(&c);
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    c.peer_epoch--;
    camera_step(&c);
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    c.synced = true;
    c.tag_gap = false;
    camera_step(&c);
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_VISIBLE);
    lens.view.v[3][0] -= 50.f;
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_VISIBLE && fabs(mark.u - 1454.23169 / 1920.) < .0001);
    lens.view.v[3][2] = 200;
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_OFFSCREEN && mark.rear && mark.angle > 130);
    /* The title sits above the AC, but off-screen cues point to the
       body center. Move only the observer, not the pilot or reticle. */
    for (unsigned rear = 0; rear < 2; rear++)
        for (int d = -179; d <= 180; d++) {
            double r = d * .017453292519943295;
            lens.view.v[3][0] = (float)(600. - 100. * sin(r));
            lens.view.v[3][1] = (float)(-90. - 100. * cos(r) - (rear ? 10. : 0.));
            lens.view.v[3][2] = rear ? 131.f : 111.f;
            camera_update(1, 1);
            CHECK(camera_marker(&mark) == MARK_OFFSCREEN && mark.rear == rear);
            CHECK(mark.angle == d || (d == 180 && mark.angle == -180));
        }
    lens.view.v[3][0] = 600;
    lens.view.v[3][1] = -90;
    lens.view.v[3][2] = 200;
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_OFFSCREEN && mark.rear && abs(mark.angle) == 180);
    lens.view.v[0][0] = 0;
    camera_update(1, 1);
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    lens.view.v[0][0] = 1;
    camera_update(1, 1);
    CHECK(camera_marker(NULL) == MARK_OFFSCREEN);
    now += 220;
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    /* A display reset can put a HUD frame after the actor tick but
       before the next camera tick. It must use the changed lens and
       current body; neither the old position nor a borrowed view. */
    uint64_t prior = hud.target.generation;
    lens.view.v[3][1] = -83;
    lens.view.v[3][2] = 21;
    c.now = now;
    camera_step(&c);
    CHECK(camera_marker(&mark) == MARK_VISIBLE && fabs(mark.u - .5) < .0001);
    finish_contact(prior, 0, false);
    CHECK(camera_marker(&mark) == MARK_VISIBLE);
    lens.view.v[3][2] = 200;
    camera_update(1, 1);
    finish_contact(hud.target.generation, (now << 32) | 0x10001u, true);
    CHECK(camera_marker(&mark) == MARK_OFFSCREEN && mark.rear);
    for (unsigned i = 0; i < 32; i++) {
        now += 496;
        c.now = now;
        lens.view.v[3][2] = (i & 1) ? 21 : 200;
        CHECK(camera_marker(&mark) == MARK_ABSENT);
        camera_step(&c);
        CHECK(camera_marker(&mark) == ((i & 1) ? MARK_VISIBLE : MARK_OFFSCREEN));
        camera_update(1, 1);
    }
    for (unsigned i = 0; i < 5; i++) {
        now += 496;
        c.now = now;
        if (i == 0)
            lens.view.v[0][0] = 0;
        if (i == 1)
            atomic_store(&optics.loan, 1);
        if (i == 2)
            c.peer_epoch++;
        if (i == 3)
            lost = true;
        if (i == 4)
            c.synced = false, c.tag_gap = true;
        camera_step(&c);
        CHECK(camera_marker(&mark) == MARK_ABSENT);
        lens.view.v[0][0] = 1;
        atomic_store(&optics.loan, 0);
        if (i == 2)
            c.peer_epoch--;
        lost = false;
        c.synced = true;
        c.tag_gap = false;
        camera_step(&c);
        camera_update(1, 1);
        CHECK(camera_marker(&mark) == MARK_VISIBLE);
    }
    puts("Camera contact: 32 reordered HUD frames after stalls, 5 refusal cases, late publication "
         "rejected.");
    c.now = now;
    camera_step(&c);
    lost = true;
    camera_step(&c);
    lost = false;
    CHECK(camera_marker(&mark) == MARK_ABSENT);
    puts("Camera HUD: 720 offscreen bearings across both hemispheres, rear axis, stale and invalid "
         "poses.");
    float point[3] = {600, -83, 121};
    q.angle.selector = 1;
    q.angle.values[1] = NAN;
    CHECK(project_point(&q, point, &x, &y) == MARK_ABSENT);
    q.angle.values[1] = 1.f;
    q.view.v[1][1] = -2;
    CHECK(project_point(&q, point, &x, &y) == MARK_ABSENT);
    c.down = true;
    c.peer_down = true;
    camera_step(&c);
    sends = updates = 0;
    now -= 220 + 37 * 496;
    source = 1;
}

static void orbit_test(void) {
    const int32_t actor_at[3] = {0};
    ViewPose identity = {.v = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 4, -44, 1}}};
    for (int sign = -1; sign <= 1; sign += 2) {
        ViewPose view = identity;
        view.v[0][0] = (float)sign;
        MovingLens a = {100, {.to = 3, .episode = 1}}, b = {200, {.to = 3, .episode = 1}};
        CHECK(pack_view(&view, actor_at, &a.q));
        view.v[0][0] *= -1;
        view.v[2][2] = -1;
        view.v[3][2] = 44;
        CHECK(pack_view(&view, actor_at, &b.q));
        for (unsigned t = 0; t <= 100; t++) {
            ViewSample q = blend(&a, &b, 100 + t);
            ViewPose check = {0};
            CHECK(unpack(&q, &check) && handedness(&check) == sign);
            CHECK(fabs(hypot(q.arm[0], q.arm[2]) - 4400.) < 1. && q.arm[1] == 400);
            CHECK(fabs(check.v[2][2] - cos(t * .03141592653589793)) < .0001);
        }
        b.q.arm[2] = a.q.arm[2];
        ViewSample pan = blend(&a, &b, 150);
        CHECK(!memcmp(pan.arm, a.q.arm, sizeof pan.arm));
        b.q.episode = 2;
        pan = blend(&a, &b, 150);
        CHECK(!memcmp(&pan, &a.q, sizeof pan));
    }
    /* A viewpoint right on the permitted radius must not round into
       an invalid packet. No expanding the actual 250-unit limit. */
    for (unsigned i = 0; i < 1000; i++) {
        identity.v[3][0] = (float)(249.999 * sin(i * .01));
        identity.v[3][1] = 0;
        identity.v[3][2] = (float)(249.999 * cos(i * .01));
        ViewSample v = {0};
        ViewPose out = {0};
        CHECK(pack_view(&identity, actor_at, &v) && unpack(&v, &out));
    }
}

static void chase_test(void) {
    CameraLease s = {.body = PHYS, .other = 92, .epoch = 1, .scene = 9, .episode = 7};
    s.q.arm[2] = -5200;
    ViewPose image = {0};
    float last = 0;
    unsigned large = 0;
    for (unsigned i = 0; i <= 120; i++) {
        s.xyz[0] = (int32_t)((i + 1) / 2 * 4800u);
        CHECK(chase_pose(&s, s.xyz, 1000 + i * 16, &image));
        CHECK(fabs(s.xyz[0] - image.v[3][0] * 1000.) <= 2500.1);
        CHECK(image.v[3][2] == -52.f);
        if (fabs(image.v[3][0] - last) > 2.5)
            ++large;
        last = image.v[3][0];
    }
    CHECK(!large);
    s.episode++;
    s.xyz[0] = 294000;
    CHECK(chase_pose(&s, s.xyz, 2936, &image) && image.v[3][0] == 294.f);
    s.body++;
    s.xyz[0] = 290000;
    CHECK(chase_pose(&s, s.xyz, 2952, &image) && image.v[3][0] == 290.f);
    CHECK(!chase_pose(&s, (int32_t[3]){200000, 0, 0}, 2968, &image));
    CHECK(chase_pose(&s, s.xyz, 2984, &image) && image.v[3][0] == 290.f);
    s.room++;
    s.xyz[0] += 3000;
    CHECK(chase_pose(&s, s.xyz, 3000, &image) && image.v[3][0] == 293.f);
    s.map++;
    s.xyz[0] += 3000;
    CHECK(chase_pose(&s, s.xyz, 3016, &image) && image.v[3][0] == 296.f);
    s.peer++;
    s.xyz[0] += 3000;
    CHECK(chase_pose(&s, s.xyz, 3032, &image) && image.v[3][0] == 299.f);
    chase_cut();
    s.xyz[0] += 3000;
    CHECK(chase_pose(&s, s.xyz, 3048, &image) && image.v[3][0] == 302.f);
    puts("PASS camera timing: 120 alternating 4.8/0 m steps, bounded 2.4 m progression, new life, "
         "actor and space cut");
}

int main(void) {
    orbit_test();
    chase_test();
    TandemState s = {.xyz1000 = {10000, 20000, 30000}};
    TandemIdentity me = {.actor = ME, .manager = MANAGER, .world = WORLD};
    CandidateIdentity wing = {.actor = THEM, .handle = 92, .physics = PHYS};
    GuestSeat pin = {.session = SESSION, .local_handle = 56};
    Campaign c = {.image = IMAGE,
                  .read = rd,
                  .guest = &wing,
                  .pin = &pin,
                  .self = &me,
                  .state = &s,
                  .world = true,
                  .linked = true,
                  .engine = true,
                  .synced = true,
                  .epoch = 3,
                  .peer_epoch = 7,
                  .room = 81,
                  .peer_down = true,
                  .now = now,
                  .report = log_event,
                  .notice = notify,
                  .send = post};
    optics.image = IMAGE;
    optics.read = rd;
    optics.original = original;
    optics.installed = true;
    marker_test(c);
    ViewPose normal = {.v = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {16, 31, 7, 1}}};
    lens.vtable = IMAGE + CC_LENS;
    lens.view = normal;
    lens.focus[0] = 7739;
    lens.focus[23] = 27;
    camera_step(&c);
    CHECK(sends == 1 && packet.to == 7 && packet.arm[0] == 600 && packet.arm[2] == -2300);
    c.epoch = 7;
    c.peer_epoch = 3;
    c.down = true;
    c.peer_down = false;
    now += 30;
    c.now = now;
    c.held_life = 47;
    uintptr_t subject = 0;
    uint64_t subject_handle = 0;
    TcHead h = {.kind = CP_CAMERA, .bytes = sizeof(packet)};
    CHECK(camera_receive(&c, &h, &packet, now + 30));
    camera_step(&c);
    CHECK(!camera_following() && !camera_subject(47, &subject, &subject_handle));
    camera_update(1, 1);
    CHECK(camera_following());
    CHECK(camera_subject(47, &subject, &subject_handle) && subject == THEM && subject_handle == 92);
    cone_test(c, true);
    CHECK(!camera_subject(48, &subject, &subject_handle)
          && !camera_subject(0, &subject, &subject_handle));
    CHECK(updates == 1 && lens.view.v[3][0] == 606.f && lens.view.v[3][1] == -84.f
          && lens.view.v[3][2] == 98.f && lens.focus[0] == 7739 && lens.focus[23] == 27);
    c.action = CAMPAIGN_SPECTATE;
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(!camera_following() && notes == 1 && !memcmp(&lens.view, &normal, sizeof(normal)));
    CHECK(!camera_subject(47, &subject, &subject_handle));
    c.action = 0;
    transfer_pending = true;
    c.watch_contact = false;
    camera_step(&c);
    CHECK(!slate.follow);
    c.watch_contact = true;
    camera_step(&c);
    CHECK(slate.follow && !camera_following());
    c.watch_contact = transfer_pending = false;
    session = 1;
    source = 1;
    camera_update(1, 1);
    CHECK(!memcmp(&lens.view, &normal, sizeof(normal)));
    session = 0;
    lost = true;
    source = 1;
    camera_update(1, 1);
    CHECK(!memcmp(&lens.view, &normal, sizeof(normal)));
    lost = false;
    source = 1;
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 606);
    lens.view.v[3][0] = 241.f;
    source = 0;
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 241.f);
    now += 170;
    source = 1;
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 241.f);
    now += 200;
    c.now = now;
    camera_step(&c);
    CHECK(!camera_following());
    /* No relay and no fresh camera source: retain the native arm,
       translated to the wingmate. Never borrow a stale remote arm. */
    lens.view = normal;
    lens.view.v[3][0] = 23;
    source = 0;
    camera_update(1, 1);
    CHECK(camera_following() && lens.view.v[3][0] == 613.f && atomic_load(&optics.translated) == 1);
    ViewSample changed = packet;
    changed.to = 8;
    CHECK(!camera_receive(&c, &h, &changed, now));
    changed = packet;
    changed.arm[0] = 28000;
    CHECK(!camera_receive(&c, &h, &changed, now));
    changed = packet;
    changed.row[1][0] = 32767;
    CHECK(!camera_receive(&c, &h, &changed, now));
    MovingLens a = {100, packet}, b = {160, packet};
    b.q.row[0][0] = b.q.row[2][2] = 0;
    b.q.row[0][2] = -32767;
    b.q.row[2][0] = 32767;
    ViewSample mixed = blend(&a, &b, 130);
    ViewPose mid = {0};
    CHECK(unpack(&mixed, &mid) && fabs(mid.v[2][0] - .707) < .001 && handedness(&mid) == 1);
    CHECK(camera_receive(&c, &h, &packet, now));
    camera_step(&c);
    CHECK(camera_following());
    c.peer_down = true;
    camera_step(&c);
    CHECK(!camera_following() && !slate.count);
    c.peer_down = false;
    camera_step(&c);
    CHECK(!camera_following());
    CHECK(camera_receive(&c, &h, &packet, now));
    camera_step(&c);
    CHECK(!camera_following());
    source = 1;
    camera_update(1, 1);
    CHECK(camera_following() && lens.view.v[3][0] == 606.f);
    c.down = false;
    camera_step(&c);
    CHECK(!camera_following() && !slate.count);
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 23.f);
    /* The partner's seat was reseated in the same mission, with a new
       handle. Neither the old arm nor a borrowed render survives. */
    c.down = true;
    c.peer_down = false;
    CHECK(camera_receive(&c, &h, &packet, now));
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(camera_following());
    lost = true;
    wing.handle = 89;
    c.now = ++now;
    camera_step(&c);
    CHECK(!camera_following() && !slate.count);
    source = 1;
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 23.f);
    CHECK(camera_receive(&c, &h, &packet, now));
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(camera_following());
    /* Rebinding the body is not permission to use remote xyz. */
    ++wing.physics;
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(!camera_following() && lens.view.v[3][0] == 23.f);
    --wing.physics;
    now += CC_AGE + 10;
    c.now = now;
    ViewSample fresh = packet;
    fresh.arm[0] = -3000;
    CHECK(camera_receive(&c, &h, &fresh, now + 100) && slate.count == 1);
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(camera_following() && lens.view.v[3][0] == 570.f);
    /* Don't send a borrowed view back when roles swap between steps. */
    unsigned prior_sends = sends;
    now += 20;
    c.now = now;
    c.down = false;
    c.peer_down = true;
    camera_step(&c);
    CHECK(sends == prior_sends);
    source = 1;
    camera_update(1, 1);
    CHECK(lens.view.v[3][0] == 23.f);
    camera_step(&c);
    CHECK(sends == prior_sends + 1);
    /* Second KO in the same room and generation, delayed first view. */
    episode++;
    c.down = true;
    c.peer_down = false;
    c.now = ++now;
    CHECK(camera_receive(&c, &h, &fresh, now) && !slate.count);
    fresh.episode = episode;
    fresh.reserved = 7;
    CHECK(!camera_receive(&c, &h, &fresh, now));
    fresh.reserved = 0;
    CHECK(camera_receive(&c, &h, &fresh, now) && slate.count == 1);
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(camera_following() && lens.view.v[3][0] == 570.f);
    /* A half-second gap at rest must not snap the spectator back to the downed body. Include a
     * local translation, missing poses and a knockout boundary. */
    s.gate = GATE_INACTIVE;
    c.scene = c.peer_scene = 0x0a000000;
    c.watch_contact = true;
    const unsigned hz[] = {24, 30, 60, 90, 120};
    uint64_t start_body = now;
    unsigned before = atomic_load(&optics.carried);
    unsigned fallback = atomic_load(&optics.translated);
    for (unsigned i = 0; i < 5; i++) {
        for (unsigned round = 0; round < 4; round++) {
            c.synced = true;
            c.now = now += 12;
            CHECK(camera_receive(&c, &h, &fresh, now));
            uint64_t first = now;
            for (unsigned j = 0; j * 1000 / hz[i] < 510 + round * 53; j++) {
                unsigned dt = j * 1000 / hz[i];
                c.now = now = first + dt;
                c.synced = dt <= CP_PLAY_MS;
                if (!c.synced) {
                    CHECK(camera_receive(&c, &h, &fresh, now));
                    CHECK(slate.latest == first); /* never re-admit an expired relay */
                }
                x_shift = (int32_t)(now - start_body);
                camera_step(&c);
                source = 1;
                camera_update(1, 1);
                CHECK(camera_following() && !optics.lease.fallback
                      && optics.lease.carry == (dt > CC_AGE));
                CHECK(fabs(lens.view.v[3][0] - (570. + x_shift * .001)) < .034);
            }
        }
    }
    CHECK(atomic_load(&optics.carried) - before > 250
          && atomic_load(&optics.translated) == fallback);
    x_shift = 0;
    c.down = false;
    camera_step(&c);
    c.down = true;
    for (unsigned i = 0; i < 12; i++) {
        c.synced = true;
        c.now = now += 16;
        CHECK(camera_receive(&c, &h, &fresh, now));
        for (unsigned j = 0; j < 30; j++) {
            c.now = now += 16;
            c.synced = j < 28;
            camera_step(&c);
            source = 1;
            camera_update(1, 1);
            CHECK(camera_following() && lens.view.v[3][0] == 570.f);
        }
        c.now = now += 16;
        switch (i) {
            case 0:
                c.watch_contact = false;
                break;
            case 1:
                c.peer_down = true;
                break;
            case 2:
                ++c.peer_epoch;
                break;
            case 3:
                c.linked = false;
                break;
            case 4:
                ++c.scene;
                break;
            case 5:
                c.now = now = slate.latest + CP_LABEL_MS;
                break;
            case 6:
                ++wing.physics;
                break;
            case 7:
                c.action = CAMPAIGN_SPECTATE;
                break;
            case 8:
                c.now = now += 75;
                break;
            case 9:
                s.gate = GATE_PREPARING;
                break;
            case 10:
                session = 1;
                break;
            case 11:
                ++episode;
                break;
        }
        camera_step(&c);
        source = 1;
        camera_update(1, 1);
        CHECK(lens.view.v[3][0] == 23.f);
        c.action = 0;
        c.watch_contact = c.linked = true;
        c.peer_down = false;
        session = 0;
        s.gate = GATE_INACTIVE;
        c.scene = c.peer_scene;
        if (i == 2)
            --c.peer_epoch;
        if (i == 6)
            --wing.physics;
        fresh.episode = episode;
        c.down = false;
        camera_step(&c);
        c.down = true;
    }
    puts("Camera continuity: 20 stalled flights at 24-120 Hz; local body only, 12 revocations.");
    c.linked = false;
    camera_step(&c);
    source = 1;
    camera_update(1, 1);
    CHECK(!camera_following() && !slate.count && lens.view.v[3][0] == 23.f);
    lens.view.v[0][0] = NAN;
    CHECK(!pack_view(&lens.view, s.xyz1000, &packet));
    puts("PASS spectator: actual pilot arm rebasing, proper rotation, native restoration, manual "
         "cancel, changed lens, session, roster, timeout and malformed pose");
}
