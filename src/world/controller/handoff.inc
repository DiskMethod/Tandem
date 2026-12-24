/* Once per actual controller acquisition, reconcile an action the old
   executor left behind. Two fresh same-life samples of the same epoch
   are required. Never re-enter a matching row, repeat a request, clear
   a pending request, or turn a routine late packet into a takeover. */
static void og_retake(const Campaign *campaign, unsigned i, const WTrack *track,
                      const WRemote *remote, ODDock *dock, const ODLease *lease, uintptr_t motor) {
    uint32_t acquired = atomic_load(&dock->recover);
    if (!acquired || motor != lease->remote || acquired > lease->serial)
        return;
    const WFrame *frame = &remote->latest;
    const WRef *actor_ref = &track->ref;
    if (frame->body_epoch != track->body_received || !frame->body.rows || remote->series < 2
        || remote->previous.lifetime != frame->lifetime
        || remote->previous.body_epoch != frame->body_epoch || !(remote->previous.flags & W_ACTIVE)
        || (frame->flags & (W_ACS_HELD | W_HIDDEN))
        || memcmp(&frame->body, &remote->previous.body, sizeof(frame->body))
        || !w_recent(campaign->now, w_prior_at(remote), OD_LAG)
        || w_prior_at(remote) >= w_motion_at(remote))
        return;
    TandemRead read = campaign->read;
    uint32_t now;
    int row = w_resolve(read, actor_ref->act, true, 0, frame->body);
    if (row < 0 || !GET(actor_ref->act, 0x30, now) || !w_keep(actor_ref, read)
        || !w_owned(campaign->image, read, actor_ref->act, W_ACTION, actor_ref->actor)
        || !atomic_compare_exchange_strong(&dock->recover, &acquired, 0))
        return;
    if (now == (unsigned)row)
        return;
    float input = frame->parameter;
    w_path.body(actor_ref->act, (unsigned)row, &input);
    ++ws.actions;
    if (campaign->report)
        campaign->report("og.join", i, now, row);
}

/* The continuous drive and a full world snapshot have independent
   schedules. Advance by ONE body transition only, on an already
   admitted graph. This does not advance position/AP/target lifetime
   or reevaluate an old reaction. The same request consumer handles
   both sources and will ignore the later copy of the same entry. */
static bool od_next_order(const Campaign *campaign, const WTrack *track, const WRemote *remote,
                          const ODInbox *inbox) {
    const ODDrive *drive = &inbox->data;
    const WFrame *frame = &remote->latest;
    uint64_t sample = w_sample_at(inbox->seen, inbox->lag);
    return !campaign->host && drive->order.row.rows && track->body_received
           && frame->body_epoch == track->body_received && drive->body > track->body_received
           && drive->body - track->body_received == 1 && remote->frame
           && inbox->sequence > remote->frame && remote->series >= 2 && track->bound_to
           && frame->lifetime == track->bound_to && drive->life == frame->lifetime
           && drive->key == frame->key && drive->pose.placement == frame->placement
           && frame->body.rows && (frame->flags & W_ACTIVE)
           && !(frame->flags & (W_ACS_HELD | W_HIDDEN | W_DRAINED | W_SETTLING | W_DEFEAT))
           && !track->terminal && !track->inert && !track->reaction.held && !track->reaction.waiting
           && sample > track->bound && sample >= w_motion_at(remote)
           && w_recent(campaign->now, sample, 79)
           && w_recent(campaign->now, w_motion_at(remote), OD_LAG)
           && w_recent(campaign->now, track->authority, OD_LAG);
}

static void od_join_order(const Campaign *campaign, unsigned i, ODDock *dock,
                          const ODInbox *inbox) {
    WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const ODDrive *drive = &inbox->data;
    if (!od_next_order(campaign, track, remote, inbox) || !ob_bound(dock, &track->ref)
        || !w_lock_pair(campaign->read, &track->ref, 0) || !w_keep(&track->ref, campaign->read))
        return;
    WFrame selected = remote->latest;
    selected.body = drive->order.row;
    selected.body_epoch = drive->body;
    selected.parameter = drive->order.parameter;
    w_body_order(campaign, i, &selected);
    if (track->body_received == drive->body && campaign->report)
        campaign->report("od.order", i, drive->body, drive->order.row.stamp);
}

/* Require motion and decisions to advance independently. A repeated datagram cannot substitute for
 * a second distinct sample or extend a lease. */
static bool od_qualified(ODDock *dock, const WTrack *track, const WRemote *remote,
                         const ODInbox *inbox, const ODLease *lease, uint64_t now) {
    ODAdmission *b = &dock->admission;
    if (!dock->qualify || b->handle != lease->ref.handle || b->life != track->life
        || b->owner != lease->incarnation || b->revision != lease->revision
        || b->area != lease->pose.area || b->placement != inbox->data.pose.placement
        || now < dock->qualify || (od_number(dock) && w_clock() >= b->exposed)) {
        atomic_store(&dock->serial, 0);
        atomic_store(&dock->recover, 0);
        atomic_store(&dock->engaged, 0);
        atomic_store(&dock->taken, 0);
        atomic_store(&dock->moving, false);
        dock->clock = (OFTracker){0};
        dock->observed_clock = 0;
        dock->qualify = now;
        *b = (ODAdmission){.handle = lease->ref.handle,
                           .sampled = inbox->last_sample,
                           .source = inbox->sequence,
                           .frame = remote->frame,
                           .life = track->life,
                           .owner = lease->incarnation,
                           .revision = lease->revision,
                           .area = lease->pose.area,
                           .placement = inbox->data.pose.placement};
        return false;
    }
    if (od_number(dock))
        return true;
    return now > dock->qualify && inbox->sequence > b->source && inbox->last_sample > b->sampled
           && remote->frame > b->frame && remote->series >= 2
           && w_motion_at(remote) > w_prior_at(remote)
           && remote->previous.lifetime == remote->latest.lifetime
           && remote->previous.placement == remote->latest.placement
           && (remote->previous.flags & W_ACTIVE) && w_recent(now, w_prior_at(remote), W_POSE_MS);
}

/* A full packet can be here while the native AP readback is still
   waiting. Permit only the same measured gait on the same graph. This
   does not extend the old receipt or start a transition. Inspect the
   native body only after the cheap continuity checks pass. */
static bool ct_kept_gait(const Campaign *campaign, unsigned i, const ODInbox *inbox) {
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const WTimeline *v = &track->timeline;
    const WFrame *frame = &remote->latest;
    if (!track->verified || !ct_owned(track, inbox->data.life) || !v->at.ap || !frame->health
        || !(frame->flags & W_ACTIVE) || track->terminal || track->inert || track->seen != ws.sweep
        || track->movement.kind != MOVE_DRIVE || track->movement.transitioning
        || w_staged_member(campaign->staged, i) || campaign->motion_hold
        || track->last_frame != remote->frame || v->at.frame >= remote->frame
        || v->at.frame <= track->resume_floor || v->at.frame < remote->mover_frame
        || remote->mover != MOVE_DRIVE || v->spawn != frame->placement || frame->base != v->base
        || frame->maximum != v->at.maximum || v->at.life != frame->lifetime
        || track->bound_to != v->at.life || remote->vital_edge <= v->at.frame
        || inbox->frame < v->at.frame || !w_recent(campaign->now, v->sample, OD_LAG))
        return false;
    WRow body;
    uint32_t count;
    float parameter;
    int32_t pending;
    uint8_t edge;
    return w_row(campaign->read, track->ref.act, true, 0, &body, &count, &parameter, &pending,
                 &edge)
           && pending == -1 && !memcmp(&body, &frame->body, sizeof body)
           && w_keep(&track->ref, campaign->read);
}

/* A withheld weapon is not a reason to freeze the legs. Only an
   already integrated, unchanged locomotion graph can take its next
   stride separately; NEVER advance a graph in this mode. */
static bool ct_same_stride(const Campaign *campaign, unsigned i, const ODInbox *inbox) {
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const ODDrive *drive = &inbox->data;
    const WFrame *frame = &remote->latest;
    return inbox->frame > track->resume_floor && inbox->frame >= remote->reaction_edge
           && frame->body.rows && frame->body_epoch && drive->body == frame->body_epoch
           && drive->body == track->body_received
           && !memcmp(&frame->body, &drive->order.row, sizeof frame->body)
           && !track->choreography.waiting && !(frame->flags & W_ACS_HELD)
           && !track->reaction.waiting && !track->reaction.held
           && track->timeline.action == drive->body && track->timeline.driver == MOVE_DRIVE
           && !track->timeline.stagger
           && ((inbox->frame > remote->frame && ct_ready(campaign, i, drive->life, remote->frame))
               || ct_kept_gait(campaign, i, inbox));
}
