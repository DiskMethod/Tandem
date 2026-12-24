#ifndef TANDEM_PLAYER_PROJECTION_H
#define TANDEM_PLAYER_PROJECTION_H

/* Project through the final local camera using its own vertical field of view and aspect ratio.
 * Never project against the other pilot's viewport. */
typedef struct {
    uint8_t selector, pad[3];
    float values[8];
} LensField;

typedef struct {
    ViewPose view;
    LensField angle, aspect, near_plane;
} Viewport;

_Static_assert(sizeof(LensField) == 36 && offsetof(Viewport, near_plane) == 0x88,
               "camera controls");

typedef struct {
    int32_t point[3];
    uint32_t scene;
    uint64_t until, room, epoch, peer, handle, generation;
} Contact;

static struct {
    atomic_flag lock;
    atomic_bool enabled;
    Contact target;
    atomic_uint_fast64_t stamp;
    atomic_uint on, off, bad;
} hud = {.lock = ATOMIC_FLAG_INIT};

static float lens_value(const LensField *p) {
    return p->selector == 1 ? p->values[1] : p->selector == 0 ? p->values[6] : -1.f;
}

static bool view_parameters(const Viewport *v, double *half, double *aspect, double *near_z) {
    double fov = lens_value(&v->angle), ratio = lens_value(&v->aspect),
           min_depth = lens_value(&v->near_plane);
    if (!valid_view(&v->view)
        || !(fov > .08 && fov < 3.10 && ratio > .3 && ratio < 6. && min_depth >= 0
             && min_depth < 500.))
        return false;
    *half = tan(fov * .5);
    *aspect = ratio;
    *near_z = min_depth;
    return true;
}

static int project_point(const Viewport *v, const float point[3], float *u, float *w) {
    const ViewPose *q = &v->view;
    double half, ratio, min_depth;
    if (!view_parameters(v, &half, &ratio, &min_depth))
        return MARK_ABSENT;
    float delta[4] = {0};
    for (unsigned i = 0; i < 3; i++)
        delta[i] = point[i] - q->v[3][i];
    double z = dot(q->v[2], delta);
    if (!isfinite(z))
        return MARK_ABSENT;
    if (z <= min_depth || z < .01)
        return MARK_OFFSCREEN;
    double scale = .5 / (z * half);
    double x = .5 + dot(q->v[0], delta) * scale / ratio;
    double y = .5 - dot(q->v[1], delta) * scale;
    if (!isfinite(x) || !isfinite(y))
        return MARK_ABSENT;
    *u = (float)x;
    *w = (float)y;
    return x >= 0 && x <= 1 && y >= 0 && y <= 1 ? MARK_VISIBLE : MARK_OFFSCREEN;
}

/* For a visible point the existing two 16-bit components are nonzero.
   Reserve the high component zero for a camera-relative edge direction
   in the very same atomic snapshot. No time/angle tear at screen edges.
   offscreen angles follow the projected ray in physical pixels (the
   viewport aspect cancels the lens aspect). Behind, keep the side and
   fold negative depth towards the bottom rather than inverting X on a
   perspective divide. A target high behind still carries a REAR cue. */
static uint32_t edge_direction(const ViewPose *q, const float body[3]) {
    float delta[4] = {0};
    for (unsigned j = 0; j < 3; j++)
        delta[j] = body[j] - q->v[3][j];
    double right = dot(q->v[0], delta), up = dot(q->v[1], delta), z = dot(q->v[2], delta);
    if (!isfinite(right) || !isfinite(up) || !isfinite(z)
        || (fabs(right) < .01 && fabs(up) < .01 && fabs(z) < .01))
        return 0;
    double vertical = up + fmin(0., z);
    if (fabs(right) < .01 && fabs(vertical) < .01) {
        if (z >= 0)
            return 0;
        vertical = -1.;
    }
    int deg = (int)lround(atan2(right, vertical) * 57.29577951308232);
    return (unsigned)(deg + 181) | (z < 0 ? 512u : 0u);
}

static void finish_contact(uint64_t generation, uint64_t value, bool refresh) {
    if (atomic_flag_test_and_set_explicit(&hud.lock, memory_order_acquire))
        return;
    /* A newer actor sample wins over either projection path. In the
       other direction, a late catch-up must never overwrite a complete
       camera tick that ran while it was measuring the lens. */
    if (atomic_load(&hud.enabled) && hud.target.generation == generation) {
        if (refresh) {
            uint_fast64_t blank = 0;
            if (value)
                atomic_compare_exchange_strong(&hud.stamp, &blank, value);
        } else
            atomic_store_explicit(&hud.stamp, value, memory_order_release);
    }
    atomic_flag_clear_explicit(&hud.lock, memory_order_release);
}

static void project_contact(uint64_t now, bool refresh) {
    if (!atomic_load(&hud.enabled)
        || atomic_flag_test_and_set_explicit(&hud.lock, memory_order_acquire))
        return;
    Contact sample = hud.target;
    atomic_flag_clear_explicit(&hud.lock, memory_order_release);
    if (now >= sample.until || sample.until - now > 140)
        return;
    unsigned loan = atomic_load(&optics.loan);
    if ((loan & 1) || atomic_load(&optics.armed))
        return;
    TandemRead read = optics.read;
    uintptr_t camera, lens;
    Viewport controls;
    float x = -1, y = -1, point[3];
    unsigned state = MARK_ABSENT;
    uint32_t packed = 0;
    if (locate(&camera, &lens) && GET(lens, 16, controls) && pointer(read, camera, 8, lens)
        && pointer(read, optics.image, CC_ROOT, camera)) {
        for (unsigned j = 0; j < 3; j++)
            point[j] = (float)(sample.point[j] * .001);
        /* Anchor just above the body. For a close AC whose top is out
           of frame, keep the indicator at the edge only if the body
           itself is visible. Never fold a behind-camera point forward. */
        point[1] += 12.f;
        state = project_point(&controls, point, &x, &y);
        if (state == MARK_OFFSCREEN) {
            point[1] -= 7.f;
            float body_x, body_y;
            if (project_point(&controls, point, &body_x, &body_y) == MARK_VISIBLE) {
                x = body_x;
                y = fminf(body_y, fmaxf(0.f, y));
                state = MARK_VISIBLE;
            } else if (!(packed = edge_direction(&controls.view, point)))
                state = MARK_ABSENT;
        }
    }
    if (loan != atomic_load(&optics.loan) || atomic_load(&optics.armed))
        return;
    if (state == MARK_ABSENT) {
        atomic_fetch_add(&hud.bad, 1);
        finish_contact(sample.generation, 0, refresh);
        return;
    }
    if (state == MARK_VISIBLE) {
        uint32_t a = 1u + (uint32_t)lroundf(x * 65533.f), b = 1u + (uint32_t)lroundf(y * 65533.f);
        packed = (a << 16) | b;
        atomic_fetch_add(&hud.on, 1);
    } else
        atomic_fetch_add(&hud.off, 1);
    finish_contact(sample.generation, (now << 32) | packed, refresh);
}

static void track_contact(const Campaign *campaign) {
    uintptr_t body;
    Contact next = {.until = campaign->now + 140,
                    .scene = campaign->scene,
                    .room = campaign->room,
                    .epoch = campaign->epoch,
                    .peer = campaign->peer_epoch};
    if (!optics.installed || !campaign->engine || !campaign->world || !campaign->room
        || !campaign->linked || (!campaign->synced && !campaign->tag_gap) || campaign->down
        || campaign->peer_down || !campaign->guest || !campaign->pin || !campaign->self
        || campaign->guest->actor == campaign->self->actor || !player_linked()
        || !campaign->guest->handle
        || !pointer(campaign->read, campaign->guest->actor, 8, campaign->guest->handle)
        || !actor_position(campaign->image, campaign->read, campaign->guest->actor, &body,
                           next.point)
        || body != campaign->guest->physics
        || !pointer(campaign->read, campaign->guest->actor, 8, campaign->guest->handle)) {
        atomic_store(&hud.enabled, false);
        atomic_store(&hud.stamp, 0);
        return;
    }
    next.handle = campaign->guest->handle;
    if (atomic_flag_test_and_set_explicit(&hud.lock, memory_order_acquire))
        return;
    bool same = atomic_load(&hud.enabled) && next.room == hud.target.room
                && next.epoch == hud.target.epoch && next.peer == hud.target.peer
                && next.handle == hud.target.handle && next.scene == hud.target.scene;
    bool gap = campaign->now >= hud.target.until;
    if (!campaign->synced && (!same || gap)) {
        atomic_store(&hud.enabled, false);
        atomic_store(&hud.stamp, 0);
        atomic_flag_clear_explicit(&hud.lock, memory_order_release);
        return;
    }
    next.generation = hud.target.generation + 1;
    if (!same || gap)
        atomic_store(&hud.stamp, 0);
    hud.target = next;
    atomic_store(&hud.enabled, true);
    atomic_flag_clear_explicit(&hud.lock, memory_order_release);
    /* Following a display stall the first native HUD pass can precede
       CSCameraStep. Only on a confirmed continuation: project the
       freshly revalidated local body through the current game lens.
       Never redisplay the old screen position, extrapolate a player,
       read game state from the HUD thread or extend the 140/145 ms ages. */
    if (same && gap && campaign->synced)
        project_contact(campaign_millis(), true);
}

unsigned camera_marker(ContactMark *out) {
    uint64_t p = atomic_load_explicit(&hud.stamp, memory_order_acquire);
    if (out)
        *out = (ContactMark){0};
    if (!p || !atomic_load(&hud.enabled)
        || (uint32_t)campaign_millis() - (uint32_t)(p >> 32) >= 145)
        return MARK_ABSENT;
    if (!(uint16_t)(p >> 16)) {
        if (!(p & 511) || (p & 511) > 361)
            return MARK_ABSENT;
        if (out) {
            out->angle = (int)(p & 511) - 181;
            out->rear = (p & 512) != 0;
        }
        return MARK_OFFSCREEN;
    }
    if (out) {
        out->u = ((uint16_t)(p >> 16) - 1) / 65533.f;
        out->v = ((uint16_t)p - 1) / 65533.f;
    }
    return MARK_VISIBLE;
}
#endif
