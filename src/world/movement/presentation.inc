/* Separate local presentation from the host timeline and terminal events. */
static bool w_pose_early(const WTrack *track, uint64_t now, bool falling) {
    /* Terminal poses are intentionally absent from the live priority
       list. Do not accidentally halve their local cadence at 90/120 Hz. */
    return w_recent(now, track->last_motion,
                    (falling || track->pace.priority || track->pace.nearby) ? 5 : 12);
}

static void oa_adjust(unsigned, double);

static void w_pose(const Campaign *campaign, unsigned i, const WLive *live, const WRemote *remote) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    const WFrame *frame = &remote->latest;
    TandemRead read = campaign->read;
    uint64_t at = w_motion_at(remote), before = w_prior_at(remote);
    bool falling = !!(frame->flags & (W_DRAINED | W_SETTLING));
    if (!falling && md_local_motion(campaign, i, live, remote))
        return;
    bool settling = false;
    if (!falling && od_owner(i, actor_ref, &settling) && !settling)
        return;
    if (at < track->bound || !w_recent(campaign->now, at, W_POSE_MS)
        || w_pose_early(track, campaign->now, falling))
        return;
    if (falling && !w_fall_pair(campaign, i, remote, live))
        return;
    double sample = 1.;
    bool paired = before && at > before && at - before <= 180 && remote->when > remote->before
                  && before >= track->bound && ((remote->previous.flags & W_ACTIVE) || falling);
    if (paired) {
        double span = (double)(at - before);
        double phase = 1. + ((double)(campaign->now - at) - fmin(44., span)) / span;
        sample = fmin(1., fmax(0., phase));
        double traveled = 0;
        for (unsigned j = 0; j < 3; j++) {
            double d = (frame->point[j] - remote->previous.point[j]) * .001;
            traveled += d * d;
        }
        if (traveled > pow(90. + span * 2., 2))
            return; /* wait for a settled script warp */
    }
    WBlend blend = {remote->previous.point, frame->point, remote->previous.rotation,
                    frame->rotation, sample};
    if ((falling || (frame->flags & W_ACTIVE))
        && wg_read(&remote->glide, campaign->now, track->bound, &blend)) {
        ++ws.blends;
        if (campaign->now - remote->glide.at > wg_effective(&remote->glide, campaign->now))
            ++ws.underflows;
        sample = blend.phase;
    }
    _Alignas(16) float dest[4] = {0, 0, 0, 1}, q[4] = {0};
    double dot = 0, gap = 0, dist = 0;
    for (unsigned j = 0; j < 4; j++) {
        dot += blend.qb[j] * (double)blend.qa[j];
        if (j == 3)
            continue;
        double x = campaign->center[j] + .001 * (blend.a[j] * (1. - sample) + blend.b[j] * sample);
        if (!(fabs(x) <= 200000.))
            return;
        dest[j] = (float)x;
        gap += (x - live->pos[j]) * (x - live->pos[j]);
    }
    /* Do not accept a first-packet cross-map snap. Large changes also
       require two consistent active snapshots at this actor lifetime. */
    if (falling && gap > 160. * 160.)
        return;
    if (gap > 2500. * 2500.
        || (gap > 180. * 180.
            && (!paired || remote->series < 2 || !(remote->previous.flags & W_ACTIVE))))
        return;
    for (unsigned j = 0; j < 4; j++) {
        q[j] = (float)((blend.qa[j] * (dot < 0 ? -1. : 1.) * (1. - sample) + blend.qb[j] * sample)
                       / 32767.);
        dist += q[j] * (double)q[j];
    }
    if (!(dist > .48 && dist < 1.01))
        return;
    double facing = 0;
    for (unsigned j = 0; j < 4; j++) {
        q[j] = (float)(q[j] / sqrt(dist));
        facing += q[j] * (double)live->q[j];
    }
    if (!w_keep(actor_ref, read)
        || !w_owned(campaign->image, read, actor_ref->body, AC6_PHYSICS_TYPE, actor_ref->actor))
        return;
    if (settling) {
        /* The actor still gets native aim, turning, animation and fire.
           Only translation changes hands, with one bounded repayment. */
        double part = ou_catchup(campaign->now, track->last_motion, gap);
        for (unsigned j = 0; j < 3; ++j)
            dest[j] = (float)(live->pos[j] + part * (dest[j] - live->pos[j]));
    } else if (falling && gap > 14. * 14.) {
        /* Catch a residual over several local steps, not a 50 m snap
           on the first packet. The target is never a pilot or a prop. */
        double portion = 14. / sqrt(gap);
        for (unsigned j = 0; j < 3; j++)
            dest[j] = (float)(live->pos[j] + (dest[j] - live->pos[j]) * portion);
    }
    if (!falling)
        wm_travel(campaign, track, live->pos, dest);
    bool recover = false;
    bool guided = !falling && !settling && !md_owned(remote->mover)
                  && !md_owned(track->movement.kind)
                  && steer_offer(campaign, i, live, remote, dest, &gap, &recover);
    /* A real AC6 physics step has priority over a second absolute
       placement. Keep the existing convergence path for coarse errors,
       stale samples, unconfirmed controllers and all terminal motion. */
    bool absolute = !recover && gap > (guided ? 2.5 * 2.5 : .16 * .16);
    track->play.had_gap = guided && !absolute && gap > .25 * .25;
    if (!falling)
        wm_pose(campaign, track, guided, absolute);
    if (absolute) {
        oa_adjust(i, gap);
        w_path.position(actor_ref->body, dest);
        ++ws.pose;
    }
    if (!settling && fabs(facing) < .99987 && w_keep(actor_ref, read)) {
        /* Use the stock physics setter. It preserves the engine's choice
           between the full quaternion and yaw-only update. */
        w_path.rotation(actor_ref->body, q);
        ++ws.turn;
    }
    track->last_motion = campaign->now;
    if (falling && campaign->report && w_bar(i)
        && !w_recent(campaign->now, track->fall_diag, 550)) {
        track->fall_diag = campaign->now;
        WLive after;
        int64_t residual = -1;
        if (w_current(campaign, i, &after) && !after.ap.current && after.spawn == live->spawn) {
            double square = 0;
            for (unsigned j = 0; j < 3; j++) {
                double dx = ((double)after.pos[j] - campaign->center[j]) * 1000. - frame->point[j];
                square += dx * dx;
            }
            residual = llround(sqrt(square));
        }
        campaign->report("npc.fall", i, llround(sqrt(gap) * 1000.), residual);
    }
}
