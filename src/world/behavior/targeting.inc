/* Resolve local focus and proposed goals against the current pilot pair. */
static bool w_goal(const Campaign *campaign, uint64_t handle, uint64_t *key) {
    uint64_t pilot;
    TandemRead read = campaign->read;
    if ((uint32_t)handle == UINT32_MAX) {
        *key = W_NO_TARGET;
        return true;
    }
    if (!GET(campaign->self->actor, 8, pilot))
        return false;
    if (handle == pilot) {
        *key = W_PLAYER;
        return true;
    }
    if (handle == campaign->guest->handle) {
        *key = W_PARTNER;
        return true;
    }
    int other = w_by_handle(handle);
    if (other < 0)
        return false;
    *key = w_slots[other];
    return true;
}

/* Recognition adds a candidate; it is not an order. Do not reset the game's priorities. */
static void w_suggest(const Campaign *campaign, WTrack *track, uint64_t expected) {
    const WRef *actor_ref = &track->ref;
    if (!expected || expected == actor_ref->handle || ((expected >> 28) & 15) != 1
        || (campaign->down && campaign->peer_down)
        || w_recent(campaign->now, track->last_target, track->sought == expected ? 300 : WB_POLL))
        return;
    TandemRead read = campaign->read;
    uintptr_t system, again;
    uint64_t observed, other;
    if (!w_focus(read, actor_ref, campaign->image, &system, &observed))
        return;
    if (observed == expected) {
        track->sought = expected;
        track->last_target = campaign->now;
        return;
    }
    if (!w_focus(read, actor_ref, campaign->image, &again, &other) || again != system
        || other != observed || !w_keep(actor_ref, read) || !w_anchors(campaign))
        return;
    w_path.attention(system, expected);
    track->sought = expected;
    track->last_target = campaign->now;
    ws.aim++;
}

/* These are local AI focus observations, not shots. A successful
   candidate rejection by itself does not establish a target change. */
static void w_sight(const Campaign *campaign, WTrack *track, uint64_t focus) {
    if (campaign->down == campaign->peer_down) {
        track->tracking = track->tracked = track->disabled = 0;
        return;
    }
    TandemRead read = campaign->read;
    uint64_t pilot;
    if (!GET(campaign->self->actor, 8, pilot))
        return;
    uint64_t offline = campaign->down ? pilot : campaign->guest->handle;
    ws.sight_read++;
    if (!focus || focus != offline) {
        track->tracking = track->tracked = track->disabled = 0;
        return;
    }
    if (!w_hostile(read, campaign->self->actor, track->ref.actor))
        return;
    ws.sight_down++;
    if (track->disabled != offline || !w_recent(campaign->now, track->tracked, 1100)) {
        track->tracking = campaign->now;
        track->disabled = offline;
    }
    track->tracked = campaign->now;
    if (w_recent(campaign->now, track->tracking, 1600))
        return;
    ws.sight_stuck++;
    if (campaign->report && !w_recent(campaign->now, track->noticed, 2500)) {
        campaign->report("npc.still-locked", w_catalog_index(track),
                         campaign->now - track->tracking, campaign->down ? 1 : 2);
        track->noticed = campaign->now;
    }
}

static uint64_t w_intent_until(const WRemote *remote) {
    uint64_t at = w_sample_at(remote->when, remote->intent);
    return at && at < UINT64_MAX - W_AUTH_MS ? at + W_AUTH_MS : 0;
}

/* A pilot KO invalidates the previous preference on both peers. Only a
   hostile still pursuing that exact disabled pilot may seek the survivor.
   Recognition is not a readback: do not advertise a successful handoff. */
static bool w_redirect(const Campaign *campaign, WTrack *track, uintptr_t system, uint64_t observed,
                       uint64_t age) {
    if (campaign->down == campaign->peer_down || !observed)
        return false;
    TandemRead read = campaign->read;
    uint64_t pilot;
    if (!GET(campaign->self->actor, 8, pilot)
        || observed != (campaign->down ? pilot : campaign->guest->handle)
        || !w_hostile(read, campaign->self->actor, track->ref.actor))
        return false;
    uint64_t expected = campaign->down ? campaign->guest->handle : pilot;
    unsigned before = ws.aim;
    w_suggest(campaign, track, expected);
    if (before != ws.aim)
        ws.redirects++;
    unsigned index = (unsigned)(w_catalog_index(track));
    w_bias_offer(campaign, index, system, pilot, expected, age,
                 campaign->host ? UINT64_MAX : w_intent_until(w_remote(index)));
    return true;
}
