#ifndef TANDEM_STATION_METER_H
#define TANDEM_STATION_METER_H

/* Serial campaign thread only. A confirmed local round permits
   timing observation; it never authorizes a round, hit or new trigger. */
enum { OL_TIMED = 1 };

static inline OLTarget ol_target(const ODDrive *drive) {
    return (OLTarget){
        {drive->lane[0].role, drive->lane[1].role, drive->held, drive->aim.trigger},
        {drive->lane[0].life, drive->lane[1].life, drive->held_life, drive->aim.life}};
}

static bool ol_port(const ODDock *dock, unsigned i, const WTrack *track) {
    return track == w_track(i) && track->bound_to && track->ref.actor && !track->terminal
           && !track->inert && atomic_load(&od.ready) && atomic_load(&dock->engaged)
           && atomic_load(&dock->actor) == track->ref.actor && od_number(dock) && dock->span
           && dock->identity.handle == track->ref.handle && dock->identity.act == track->ref.act;
}

static void ol_time(const Campaign *campaign, unsigned i, ODDock *dock, const ODInbox *inbox,
                    const ODLease *lease) {
    if (!OL_TIMED)
        return;
    const WTrack *track = w_track(i);
    const ODDrive *drive = &inbox->data;
    if (!ol_port(dock, i, track))
        return;
    OLTarget target = ol_target(drive);
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        OLBeat *b = dock->beat + j;
        if (b->held == campaign->now)
            continue;
        const OGLane *local = lease->lanes + j;
        const WPart *part = drive->arms + j;
        uint64_t stamp = inbox->last_sample;
        if (!local->accepted_at || !local->native_entry || local->entries != part->entries
            || memcmp(&local->owner, &part->row, sizeof(WRow)) || !stamp || !lease->tenure
            || track->bound_to != drive->life || drive->body != track->body_received) {
            *b = (OLBeat){0};
            continue;
        }
        uint64_t order = ((uint64_t)part->entries << 32) | part->row.stamp;
        if (b->order != order || b->life != drive->life || b->epoch != lease->revision
            || b->span != dock->span || b->tenure != lease->tenure || b->body != drive->body
            || memcmp(&b->target, &target, sizeof target) || stamp < b->last
            || stamp - b->last > 55)
            *b = (OLBeat){.order = order,
                          .target = target,
                          .first = stamp,
                          .offered = campaign->now,
                          .tenure = lease->tenure,
                          .epoch = lease->revision,
                          .span = dock->span,
                          .life = drive->life,
                          .body = drive->body};
        b->last = stamp;
        if (!b->began && ol_trigger(campaign->read, track, j, false) == order)
            b->began = campaign->now;
    }
}

static void ol_launched(const Campaign *campaign, unsigned i, unsigned hand) {
    if (!OL_TIMED || hand >= W_MOUNTS || i >= W_MAX)
        return;
    int n = or_seat(od.map, i);
    if (n < 0)
        return;
    ODDock *dock = od.slot + n;
    OLBeat *b = dock->beat + hand;
    const WTrack *track = w_track(i);
    if (b->order && b->began && !b->held && !b->fired && ol_port(dock, i, track)
        && b->span == dock->span && b->epoch == atomic_load(&w_revision)
        && b->life == track->bound_to
        && b->order == ol_trigger(campaign->read, track, hand, false)) {
        b->fired = true;
    }
}

/* The old action has been witnessed for longer on the sender than it
   has physically run here. Leave its very last dispatch to AC6, without
   lending the old controller a new ticket. Do not hold a new reaction,
   a gap in event order, an incapacitation or a change of body or target.
   Every call repeats the original actor and component checks. */
static bool ol_wait(const Campaign *campaign, const WTrack *track, unsigned j, const WPart *next) {
    if (!OL_TIMED || j >= W_MOUNTS || !track->bound_to || track->ref.map >= W_MAPS)
        return false;
    unsigned i = w_maps[track->ref.map].first + track->ref.index;
    int n = or_seat(od.map, i);
    if (n < 0 || i >= W_MAX || !campaign->now)
        return false;
    ODDock *dock = od.slot + n;
    OLBeat *b = dock->beat + j;
    if (!b->fired || (b->held && b->held != campaign->now) || !ol_port(dock, i, track))
        return false;
    const WRemote *remote = w_remote(i);
    const ODInbox *inbox = od.inbox + n;
    OLTarget target = ol_target(&inbox->data);
    if (memcmp(&b->target, &target, sizeof target) || !ob_live(campaign->now, track, remote, j)
        || !next->entries || track->part_received[j] + 1u != next->entries
        || (b->order >> 32) != track->part_received[j] || b->life != track->bound_to
        || b->tenure != dock->identity.number || b->span != dock->span
        || b->epoch != atomic_load(&w_revision) || track->body_received != b->body
        || inbox->data.body != b->body || inbox->data.key != w_slots[i]
        || inbox->data.life != b->life || inbox->data.pose.placement != remote->latest.placement
        || memcmp(&remote->latest.arms[j], next, sizeof(WPart))
        || memcmp(inbox->data.arms + j, next, sizeof(WPart)) || inbox->last_sample <= b->last
        || inbox->last_sample - b->last > 42 || !w_recent(campaign->now, w_motion_at(remote), 79)
        || !w_recent(campaign->now, w_sample_at(inbox->seen, inbox->lag), 79)
        || w_staged_member(campaign->staged, i) || remote->impact.reaction)
        return false;
    TandemRead read = campaign->read;
    float dt;
    ODLease lease;
    uintptr_t cmd;
    if (!GET(track->ref.actor, 0x180, dt) || !(dt >= .004f && dt <= .040f)
        || !ol_interval(b, campaign->now, (unsigned)lroundf(dt * 1000.f))
        || !ou_serviced(read, track->ref.actor, dt) || ol_trigger(read, track, j, false) != b->order
        || !od_load(dock, &lease) || lease.index != i || lease.ref.handle != track->ref.handle
        || !od_seat(&lease, &cmd) || cmd != lease.remote)
        return false;
    if (!b->held && campaign->report)
        campaign->report("ol.gap", i + ((int64_t)j << 16), b->last - b->first,
                         campaign->now - b->began);
    b->held = campaign->now;
    return true;
}
#endif
