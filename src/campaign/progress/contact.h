#ifndef TANDEM_STORY_CONTACT_H
#define TANDEM_STORY_CONTACT_H

/* A movie, a reading session, a solo activity, a dead passenger and a
   map handoff can all intentionally lack a live motion stream. Only
   watch a stable pair already moving in the same cell. The presence of
   a retained guest or a linked Steam friend alone is not evidence. */
static bool contact_attempt(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return local->live && local->live == peer->live && local->duo.state == DUO_FLYING
           && peer->duo.state == DUO_FLYING && local->duo.ticket
           && local->duo.ticket == peer->duo.ticket && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->scene == campaign->peer_scene
           && campaign->epoch == local->epoch && campaign->peer_epoch == peer->epoch
           && !local->menu_mode && !peer->menu_mode && !local->pending && !peer->pending
           && !story.exit.active && !story.departure.pending && !finish_signals() && !local->handoff
           && !peer->handoff && !failed_sortie();
}

static bool contact_flight(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return local->focus && peer->focus && campaign->world && !local->down && !peer->down
           && !campaign->peer_down && !local->pause && !peer->pause && !story.input.reader.waiting
           && !story.input.reader.local && !open_page(read_kind(local->reading.page))
           && !open_page(read_kind(peer->reading.page)) && !local->film && !peer->film
           && !story.cinema.held && !cine_handoff(&local->cue) && !cine_handoff(&peer->cue)
           && !reel_busy(&local->reel) && !reel_busy(&peer->reel);
}

static void contact_tick(const Campaign *campaign) {
    DuoMotion *q = &story.motion;
    DuoDeparture *departure = &story.departure;
    DuoWire *w = &story.me.duo;
    bool was = q->hold, woke = duo_verifying(q);
    if (!contact_attempt(campaign)) {
        if (was || woke)
            story.urgent = true;
        *q = (DuoMotion){0};
        return;
    }
    if (q->local != campaign->epoch || q->peer != campaign->peer_epoch || q->ticket != w->ticket
        || q->cell != campaign->scene
        || (q->handle && campaign->guest && q->handle != campaign->guest->handle)) {
        *q = (DuoMotion){.local = campaign->epoch,
                         .peer = campaign->peer_epoch,
                         .ticket = w->ticket,
                         .cell = campaign->scene};
    }
    uint64_t now = campaign->now;
    /* A legitimate pause may last minutes. Do not charge it as loss,
       but don't turn it into a new admission either. If the stream was
       already established, remember how much grace was really left.
       A first load or replaced actor has no such obligation. */
    if (!contact_flight(campaign)) {
        if (q->armed)
            q->suspended = now;
        q->warm = q->wake = q->stepped = 0;
        q->armed = q->hold = q->remote = q->checking = false;
        if (was || woke)
            story.urgent = true;
        return;
    }
    if (q->suspended) {
        if (now >= q->suspended)
            q->excluded += now - q->suspended;
        q->suspended = 0;
        q->armed = true;
    }
    /* This is NOT an echo of the other pilot's hold. Two reflected
       waits can never prove that either stream has recovered. */
    q->remote = story.peer.duo.activity == DUO_BUFFERING;
    q->checking = story.peer.duo.activity == DUO_WAKING;
    bool live = recent(now, campaign->pose_data, DUO_HICCUP);
    uint64_t gap = now >= q->proof && now - q->proof >= q->excluded ? now - q->proof - q->excluded
                                                                    : UINT64_MAX;
    if (!q->armed) {
        if (campaign->engine && campaign->guest && campaign->synced && live
            && story_approved(campaign) && !field_action(story.me.plan.kind)
            && !field_action(story.peer.plan.kind)) {
            if (!q->warm) {
                q->warm = now;
                q->handle = campaign->guest->handle;
                q->proof = campaign->pose_data;
            } else if (!recent(now, q->warm, 180) && campaign->pose_data > q->proof) {
                q->armed = true;
                q->proof = campaign->pose_data;
            }
        } else if (campaign->engine)
            q->warm = 0;
    } else if (gap >= DUO_GRACE) {
        /* A long blackout is a broken attempt, including a backlog
           arriving on the first tick after the deadline. Use the same
           explicit regroup as a broken story link. No automatic exit. */
        trace(campaign, "duo.motion-lost", story.me.live, gap, campaign->scene);
        story.issue = ISSUE_REGROUP;
        departure->eligible = false;
        departure->interrupted = true;
        w->state = DUO_RECOVER;
        *q = (DuoMotion){0};
        story.urgent = true;
        note(campaign, "Motion contact lost. Restart together or return to the garage.");
        return;
    } else if (live) {
        if (q->stalled)
            trace(campaign, "duo.motion-back", story.me.live, now - q->stalled,
                  now - campaign->pose_data);
        q->proof = campaign->pose_data;
        q->excluded = 0;
        q->hold = false;
        q->stalled = q->wake = q->stepped = 0;
    } else if (gap >= DUO_HICCUP) {
        if (!q->stalled) {
            q->stalled = now;
            trace(campaign, "duo.motion-wait", story.me.live, gap, campaign->scene);
        }
        /* A paused game may no longer run player_tick. Wake once on
           a fresh round trip on that exact queue, never on a heartbeat.
           No simulated effects until two real poses have crossed. A
           worker that can only answer probes cannot keep a fight alive. */
        if (!q->wake && story_approved(campaign) && campaign->pose_path >= q->stalled
            && recent(now, campaign->pose_path, DUO_HICCUP))
            q->wake = now;
        /* Time spent waiting for the game thread to resume isn't a
           failed engine sample. Start the single verification window
           on the first actual unpaused game update. The ten-second
           deadline above still runs even with only a worker alive. */
        if (q->wake && !q->stepped && campaign->engine && !atomic_load(&control.waiting))
            q->stepped = now;
        q->hold = !q->wake || (q->stepped && !recent(now, q->stepped, DUO_HICCUP));
    }
    if (was != q->hold || woke != duo_verifying(q))
        story.urgent = true;
    if (q->hold)
        w->activity = DUO_BUFFERING;
    else if (duo_verifying(q))
        w->activity = DUO_WAKING;
    if (q->hold || q->remote || q->wake || q->checking) {
        if (!story.issue)
            story.issue = ISSUE_MOTION;
        say("Waiting for both ACs to reconnect. Choose Mission to regroup.");
    }
}
#endif
