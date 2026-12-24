/* Evaluate only current, ordinary walkers. Busy or missing feedback
   cannot vote for a change. Keep the decision in the same immutable
   publication as the controller: both motion consumers see one owner. */
static bool od_body_translation(ODDock *dock, const ODLease *lease, const WLive *live,
                                OUSettlement *state) {
    const OURequest *q = &lease->course;
    if (!q->interval || q->frame.kind != OU_WALK || lease->ref.ac || w_proxy(lease->index)) {
        *state = (OUSettlement){0};
        return false;
    }
    OUReceipt previous = {0};
    double error = 0.;
    for (unsigned k = 0; k < 3; ++k) {
        double d = q->reference[k] - 1000. * live->pos[k];
        error += d * d;
    }
    if (!state->since && state->serial != lease->serial && error >= 6000. * 6000. && od_try(dock)) {
        previous = dock->previous;
        od_drop(dock);
    }
    bool match = previous.ready && previous.revision == lease->revision
                 && previous.actor == lease->ref.actor && previous.body == lease->ref.body
                 && previous.handle == lease->ref.handle && previous.cmd == lease->remote;
    return ou_settle(state, q, match ? &previous : NULL, live->pos);
}

/* Validate the body and current streams before publishing control to an actor.
   A busy reader and a rejected binding have different reacquisition rules. */
static enum DriveResult od_publish(const Campaign *campaign, unsigned n, uintptr_t motor,
                                   const WLive *live) {
    unsigned i = (unsigned)od.map.first + n;
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const WRef *actor_ref = &track->ref;
    const ODInbox *inbox = od.inbox + n;
    const ODDrive *drive = &inbox->data;
    const WFrame *frame = &remote->latest;
    TandemRead read = campaign->read;
    uint64_t at = w_sample_at(inbox->seen, inbox->lag);
    if (inbox->frame <= track->resume_floor || inbox->sequence <= remote->mover_frame
        || !md_expected(campaign, i) || !wl_owner_ok(i, track->bound_to)
        || !w_recent(campaign->now, at, OD_LAG) || at <= track->bound)
        return DRIVE_OUT_OF_SCOPE;
    if (drive->aim.family != actor_ref->ac || track->bound_to != drive->life || remote->series < 2
        || frame->lifetime != drive->life || drive->life == track->dead_handled
        || frame->key != drive->key || track->terminal || remote->when < track->bound
        || live->spawn != drive->pose.placement || frame->placement != live->spawn
        || frame->maximum != (uint32_t)live->ap.maximum || !frame->health
        || !(frame->flags & W_ACTIVE)
        || (frame->flags & (W_DEFEAT | W_HIDDEN | W_DRAINED | W_SETTLING)))
        return DRIVE_BODY_MISMATCH;
    if (!w_recent(campaign->now, w_motion_at(remote), OD_LAG)
        || !w_recent(campaign->now, track->authority, OD_LAG))
        return DRIVE_STALE_AUTHORITY;
    ODLease lease = {.index = i,
                     .serial = inbox->sequence,
                     .incarnation = drive->life,
                     .manager = campaign->self->manager,
                     .primary = campaign->self->actor,
                     .partner = campaign->guest->actor,
                     .partner_id = campaign->guest->handle,
                     .remote = motor,
                     .ref = *actor_ref,
                     .revision = atomic_load_explicit(&w_revision, memory_order_acquire)};
    if (!GET(actor_ref->actor, 0xa8, lease.key))
        return DRIVE_KEY_UNREADABLE;
    _Alignas(16) ODNativePose local = {0};
    ((ODExport)(w_image + OD_EXPORT))(&local, actor_ref->actor);
    if (local.carrier != -1)
        return DRIVE_LOCAL_CARRIED;
    if (local.area == UINT32_MAX)
        return DRIVE_NO_AREA;
    lease.pose.area = local.area;
    lease.pose.carrier = -1;
    od.raw[n] = (int)local.area;
    _Alignas(16) float goal[4] = {0, 0, 0, 1};
    for (unsigned j = 0; j < 3; j++) {
        goal[j] = (float)(drive->pose.point[j] * .001 + campaign->center[j]);
        lease.pose.rot[j] = (float)(drive->pose.angle[j] * .0001);
    }
    if (!((ODResolve)(w_image + 0xb2f5e0))(lease.pose.pos, goal, &lease.pose.area))
        return DRIVE_TRANSFORM_FAILED;
    /* Keep the ride smooth but don't advance a shot, graph or aim
       past an unconsumed host health / placement observation. */
    bool future = !ct_ready(campaign, i, drive->life, inbox->frame);
    if (future)
        ++ws.timing.drive;
    lease.travel_only = future || (frame->flags & W_ACS_HELD)
                        || inbox->frame < remote->reaction_edge
                        || drive->body < track->body_received || drive->body < frame->body_epoch
                        || (frame->body_epoch == drive->body && drive->order.row.rows
                            && memcmp(&frame->body, &drive->order.row, sizeof frame->body));
    if (!lease.travel_only)
        od_rebuild(campaign, drive, &lease);
    lease.stride = drive->stride;
    lease.hold_gait = w_driven[i] || (frame->flags & W_ACS_HELD)
                      || (lease.travel_only && !(future && ct_same_stride(campaign, i, inbox)));
    uintptr_t cmd = 0;
    enum DriveResult reason = od_seat_check(&lease, &cmd, true);
    if (reason)
        return reason;
    uint32_t mode;
    if (!GET(actor_ref->actor, 0x4278, mode) || mode > 1)
        return DRIVE_SUSPENDED;
    if (mode == 1)
        atomic_fetch_add(&od.slot[n].spaced, 1);
    if (!od_resolved(&lease)) {
        for (unsigned j = 0; j < 4; j++) {
            ODLocal *target = j < 2 ? &lease.lane[j] : &lease.output.lock[j - 2];
            if (target->actor
                && ((ODLookup)(w_image + 0x97f220))(lease.manager, &target->handle)
                       != target->actor) {
                *target = (ODLocal){0};
                lease.output.unresolved |= 1u << j;
            }
        }
        if (!lease.output.lock[0].actor)
            memset(lease.output.offset, 0, sizeof lease.output.offset);
        if (!od_resolved(&lease))
            return DRIVE_UNRESOLVED_TARGET;
    }
    _Alignas(16) float check[4] = {0}, delta[4] = {0};
    if (!((ODResolve)(w_image + 0xb2f520))(check, lease.pose.pos, &lease.pose.area))
        return DRIVE_COORDINATES_UNREADABLE;
    for (unsigned j = 0; j < 3; j++)
        if (!(fabsf(check[j] - goal[j]) < .06f))
            return DRIVE_TRANSFORM_MISMATCH;
    for (unsigned j = 0; j < 3; j++)
        delta[j] = check[j] - live->pos[j];
    if (od_length(delta) > 120000)
        return DRIVE_FAR_FROM_ACTOR;
    for (unsigned j = 0; j < 3; j++)
        delta[j] = check[j] - (float)(campaign->center[j] + .001 * frame->point[j]);
    if (od_length(delta) > 120000)
        return DRIVE_FAR_FROM_FRAME;
    uint64_t oldest = at < w_motion_at(remote) ? at : w_motion_at(remote);
    if (track->authority < oldest)
        oldest = track->authority;
    lease.expires = w_clock() + (OD_TTL - (campaign->now - oldest));
    ODDock *dock = &od.slot[n];
    if (od.life[n] != track->life || campaign->now < dock->rest)
        return DRIVE_REACQUIRING;
    if (!od_qualified(dock, track, remote, inbox, &lease, campaign->now))
        return DRIVE_NEED_SECOND_SAMPLE;
    lease.tenure = oj_admit(&dock->identity, actor_ref);
    if (!mode && !lease.travel_only) {
        if (cmd == motor)
            od_join_order(campaign, i, dock, inbox);
        if (drive->body == frame->body_epoch)
            og_retake(campaign, i, track, remote, dock, &lease, cmd);
        if (cmd == motor)
            of_plan(campaign, i, dock, inbox, &lease);
    } else {

        if (cmd == motor)
            atomic_fetch_add(&dock->parked, 1);
    }
    /* Publish only a candidate. The band's CURRENT value is assigned
       after selection. Defer movement eligibility to actual service. */
    if (cmd == motor && OU_APPLY)
        ou_plan(campaign, i, inbox, &lease);
    if (OB_ADVANCE && !lease.travel_only && !mode && cmd == motor && ob_bound(dock, actor_ref)
        && od.life[n] == track->life && w_keep(actor_ref, read)) {
        for (unsigned j = 0; j < W_MOUNTS; j++) {
            const WPart *next = ob_next(campaign->now, track, remote, inbox, j);
            const OLBeat *beat = dock->beat + j;
            if (OL_TIMED && !next && beat->held && beat->held < campaign->now
                && w_recent(campaign->now, beat->held, 45)
                && ob_live(campaign->now, track, remote, j)
                && w_recent(campaign->now, w_motion_at(remote), 79)
                && (beat->order >> 32) == track->part_received[j] && beat->span == dock->span
                && beat->tenure == lease.tenure && beat->epoch == lease.revision
                && beat->body == frame->body_epoch && beat->life == track->bound_to
                && frame->arms[j].entries == track->part_received[j] + 1u
                && !memcmp(&frame->arms[j], drive->arms + j, sizeof(WPart)))
                next = &frame->arms[j];
            if (!next || next->entries <= track->part_received[j])
                continue;
            /* w_issue_part requires a unique row in THIS native graph
               and no pending local transition. If busy, do not overwrite
               the pending request and do not acknowledge it. */
            bool ok = w_issue_part(campaign, w_track(i), j, next);
            if (campaign->report && ok)
                campaign->report("ob.edge", i, j, next->entries);
        }
    }
    if (!lease.travel_only)
        og_lanes(campaign, track, frame, inbox, &lease);
    if (!od_number(dock) && !++dock->span)
        dock->span++;
    if (lease.course.stamp)
        lease.course.interval = dock->span;
    OUSettlement next = dock->settlement;
    lease.body_translation = od_body_translation(dock, &lease, live, &next);
    if (!od_post(dock, &lease))
        return DRIVE_PUBLISHER_BUSY;
    if (next.reversals > dock->settlement.reversals
        || (!dock->settlement.since && lease.body_translation))
        dock->path.returns++;
    if (!!dock->settlement.since != lease.body_translation) {
        steer_retire(i);
        if (campaign->report)
            campaign->report("od.settle", i, lease.body_translation, lease.incarnation);
    }
    dock->settlement = next;
    dock->admission.exposed = lease.expires;
    if (!lease.travel_only)
        ol_time(campaign, i, dock, inbox, &lease);
    return DRIVE_OK;
}

/* Keep acquisition timing identical in the paired and replay drivers.
   A busy publication is not a rejection. A controller permission
   change needs a fresh stability interval before reacquisition. */
static void od_resolve_publication(ODDock *dock, uint64_t now, int result) {
    if (result == DRIVE_OK || result == DRIVE_PUBLISHER_BUSY)
        return;
    atomic_store(&dock->serial, 0);
    if (result != DRIVE_NEED_SECOND_SAMPLE)
        dock->qualify = 0;

    if (drive_requires_recheck(result))
        dock->rest = now + DRIVE_RECHECK_MS;
}

static bool od_owner(unsigned i, const WRef *actor_ref, bool *body_translation) {
    if (!atomic_load(&od.ready) || ws.mission != od.mission)
        return false;
    int j = or_seat(od.map, i);
    if (j < 0)
        return false;
    ODDock *dock = od.slot + j;
    ODLease lease;
    uintptr_t cmd;
    TandemRead read = od.read;
    /* The previous visit may still have a command selected after its
       authority expired. Recognition alone must not suppress the normal
       positioning/attention path for this frame or a replacement. */
    bool active =
        actor_ref && actor_ref->actor && atomic_load(&dock->engaged) && od_load(dock, &lease)
        && lease.index == i && lease.incarnation == w_track(i)->bound_to
        && w_same_ref(actor_ref, &lease.ref) && od.life[j] == w_track(i)->life && od.life[j]
        && atomic_load(&dock->actor) == actor_ref->actor && GET(actor_ref->control, 0x58, cmd)
        && cmd && cmd == lease.remote && cmd == atomic_load(&dock->remote);
    if (active && body_translation)
        *body_translation = lease.body_translation;
    return active;
}

static bool od_owns(unsigned i, const WRef *actor_ref) {
    return od_owner(i, actor_ref, NULL);
}
