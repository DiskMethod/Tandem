/* Reconcile the target and animation of a current, eligible actor. */
static bool w_body_order(const Campaign *campaign, unsigned i, const WFrame *frame) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    if (!w_owned(campaign->image, read, actor_ref->act, W_ACTION, actor_ref->actor))
        return false;
    if (track->choreography.waiting && frame->body_epoch >= track->body_received)
        w_directed_check(campaign, i, frame);
    if (frame->body.rows && frame->body_epoch > track->body_received) {
        int row = w_resolve(read, actor_ref->act, true, 0, frame->body);
        uint32_t now;
        if (row >= 0 && GET(actor_ref->act, 0x30, now) && w_keep(actor_ref, read)) {
            bool changed = now != (unsigned)row
                           || (track->body_received != 0 && !og_echo(campaign, i, row, track));
            track->body_received = frame->body_epoch;
            if (changed) {
                float input = frame->parameter;
                w_directed_request(campaign, i, frame, now, row);
                w_path.body(actor_ref->act, (unsigned)row, &input);
                ws.actions++;
            }
        }
    }
    return true;
}

static void w_actions(const Campaign *campaign, unsigned i, const WFrame *frame) {
    WTrack *track = w_track(i);
    if (frame->body_epoch && frame->body_epoch < track->body_received)
        return;
    if (!w_body_order(campaign, i, frame))
        return;
    for (unsigned j = 0; j < W_MOUNTS; j++)
        if (!ob_superseded(campaign, i, frame, j))
            (void)w_issue_part(campaign, track, j, &frame->arms[j]);
}

static bool w_focus_due(const Campaign *campaign, const WTrack *track, const WFrame *frame) {
    return (track->focus_key != frame->focus
            || ((frame->focus || campaign->down != campaign->peer_down)
                && !w_recent(campaign->now, track->checked_focus, WB_POLL)));
}

static void w_attention(const Campaign *campaign, unsigned i, const WRemote *remote) {
    WTrack *track = w_track(i);
    const WFrame *frame = &remote->latest;
    const uint64_t at = w_motion_at(remote), before = w_prior_at(remote);
    uint64_t until = w_intent_until(remote);
    if (at < track->bound || !w_recent(campaign->now, at, W_POSE_MS) || until <= campaign->now
        || !w_focus_due(campaign, track, frame))
        return;
    if (track->focus_key != frame->focus)
        track->diverged = 0;
    track->focus_key = frame->focus;
    track->checked_focus = campaign->now;
    w_bias_drop(i);
    TandemRead read = campaign->read;
    uintptr_t sys;
    uint64_t observed, pilot;
    if (!w_focus(read, &track->ref, campaign->image, &sys, &observed)
        || !GET(campaign->self->actor, 8, pilot)) {
        w_director_trace(campaign, i, 0, false);
        return;
    }
    w_director_trace(campaign, i,
                     w_trace_role(campaign->host, observed, pilot, campaign->guest->handle), true);
    w_recognize(campaign, i, sys, observed);
    w_sight(campaign, track, observed);
    if (w_redirect(campaign, track, sys, observed, campaign->now - at))
        return;
    if (!(frame->flags & W_FOCUS) || !frame->focus)
        return;
    if (frame->focus > W_PARTNER) {
        /* Scripted combat between NPCs keeps ordinary recognition only. */
        w_suggest(campaign, track, world_handle(campaign, frame->focus));
        return;
    }
    if ((frame->focus == W_PLAYER ? campaign->peer_down : campaign->down)
        || !w_hostile(read, campaign->self->actor, track->ref.actor))
        return;
    uint64_t expected = frame->focus == W_PLAYER ? campaign->guest->handle : pilot;
    bool repeat = before >= track->bound && before < at && remote->before < remote->when
                  && w_recent(campaign->now, before, W_AUTH_MS)
                  && remote->previous.focus == frame->focus
                  && remote->previous.lifetime == frame->lifetime
                  && (remote->previous.flags & W_ACTIVE) && remote->previous.health;
    if (!repeat)
        track->checked_focus = 0;
    if (observed == expected) {
        track->diverged = 0;
        ws.focus_matches++;
    } else if (!track->diverged)
        track->diverged = campaign->now;
    else if (!w_recent(campaign->now, track->diverged, 1000)) {
        ws.focus_stalls++;
        if (campaign->report && !w_recent(campaign->now, track->noticed, 3000)) {
            unsigned actual = observed == pilot                     ? W_PARTNER
                              : observed == campaign->guest->handle ? W_PLAYER
                                                                    : 0;
            campaign->report("npc.focus-gap", i, 10 * frame->focus + actual,
                             campaign->now - track->diverged);
            track->noticed = campaign->now;
        }
    }
    ws.focus_samples++;
    /* Do not displace a local NPC, escort or other special target. Even
       on a pilot duel we wait for two distinct fresh host observations. */
    if (observed != pilot && observed != campaign->guest->handle
        && (uint32_t)observed != UINT32_MAX) {
        /* Ordinary AC6 targeting can legitimately select the recently
           converted drone here. Don't clear, replace or bias that NPC.
           When the sender repeatedly sees the pilot, let the game also
           recognize that live pilot. Never invite against a scripted
           target or a missing, original or unrelated mission ally. */
        if (repeat && track->diverged && !w_recent(campaign->now, track->diverged, 1000)
            && !w_recent(campaign->now, track->attention.invite, 1600)) {
            track->attention.invite = campaign->now;
            int other = w_by_handle(observed);
            const WArea *area = NULL;
            bool converted =
                other >= 0 && other != (int)i && wt_captured(campaign, (unsigned)other, 3)
                && (area = w_event_area(campaign)) && w_aligned(campaign, area, (unsigned)other);
            if (converted) {
                ++ws.angle_conflicts;
                w_suggest(campaign, track, expected);
            }
            if (campaign->report && (converted || w_recent(campaign->now, track->noticed, 80)))
                campaign->report("npc.focus-other", i, other, converted);
        }
        return;
    }
    w_suggest(campaign, track, expected);
    if (repeat && (observed == pilot || observed == campaign->guest->handle))
        w_bias_offer(campaign, i, sys, pilot, expected, campaign->now - at, until);
}
