#ifndef TANDEM_WORLD_REACTION_H
#define TANDEM_WORLD_REACTION_H

/* ACS buildup, hit reaction and overload are separate. An overload clears the live queues but keeps
 * their totals until exit. Never infer it from AP loss, a full gauge or a missing actor. */
static bool w_lock_pair(TandemRead read, const WRef *actor_ref, uint8_t expected) {
    uint8_t other, armed, check;
    return expected <= 1 && GET(actor_ref->damage, 0x1ad, other) && other == expected
           && GET(actor_ref->damage, 0x1c0, armed) && armed == expected
           && GET(actor_ref->damage, 0x135, check) && check == expected;
}

static void w_capture_reaction(const Campaign *campaign, const WTrack *track, WFrame *frame,
                               const WStress *stress, WImpact *out) {
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    bool lock = stress->locked != 0;
    if (frame->body_epoch && w_lock_pair(read, actor_ref, stress->locked)) {
        frame->flags |= W_ACS_KNOWN;
        if (lock)
            frame->flags |= W_ACS_HELD;
    }
    if (!out)
        return;
    WImpact g = {.key = frame->key, .lifetime = track->life, .maximum = frame->maximum};
    if (lock) {
        /* No timer is synthesized. The separately verified, frozen total
           fits in the stock full projection's 13-bit non-decaying field
           or is left to the game. Neither pilot's gauge uses this path. */
        int32_t check;
        if (!(frame->flags & W_ACS_HELD) || stress->pressure > 8191
            || (track->impact.reaction == frame->body_epoch
                && track->impact.total == (uint32_t)stress->pressure
                && w_recent(campaign->now, track->impact_at, 120))
            || !GET(actor_ref->damage, 0x1bc, g.time) || !GET(actor_ref->damage, 0x130, check)
            || check != stress->pressure || !w_lock_pair(read, actor_ref, 1))
            return;
        g.reaction = frame->body_epoch;
        g.total = (uint32_t)check;
        g.residual = (uint16_t)check;
        if (w_impact_ok(&g))
            *out = g;
    } else if ((track->impact.reaction || !w_recent(campaign->now, track->impact_at, 80))
               && (track->impact.reaction || track->impact.total || stress->pressure
                   || !w_recent(campaign->now, track->impact_at, 1100))
               && w_impact(read, actor_ref, &g) && w_lock_pair(read, actor_ref, 0)) {
        *out = g;
    }
}

/* Request a reaction through the body graph first. A delayed or rejected transition is not
 * permission to replay the impact. */
static bool w_apply_reaction(const Campaign *campaign, unsigned i, const WRemote *remote) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    const WFrame *frame = &remote->latest;
    WReaction *a = &track->reaction;
    TandemRead read = campaign->read;
    if (!(frame->flags & W_ACS_KNOWN))
        return !(frame->flags & W_ACS_HELD);
    uint8_t want = !!(frame->flags & W_ACS_HELD), current;
    if (!GET(actor_ref->damage, 0x135, current) || current > 1)
        return false;
    if (!want && !current && !a->held && !a->waiting)
        return true;
    if (!w_lock_pair(read, actor_ref, current))
        return false;
    if (want == current) {
        if (a->held != !!current) {
            if (current)
                ++ws.held;
            else
                ++ws.freed;
        }
        if (current)
            a->consumed = remote->reaction_edge;
        a->held = !!current;
        a->waiting = false;
        return true;
    }
    if (!a->waiting)
        ++ws.late;
    a->waiting = true;
    /* Body changes can happen during one continuous overload, and a
       second overload can legitimately reuse the same animation row.
       Consume the confirmed lock edge, not the body or graph identity. */
    if ((want && a->consumed == remote->reaction_edge) || remote->series < 2
        || !w_recent(campaign->now, w_prior_at(remote), W_POSE_MS)
        || w_prior_at(remote) >= w_motion_at(remote) || remote->before == remote->when
        || !(remote->previous.flags & W_ACS_KNOWN)
        || ((frame->flags ^ remote->previous.flags) & W_ACS_HELD)
        || frame->body_epoch != remote->previous.body_epoch
        || memcmp(&remote->previous.body, &frame->body, sizeof(frame->body))
        || !w_owned(campaign->image, read, actor_ref->act, W_ACTION, actor_ref->actor))
        return false;
    WRow row;
    uint32_t entries;
    float parameter;
    int32_t pending;
    uint8_t pulse, local;
    if (!w_row(read, actor_ref->act, true, 0, &row, &entries, &parameter, &pending, &pulse)
        || pending != -1 || !GET(actor_ref->act, 0x1cd, local) || local > 1)
        return false;
    if (memcmp(&row, &frame->body, sizeof(row)) || local != want) {
        /* A locally rejected request or a speculative local stagger can
           need a second *native* transition. Do not restart on every frame. */
        if (track->body_received == frame->body_epoch && a->request != remote->reaction_edge
            && !w_recent(campaign->now, a->at, 90)) {
            int index = w_resolve(read, actor_ref->act, true, 0, frame->body);
            if (index >= 0 && w_keep(actor_ref, read)) {
                float input = frame->parameter;
                a->request = remote->reaction_edge;
                a->at = campaign->now;
                w_path.body(actor_ref->act, (uint32_t)index, &input);
                ++ws.reaction_retry;
            }
        }
        return false;
    }
    WSpan first, second;
    uintptr_t globals;
    WLive live;
    int32_t count;
    if (!w_path.reaction || !w_current(campaign, i, &live) || !w_playing(&live)
        || (live.blocked & 1) || frame->maximum != (uint32_t)live.ap.maximum
        || frame->base != (uint32_t)live.ap.base || !GET(actor_ref->damage, 0xd0, first)
        || !w_terms(first) || !GET(actor_ref->damage, 0x148, second) || !w_terms(second)
        || !GET(actor_ref->damage, 0x1c4, count) || count < 0 || count >= 99999999
        || !GET(campaign->image, 0x4e25d60, globals) || !valid(globals)
        || !valid(w_path.settings(globals, 3)) || !w_keep(actor_ref, read)
        || !w_lock_pair(read, actor_ref, current) || !GET(actor_ref->act, 0x1cd, local)
        || local != want)
        return false;
    w_path.reaction(actor_ref->damage, want);
    if (!w_keep(actor_ref, read) || !w_lock_pair(read, actor_ref, want)) {
        ++ws.reaction_rejects;
        return false;
    }
    if (want) {
        a->consumed = remote->reaction_edge;
        ++ws.held;
    } else
        ++ws.freed;
    a->held = !!want;
    a->waiting = false;
    ++ws.reacted;
    return true;
}
#endif
