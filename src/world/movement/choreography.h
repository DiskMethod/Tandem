#ifndef TANDEM_CHOREOGRAPHY_H
#define TANDEM_CHOREOGRAPHY_H

/* Queuing a local action is not proof that AC6 entered it. Distinguish
   acceptance, pending work, a native replacement and a dropped request.
   No state number, playback clock, actor address or raw animation travels
   on the wire. The existing host graph fingerprint is resolved locally. */
static void w_directed_check(const Campaign *campaign, unsigned i, const WFrame *frame) {
    WTrack *track = w_track(i);
    WBodyCheck *b = &track->choreography;
    if (!b->waiting)
        return;
    const WRemote *remote = w_remote(i);
    if (frame->body_epoch != b->epoch || !(frame->flags & W_ACTIVE)
        || (frame->flags & (W_ACS_HELD | W_HIDDEN)) || !track->bound_to
        || frame->lifetime != track->bound_to || !w_recent(campaign->now, b->requested, 580)
        || b->revision != atomic_load(&w_revision)
        || !w_recent(campaign->now, w_motion_at(remote), W_POSE_MS)
        || memcmp(&frame->body, &b->target, sizeof(b->target))) {
        b->waiting = false;
        ++ws.script_cut;
        return;
    }
    if (b->serial == remote->frame || w_recent(campaign->now, b->tested, 28))
        return;
    b->serial = remote->frame;
    b->tested = campaign->now;
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    WRow state;
    uint32_t entries = 0, index;
    float value;
    int32_t pending;
    uint8_t pulse;
    if (!w_row(read, actor_ref->act, true, 0, &state, &entries, &value, &pending, &pulse)
        || !GET(actor_ref->act, 0x30, index)) {
        b->waiting = false;
        ++ws.script_cut;
        return;
    }
    if (!memcmp(&state, &frame->body, sizeof(state))) {
        b->waiting = false;
        ++ws.script_seen;
        return;
    }
    /* Never interrupt a pending request or rewind another accepted
       transition. Never replay a same-row attack just for its effects. */
    if (index != b->from || pulse || (pending != -1 && pending != b->to)) {
        b->waiting = false;
        ++ws.script_cut;
        return;
    }
    if (pending != -1) {
        b->mismatch = 0;
        return;
    }
    if (++b->mismatch < 2 || b->retried || !(w_driven[i] & 2)
        || w_recent(campaign->now, b->requested, 165) || !remote->before
        || remote->before >= remote->when || !w_recent(campaign->now, w_prior_at(remote), W_AUTH_MS)
        || w_prior_at(remote) >= w_motion_at(remote) || remote->previous.lifetime != frame->lifetime
        || remote->previous.body_epoch != b->epoch
        || memcmp(&remote->previous.body, &frame->body, sizeof(frame->body))
        || !(remote->previous.flags & W_ACTIVE)
        || (remote->previous.flags & (W_ACS_HELD | W_HIDDEN)))
        return;
    int row = w_resolve(read, actor_ref->act, true, 0, frame->body);
    if (row < 0 || row != b->to || !GET(actor_ref->act, 0x30, index) || index != b->from
        || !w_keep(actor_ref, read)
        || !w_owned(campaign->image, read, actor_ref->act, W_ACTION, actor_ref->actor))
        return;
    float input = frame->parameter;
    b->retried = true;
    w_path.body(actor_ref->act, (unsigned)row, &input);
    ++ws.script_retry;
    ++ws.actions;
}

static void w_directed_request(const Campaign *campaign, unsigned i, const WFrame *frame,
                               unsigned from, int row) {
    WTrack *track = w_track(i);
    if (!w_driven[i] || (unsigned)row == from || !frame->body_epoch || !(frame->flags & W_ACTIVE)
        || (frame->flags & (W_ACS_HELD | W_HIDDEN)))
        return;
    track->choreography = (WBodyCheck){.requested = campaign->now,
                                       .target = frame->body,
                                       .epoch = frame->body_epoch,
                                       .revision = atomic_load(&w_revision),
                                       .serial = w_remote(i)->frame,
                                       .from = from,
                                       .to = row,
                                       .waiting = true};
}
#endif
