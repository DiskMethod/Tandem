/* Spectators borrow only a completed camera transform. Projection, focus, settings and the input
 * targets belong to AC6. No actor, controller or rendered screen is transferred. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#include "pilot/camera/spectator.h"
#include "campaign/campaign.h"
#include "runtime/local_data.h"
#include "runtime/dispatch.h"
#include "pilot/pilot.h"
#include <math.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
extern uint64_t campaign_millis(void);

enum {
    CC_ROOT = 0x4e09e80,
    CC_CAMERA = 0x37d4200,
    CC_LENS = 0x38d7050,
    CC_SLOT = 0x4e09f20,
    CC_METHOD = 0x6f1980,
    CC_AGE = 340,
    CC_COUNT = 14
};

typedef struct {
    float v[4][4];
} ViewPose;

typedef struct {
    uint64_t to;
    uint32_t episode, reserved;
    int16_t row[3][3]; /* normalized basis */
    int16_t arm[3];    /* hundredths from the AC, not world coordinates */
} ViewSample;

_Static_assert(sizeof(ViewSample) == 40 && sizeof(ViewPose) == 64, "camera sample layout");

typedef struct {
    uint64_t when;
    ViewSample q;
} MovingLens;

typedef struct {
    uintptr_t self, guest, mgr, map, session, body;
    uint64_t owner, other, until, epoch, peer, room, life;
    uint32_t episode, scene;
    int32_t xyz[3], local[3];
    bool fallback, carry;
    ViewSample q;
} CameraLease;

typedef void (*CameraMethod)(uintptr_t, uintptr_t);

static struct {
    uintptr_t image;
    TandemRead read;
    CameraMethod original;
    atomic_flag sync;
    CameraLease lease;
    atomic_bool armed;
    atomic_uint copies, rejected, translated, loan, carried;
    atomic_uint_fast64_t shown;
    atomic_uint_fast64_t shown_life, shown_handle;
    atomic_uintptr_t shown_actor;
    bool installed;
} optics = {.sync = ATOMIC_FLAG_INIT};

static struct {
    uint64_t room, epoch, peer, latest, sent, diagnosed, began;
    uint64_t tracked;
    uintptr_t actor;
    uint32_t scene, episode;
    bool follow, disabled;
    MovingLens history[CC_COUNT];
    unsigned count, changed, errors, extra, bridged;
} slate;

static struct {
    uintptr_t camera, lens;
    ViewPose original, placed;
} borrow;

static bool pointer(TandemRead read, uintptr_t object, unsigned at, uintptr_t value) {
    uintptr_t found;
    return GET(object, at, found) && value == found;
}

static double dot(const float x[4], const float y[4]) {
    return (double)x[0] * y[0] + (double)x[1] * y[1] + (double)x[2] * y[2];
}

static void cross(const float x[4], const float y[4], float out[4]) {
    out[0] = x[1] * y[2] - x[2] * y[1];
    out[1] = x[2] * y[0] - x[0] * y[2];
    out[2] = x[0] * y[1] - x[1] * y[0];
}

static bool unit(const float v[4]) {
    double len = dot(v, v);
    return len > .985 && len < 1.015;
}

static int handedness(const ViewPose *q) {
    for (unsigned i = 0; i < 3; i++) {
        if (!unit(q->v[i]) || !(fabs(dot(q->v[i], q->v[(i + 1) % 3])) < .015))
            return 0;
    }
    float normal[4] = {0};
    cross(q->v[0], q->v[1], normal);
    return dot(normal, q->v[2]) > 0 ? 1 : -1;
}

static bool valid_view(const ViewPose *q) {
    for (unsigned i = 0; i < 3; i++) {
        if (!(fabs(q->v[3][i]) < 1.e6) || !(fabs(q->v[i][3]) < .001))
            return false;
    }
    return (q->v[3][3] == 1.f || q->v[3][3] == 0.f) && handedness(q);
}

static bool arm_round(const double in[3], int16_t arm[3]);

static bool pack_view(const ViewPose *q, const int32_t xyz[3], ViewSample *m) {
    if (!valid_view(q))
        return false;
    double length = 0, arm[3];
    for (unsigned i = 0; i < 3; i++) {
        double offset = q->v[3][i] - (double)xyz[i] * .001;
        if (!(fabs(offset) <= 250.))
            return false;
        length += offset * offset;
        arm[i] = offset * 100.;
        for (unsigned j = 0; j < 3; j++)
            m->row[i][j] = (int16_t)lround(fmax(-1., fmin(1., q->v[i][j])) * 32767.);
    }
    return length <= 250. * 250. && arm_round(arm, m->arm);
}

static bool unpack(const ViewSample *q, ViewPose *v) {
    int64_t length = 0;
    for (unsigned i = 0; i < 3; i++) {
        length += (int64_t)q->arm[i] * q->arm[i];
        for (unsigned j = 0; j < 3; j++)
            v->v[i][j] = (float)q->row[i][j] / 32767.f;
    }
    return length <= 25000 * 25000 && handedness(v);
}

#include "pilot/camera/orbit.h"

static bool locate(uintptr_t *camera, uintptr_t *lens) {
    TandemRead read = optics.read;
    return GET(optics.image, CC_ROOT, *camera)
           && pointer(read, *camera, 0, optics.image + CC_CAMERA) && GET(*camera, 8, *lens)
           && !(*lens & 15) && pointer(read, *lens, 0, optics.image + CC_LENS);
}

#include "pilot/weapons/projection.h"

static bool output(uintptr_t lens, const ViewPose *view) {
#ifdef _WIN32
    if (!campaign_local_data(lens + 16, sizeof(*view)))
        return false;
#endif
    memcpy((void *)(lens + 16), view, sizeof(*view));
    return true;
}

static bool actors(const CameraLease *t) {
    TandemRead read = optics.read;
    uintptr_t image = optics.image;
    uint32_t active, phase;
    return t->until && campaign_millis() < t->until
           && pointer(read, image, AC6_SESSION_RVA, t->session) && GET(t->session, 8, active)
           && !active && GET(t->session, 0x10, phase) && !phase
           && pointer(read, image, AC6_WORLD_RVA, t->map)
           && pointer(read, image, AC6_CHARS_RVA, t->mgr) && pointer(read, t->mgr, 0xa5a0, t->self)
           && pointer(read, t->self, 0, image + AC6_PLAYER_TYPE)
           && pointer(read, t->self, 8, t->owner)
           && pointer(read, t->guest, 0, image + AC6_PLAYER_TYPE)
           && pointer(read, t->guest, 8, t->other);
}

static bool undo(void) {
    if (!borrow.lens)
        return true;
    bool restored = false;
    uintptr_t p, lens;
    TandemRead read = optics.read;
    ViewPose live;
    if (locate(&p, &lens) && p == borrow.camera && lens == borrow.lens && GET(lens, 0x10, live)
        && !memcmp(&live, &borrow.placed, sizeof(live)))
        restored = output(lens, &borrow.original);
    borrow.lens = 0;
    atomic_fetch_add(&optics.loan, 1);
    return restored;
}

#include "pilot/camera/chase.h"

static void camera_update(uintptr_t step, uintptr_t ctx) {
    /* Runs exclusively on the camera owner's own step. Release the previous
       result before the game calculates the next one. Never undo a newer
       matrix that the game has already replaced. */
    bool restored = undo();
    uint32_t source = 0;
    uintptr_t camera = 0, lens = 0;
    TandemRead read = optics.read;
    bool ready = atomic_load(&optics.armed) && step && ctx && locate(&camera, &lens)
                 && GET(camera, 0x28, source) && (restored || (source & 63u));
    optics.original(step, ctx);
    if (atomic_load(&hud.enabled) && !atomic_load(&optics.armed))
        project_contact(campaign_millis(), false);
    if (!ready || !atomic_load(&optics.armed)
        || atomic_flag_test_and_set_explicit(&optics.sync, memory_order_acquire)) {
        chase_cut();
        return;
    }
    if (!atomic_load(&optics.shown))
        chase_cut();
    CameraLease t = optics.lease;
    atomic_flag_clear_explicit(&optics.sync, memory_order_release);
    uintptr_t after, frame;
    ViewPose v;
    if (!actors(&t) || !locate(&after, &frame) || camera != after || lens != frame
        || !GET(lens, 0x10, v) || !valid_view(&v)) {
        atomic_fetch_add(&optics.rejected, 1);
        chase_cut();
        return;
    }
    int sign = handedness(&v);
    ViewPose watched = v;
    /* Render a continuing shot, not a replay of an expired network
       sample. Only the camera owner remembers which arm was on screen. */
    if (t.carry && !chase_continue(&t, campaign_millis())) {
        atomic_fetch_add(&optics.rejected, 1);
        chase_cut();
        return;
    }
    /* No fresh lens packet? Use AC6's own camera arm around the
       simulated wingmate. No network position, rotation, focal length
       or pilot transform is written into either character. */
    if ((t.fallback && !pack_view(&v, t.local, &t.q)) || !unpack(&t.q, &watched)
        || handedness(&watched) != sign) {
        atomic_fetch_add(&optics.rejected, 1);
        chase_cut();
        return;
    }
    /* Take the target again on the camera's step; the pilot callback
       can run a full update earlier. Blend only two observed local
       centers from this life. Never extrapolate an unseen position. */
    uintptr_t part = 0;
    int32_t live[3];
    if (!actor_position(optics.image, read, t.guest, &part, live) || part != t.body
        || !pointer(read, t.guest, 8, t.other)
        || !chase_pose(&t, live, campaign_millis(), &watched)) {
        atomic_fetch_add(&optics.rejected, 1);
        chase_cut();
        return;
    }
    atomic_store(&optics.shown_life, 0);
    atomic_fetch_add(&optics.loan, 1); /* odd while this lens is borrowed */
    if (!valid_view(&watched) || !atomic_load(&optics.armed) || !output(lens, &watched)) {
        atomic_fetch_add(&optics.loan, 1);
        atomic_fetch_add(&optics.rejected, 1);
        chase_cut();
        return;
    }
    borrow.original = v;
    borrow.placed = watched;
    borrow.camera = camera;
    borrow.lens = lens;
    if (t.carry)
        atomic_fetch_add(&optics.carried, 1);
    atomic_fetch_add(&optics.copies, 1);
    if (t.fallback)
        atomic_fetch_add(&optics.translated, 1);
    atomic_store(&optics.shown_actor, t.guest);
    atomic_store(&optics.shown_handle, t.other);
    atomic_store(&optics.shown_life, t.life);
    atomic_store_explicit(&optics.shown, campaign_millis(), memory_order_release);
}

bool camera_install(uintptr_t image, TandemRead read) {
    static const struct {
        unsigned rva;
        uint64_t bytes;
    } checks[] = {{0x6f1980, 0x83485708245c8948ULL}, {0x6ef560, 0x1d840fc308418b48ULL},
                  {0x6ef808, 0x2f048bfffd0643e8ULL}, {0x6ef8b8, 0x245c8b48c0286383ULL},
                  {0x6bfef6, 0x1047290f1043280fULL}, {0x6bff0e, 0x245c8b48404b280fULL},
                  {0x1bd1cc, 0x48005347ad058d48ULL}, {0x128fb9d, 0x49026474ac058d48ULL}};

    if (optics.installed)
        return true;
    for (unsigned i = 0; i < sizeof(checks) / sizeof(checks[0]); i++)
        if (!pointer(read, image, checks[i].rva, checks[i].bytes))
            return false;
    uintptr_t v[6];
    if (!GET(image, CC_SLOT - 16, v) || v[0] != image + 0x6f1910 || v[1] != image + 0x37d4308
        || v[2] != image + CC_METHOD || v[3] != image + 0x37d4338 || v[4] != image + 0x6f1890
        || v[5] != image + 0x37d4370)
        return false;
    optics.image = image;
    optics.read = read;
    optics.original = (CameraMethod)(image + CC_METHOD);
    optics.installed = campaign_slot(image, CC_SLOT, CC_METHOD, (void *)camera_update, true);
    return optics.installed;
}

bool camera_available(void) {
    return optics.installed;
}

bool camera_presented(void) {
    uint64_t at = atomic_load_explicit(&optics.shown, memory_order_acquire),
             now = campaign_millis();
    return atomic_load(&optics.armed) && at && now >= at && now - at < 250;
}

bool camera_subject(uint64_t life, uintptr_t *actor, uint64_t *handle) {
    /* Presentation is downstream of actual lens output. Do not take
       the camera lock or let a read interrupt the next camera step. */
    unsigned at = atomic_load(&optics.loan);
    if (!life || !(at & 1) || !camera_presented() || life != atomic_load(&optics.shown_life))
        return false;
    uintptr_t p = atomic_load(&optics.shown_actor);
    uint64_t key = atomic_load(&optics.shown_handle);
    if (!p || !key || (uint32_t)key == UINT32_MAX || at != atomic_load(&optics.loan))
        return false;
    *actor = p;
    *handle = key;
    return true;
}

bool camera_following(void) {
    return slate.follow && camera_presented();
}

/* Read the finished AC6 viewport once, not one lens lookup per actor.
   A point in the view cone is not proof that a wall doesn't hide it.
   Changes to the loan, camera, lens or watched incarnation cancel it. */
void camera_view(Campaign *campaign) {
    campaign->view.at = 0;
    if (campaign->host || !campaign->engine || !campaign->linked || !campaign->world
        || !campaign->synced || !campaign->state || !campaign->guest || !optics.installed
        || !optics.read || campaign->image != optics.image
        || campaign->state->gate != GATE_INACTIVE)
        return;
    unsigned generation = atomic_load(&optics.loan);
    if (campaign->down) {
        uintptr_t actor;
        uint64_t key;
        if (campaign->peer_down || !camera_subject(campaign->held_life, &actor, &key)
            || actor != campaign->guest->actor || key != campaign->guest->handle)
            return;
    } else if ((generation & 1) || atomic_load(&optics.armed))
        return;
    TandemRead read = optics.read;
    uintptr_t camera, lens;
    Viewport box;
    double height, ratio, depth;
    if (!locate(&camera, &lens) || !GET(lens, 16, box) || !pointer(read, camera, 8, lens)
        || !pointer(read, optics.image, CC_ROOT, camera) || generation != atomic_load(&optics.loan)
        || !view_parameters(&box, &height, &ratio, &depth))
        return;
    const int32_t *eye = campaign->down ? campaign->peer_xyz : campaign->state->xyz1000;
    double diff = 0;
    for (unsigned j = 0; j < 3; j++) {
        double d = box.view.v[3][j] - eye[j] * .001;
        diff += d * d;
    }
    if (!(diff <= 250. * 250.))
        return;
    campaign->view = (PlayView){.at = campaign->now,
                                .half_height = (float)height,
                                .half_width = (float)(height * ratio),
                                .near_z = (float)depth};
    for (unsigned j = 0; j < 4; j++)
        memcpy(campaign->view.row[j], box.view.v[j], sizeof campaign->view.row[j]);
}

static void disable(void) {
    atomic_store_explicit(&optics.armed, false, memory_order_release);
    atomic_store(&optics.shown, 0);
    atomic_store(&optics.shown_life, 0);
}

static void scope(const Campaign *campaign) {
    uint32_t episode = campaign->down ? recovery_spectator_id(campaign) : 0;
    if (slate.episode == episode && slate.room == campaign->room && slate.epoch == campaign->epoch
        && slate.peer == campaign->peer_epoch && slate.scene == campaign->scene)
        return;
    disable();
    memset(&slate, 0, sizeof(slate));
    slate.room = campaign->room;
    slate.epoch = campaign->epoch;
    slate.peer = campaign->peer_epoch;
    slate.scene = campaign->scene;
    slate.episode = episode;
    atomic_store(&hud.enabled, false);
    atomic_store(&hud.stamp, 0);
}

bool camera_receive(const Campaign *campaign, const TcHead *header, const void *data,
                    uint64_t due) {
    if (!header || !data || header->reliable || header->bytes != sizeof(ViewSample) || !due
        || due > campaign->now + 500 || (due < campaign->now && campaign->now - due > CC_AGE))
        return false;
    if (!campaign->linked || !campaign->down || campaign->peer_down || !campaign->world
        || !campaign->synced)
        return true;
    ViewSample q;
    memcpy(&q, data, sizeof(q));
    ViewPose pose = {0};
    if (q.to != campaign->epoch || !q.episode || q.reserved || !unpack(&q, &pose))
        return false;
    scope(campaign);
    if (q.episode != slate.episode)
        return true; /* a delayed packet from an earlier KO */
    /* A camera returning after a gap must not interpolate across the
       outage, or turn back towards an arm from a previous character. */
    if (slate.latest && (campaign->now < slate.latest || campaign->now - slate.latest > CC_AGE))
        slate.count = 0;
    unsigned n = slate.count;
    if (n && slate.history[n - 1].when >= due)
        return true;
    if (n == CC_COUNT) {
        memmove(slate.history, slate.history + 1, (CC_COUNT - 1) * sizeof(MovingLens));
        --n;
    }
    slate.history[n] = (MovingLens){due, q};
    slate.count = n + 1;
    slate.latest = campaign->now;
    return true;
}

static void relay(const Campaign *campaign) {
    if (slate.sent && campaign->now - slate.sent < 15)
        return;
    TandemRead read = optics.read;
    uintptr_t camera, lens;
    ViewPose p;
    ViewSample q = {.to = campaign->peer_epoch, .episode = recovery_spectator_id(campaign)};
    /* On a fast role change a previous borrowed view might not have
       been restored yet. Never bounce that view back to its owner. */
    unsigned generation = atomic_load(&optics.loan);
    if (!(generation & 1) && q.episode && locate(&camera, &lens) && GET(lens, 16, p)
        && pack_view(&p, campaign->state->xyz1000, &q) && atomic_load(&optics.loan) == generation
        && campaign->send(CP_CAMERA, &q, sizeof(q), false))
        slate.sent = campaign->now;
}

void camera_step(const Campaign *campaign) {
    scope(campaign);
    track_contact(campaign);
    static uint64_t last;
    if (campaign->report && campaign->now - last >= 5000) {
        unsigned seen = atomic_exchange(&hud.on, 0), edge = atomic_exchange(&hud.off, 0),
                 bad = atomic_exchange(&hud.bad, 0);
        if (seen || edge || bad)
            campaign->report("pilot.marker", seen, edge, bad);
        last = campaign->now;
    }
    /* Owner orientation normally comes from the paired lens. If it
       dries up, jumping first to the local view around the survivor,
       then all the way to the wreck, then back to the survivor made
       three hard cuts per hitch. A fresh, independent KO echo can
       maintain the existing shot for the short presentation gap.
       Nothing here makes the stale pose playable or starts a shot. */
    bool carry =
        campaign->watch_contact && campaign->down && !campaign->peer_down && campaign->guest
        && campaign->pin && campaign->self && campaign->state && campaign->scene
        && campaign->peer_scene == campaign->scene && campaign->state->gate == GATE_INACTIVE
        && campaign->guest->actor == slate.actor && campaign->guest->handle == slate.tracked
        && slate.episode && slate.count && slate.latest && campaign->now >= slate.latest
        && campaign->now - slate.latest < CP_LABEL_MS
        && (!campaign->synced || campaign->now - slate.latest > CC_AGE) && camera_following();
    if (!optics.installed || !campaign->engine || !campaign->world || !campaign->linked
        || (!campaign->synced && !carry) || !campaign->guest || !campaign->pin || !player_linked()
        || campaign->peer_down || !campaign->down) {
        disable();
        /* Never carry another pilot's viewpoint through a team wipe,
           load, clip, reseat or link gap. Require a fresh sample. */
        slate.latest = slate.began = 0;
        slate.count = 0;
        slate.actor = 0;
        slate.tracked = 0;
        if (!campaign->down || campaign->peer_down)
            slate.follow = slate.disabled = false;
        if (optics.installed && campaign->engine && campaign->world && campaign->linked
            && campaign->synced && campaign->guest && campaign->pin && player_linked()
            && campaign->peer_down && !campaign->down)
            relay(campaign);
        return;
    }
    if (slate.actor
        && (slate.actor != campaign->guest->actor || slate.tracked != campaign->guest->handle)) {
        disable();
        slate.latest = slate.began = 0;
        slate.count = 0;
    }
    slate.actor = campaign->guest->actor;
    slate.tracked = campaign->guest->handle;
    if (!slate.disabled) {
        slate.disabled = true;
        slate.follow = true;
        slate.changed = atomic_load(&optics.copies);
        slate.errors = atomic_load(&optics.rejected);
        slate.extra = atomic_load(&optics.translated);
        slate.bridged = atomic_load(&optics.carried);
        slate.diagnosed = 0;
    }
    if (!slate.began)
        slate.began = campaign->now;
    /* A pilot who looked back at the wreck must not strand a team
       transfer. Only a live request for a missing passenger event can
       bring the view back. Movement still requires a delivered view. */
    if (campaign->watch_contact && story_waiting_for_passenger(campaign)) {
        slate.follow = true;
        if (campaign->action == CAMPAIGN_SPECTATE)
            campaign->notice("Following wingmate during transfer.", 2000);
    } else if (campaign->action == CAMPAIGN_SPECTATE) {
        slate.follow = !slate.follow;
        campaign->notice(slate.follow ? "Switching to wingmate." : "Returned to your AC.", 2500);
    }
    bool fallback =
        !carry
        && (!slate.count || campaign->now < slate.latest || campaign->now - slate.latest > CC_AGE);
    if (!slate.follow || !campaign->state || (fallback && campaign->now - slate.began < CC_AGE)) {
        disable();
        return;
    }
    ViewSample q = {0};
    if (!fallback && !carry) {
        unsigned pos = 0;
        while (pos + 1 < slate.count && slate.history[pos + 1].when <= campaign->now)
            pos++;
        q = slate.history[pos].q;
        if (pos + 1 < slate.count)
            q = blend(&slate.history[pos], &slate.history[pos + 1], campaign->now);
    }
    CameraLease t = {.self = campaign->self->actor,
                     .guest = campaign->guest->actor,
                     .mgr = campaign->self->manager,
                     .map = campaign->self->world,
                     .session = campaign->pin->session,
                     .owner = campaign->pin->local_handle,
                     .other = campaign->guest->handle,
                     .body = campaign->guest->physics,
                     .room = campaign->room,
                     .epoch = campaign->epoch,
                     .peer = campaign->peer_epoch,
                     .scene = campaign->scene,
                     .episode = slate.episode,
                     .life = campaign->held_life,
                     .until = campaign->now + 160,
                     .q = q,
                     .fallback = fallback,
                     .carry = carry};
    if (carry && t.until - slate.latest > CP_LABEL_MS)
        t.until = slate.latest + CP_LABEL_MS;
    memcpy(t.local, campaign->state->xyz1000, sizeof(t.local));
    uintptr_t body = 0;
    /* The wire carries a camera arm, not a freestanding destination.
       Never fall back to a network position while AC6 is replacing
       the physical body. Wait for a confirmed local target instead. */
    if (!actor_position(campaign->image, campaign->read, t.guest, &body, t.xyz)
        || body != campaign->guest->physics || !pointer(campaign->read, t.guest, 8, t.other)) {
        disable();
        return;
    }
    if (atomic_flag_test_and_set_explicit(&optics.sync, memory_order_acquire))
        return;
    optics.lease = t;
    atomic_flag_clear_explicit(&optics.sync, memory_order_release);
    atomic_store_explicit(&optics.armed, true, memory_order_release);
    if (!slate.diagnosed || campaign->now - slate.diagnosed > 1400) {
        unsigned received = atomic_load(&optics.copies), failed = atomic_load(&optics.rejected);
        campaign->report("pilot.watch", received - slate.changed, failed - slate.errors,
                         slate.count);
        unsigned extra = atomic_load(&optics.translated);
        unsigned carried = atomic_load(&optics.carried);
        if (carried != slate.bridged)
            campaign->report("pilot.follow", carried - slate.bridged, carry, camera_following());
        slate.bridged = carried;
        if (fallback || extra != slate.extra)
            campaign->report("pilot.local-view", extra - slate.extra, fallback, camera_following());
        slate.diagnosed = campaign->now;
        slate.changed = received;
        slate.errors = failed;
        slate.extra = extra;
    }
}
