/* Validate and retire individual incarnations, not just slot numbers. */
static double w_distance(const float p[4], const int32_t q[3]) {
    double d = 0;
    for (unsigned i = 0; i < 3; i++) {
        double x = p[i] - q[i] * .001;
        d += x * x;
    }
    return d;
}

/* An identity mismatch revokes every local controller path immediately,
   including motion steering and the target preference. Retain the host
   fact and the old lifetime for a new pairing. An unreadable module is not
   a replacement, and nothing here authorizes a death or a new actor. */
static void w_release_actor(unsigned i, WTrack *track) {
    track->verified = 0;
    track->authority = 0;
    wc_offer(i, 0);
    md_yield(i);
    steer_retire(i);
    w_bias_drop(i);
    track->play.rolling = false;
    track->attention = (WAttention){0};
    if (track->bound_to) {
        WRemote *remote = w_remote(i);
        if (remote->frame > track->resume_floor)
            track->resume_floor = remote->frame;
        remote->glide = (WGlide){0};
    }
}

static bool w_current(const Campaign *campaign, unsigned i, WLive *live) {
    if (i >= W_MAX)
        return false;
    if (!w_slots[i])
        return w_proxy_current(campaign, i, live);
    WTrack *track = w_track(i);
    if (track->seen != ws.sweep || track->role_area >= ws.count || !track->ref.actor)
        return false;
    enum WIdentity id =
        w_recheck(campaign, &ws.index, &ws.areas[track->role_area], &track->ref, live);
    if (id == WI_DIFFERENT) {
        /* A new occupant or different template must not inherit the old
           receipt until the next scan. A lost read is not such proof. */
        w_release_actor(i, track);
    }
    bool ok = id == WI_SAME;
    track->verified = ok ? campaign->now : 0;
    if (ok) {
        wl_local(campaign, i, live);
        if (campaign->host)
            ct_inspect(track, live);
    }
    return ok;
}
