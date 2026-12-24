#ifndef TANDEM_CHASE_H
#define TANDEM_CHASE_H

/* Camera-thread only. The camera follows a body in THIS simulation, not
   the unfiltered network stream or the location of the disabled pilot. */
static struct {
    uint64_t when, room, epoch, peer, other;
    uintptr_t map, body, actor;
    uint32_t scene, episode;
    int32_t last[3];
    ViewSample arm;
} chase_prior;

static void chase_cut(void) {
    chase_prior.when = 0;
}

static bool chase_same(const CameraLease *t, uint64_t now) {
    return chase_prior.when && now >= chase_prior.when && now - chase_prior.when < 70
           && chase_prior.room == t->room && chase_prior.map == t->map
           && chase_prior.peer == t->peer && chase_prior.epoch == t->epoch
           && chase_prior.other == t->other && chase_prior.body == t->body
           && chase_prior.actor == t->guest && chase_prior.scene == t->scene
           && chase_prior.episode == t->episode;
}

static bool chase_continue(CameraLease *t, uint64_t now) {
    if (!t->carry || t->fallback || !t->episode || now >= t->until || !chase_same(t, now)
        || chase_prior.arm.episode != t->episode || chase_prior.arm.to != t->epoch)
        return false;
    t->q = chase_prior.arm;
    return true;
}

static bool chase_pose(const CameraLease *t, const int32_t current[3], uint64_t now,
                       ViewPose *out) {
    double gap = 0, travel = 0, arm = 0;
    for (unsigned j = 0; j < 3; j++) {
        double shift = (double)current[j] - t->xyz[j],
               step = (double)current[j] - chase_prior.last[j];
        gap += shift * shift;
        travel += step * step;
        arm += (double)t->q.arm[j] * t->q.arm[j];
    }
    /* Don't straddle a space change between the two callbacks. */
    if (gap > 45000. * 45000.) {
        chase_prior.when = 0;
        return false;
    }
    double blend = 0;
    if (!t->fallback && t->episode && now > chase_prior.when && chase_same(t, now) && travel >= 1.
        && travel < 24000. * 24000.) {
        /* Alternate short/long physics steps should not jerk the view.
           Never more than half a sample, 2.5 m, or 6% of the arm. */
        double limit = fmin(2500., sqrt(arm) * .6);
        blend = fmin(fmin(.5, 9. / (double)(now - chase_prior.when)), limit / sqrt(travel));
    }
    for (unsigned j = 0; j < 3; j++) {
        double center = (double)current[j] + ((double)chase_prior.last[j] - current[j]) * blend;
        out->v[3][j] = (float)(center * .001 + t->q.arm[j] * .01);
    }
    chase_prior.when = t->fallback ? 0 : now;
    chase_prior.episode = t->episode;
    chase_prior.epoch = t->epoch;
    chase_prior.room = t->room;
    chase_prior.map = t->map;
    chase_prior.peer = t->peer;
    chase_prior.body = t->body;
    chase_prior.scene = t->scene;
    chase_prior.other = t->other;
    chase_prior.actor = t->guest;
    chase_prior.arm = t->q;
    memcpy(chase_prior.last, current, sizeof chase_prior.last);
    return true;
}
#endif
