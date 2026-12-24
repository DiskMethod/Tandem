#ifndef STATION_MOTION_BASIS_H
#define STATION_MOTION_BASIS_H

/* The native command is not a motion receipt. A host can deliver perfect
   action records while its separate placement scheduler lets the matching
   actor go stale. A previous successful observation nominates that actor
   for service, never for admission, renewal of proof or execution. */
static bool ob_command(const Campaign *campaign, unsigned i, const WTrack *track) {
    if (!campaign->host || !od.active.count || od.attempt != campaign->epoch
        || od.party != campaign->peer_epoch || od.mission != campaign->mission || !track->life
        || !track->sent || !track->body || track->phase != W_ACTIVE || track->terminal
        || track->inert || track->drains || track->seen != ws.sweep
        || (campaign->down && campaign->peer_down) || w_staged_member(campaign->staged, i))
        return false;
    int n = or_seat(od.map, i);
    if (n < 0 || od.life[n] != track->life || od.reason[n])
        return false;
    const ODDrive *last = &od.inbox[n].data;
    return last->life == track->life && last->key == w_slots[i] && last->aim.family == track->ref.ac
           && last->body;
}

/* Use the established mover deadline and compete INSIDE normal airtime.
   The original renewal ramp protects the background. A command alone
   never corrects geometry, grants AP authority or extends a timeout. */
static unsigned ob_pressure(const Campaign *campaign, unsigned i, const WTrack *track,
                            unsigned age) {
    if (!track->authority || !age || campaign->now < track->authority
        || !ob_command(campaign, i, track))
        return 0;
    /* A failed capture is not a send. Aim for a third of the
       permitted gap, so one missed interval usually leaves room for
       a recovery. Use the existing foreground / urgent mover weights. */
    unsigned elapsed = (unsigned)fmin(60000., (double)(campaign->now - track->authority));
    int n = or_seat(od.map, i);
    if (n >= 0 && elapsed >= W_PERIOD && or_requested(campaign, (unsigned)n, true))
        return 7000000u + elapsed + 475u;
    if (elapsed < OD_LAG / 3)
        return 0;
    unsigned reserve = elapsed + ws.audience.step > OD_LAG / 2 ? 415 : 360;
    return 7000000u + elapsed + reserve;
}

static unsigned ob_background(const WTrack *track, unsigned age) {
    /* A pressure path also needs a way out for the rest of the fleet.
       Reserve a final two turns for owner capture and delivery, using
       the same age scale; never displace a first sighting or a death. */
    if (!od.active.count || !track->sent || track->phase != W_ACTIVE || track->drains
        || track->terminal || track->inert || age <= WP_RENEW)
        return 0;
    unsigned distance = age - WP_RENEW;
    return 7000000u + age + 4u * distance;
}

/* On a slower receiver a valid command and the accompanying motion
   can both be queued but in different service batches. Prioritize the
   due world row in the existing budget, behind AP, terminal and expiry
   work. Neither command nor calendar is authority to service a stale row. */
static bool ob_waiting(const Campaign *campaign, unsigned i, const WTrack *track,
                       const WRemote *remote) {
    if (campaign->host || !track->last_frame || !track->bound_to || track->inert || track->terminal
        || !track->life || !track->ref.actor || track->seen != ws.sweep
        || track->bound_to != remote->latest.lifetime || !(remote->latest.flags & W_ACTIVE)
        || !remote->latest.health
        || (remote->latest.flags & (W_HIDDEN | W_DEFEAT | W_DRAINED | W_SETTLING))
        || !w_recent(campaign->now, w_motion_at(remote), OD_LAG)
        || w_staged_member(campaign->staged, i) || od.mission != campaign->mission
        || od.attempt != campaign->epoch || od.party != campaign->peer_epoch)
        return false;
    int n = or_seat(od.map, i);
    if (n < 0)
        return false;
    const ODInbox *inbox = od.inbox + n;
    return inbox->frame > track->resume_floor && inbox->sequence > remote->mover_frame
           && md_expected(campaign, i) && wl_owner_ok(i, track->bound_to)
           && inbox->data.life == track->bound_to && inbox->data.key == remote->latest.key
           && inbox->data.aim.family == track->ref.ac
           && inbox->data.pose.placement == remote->latest.placement
           && w_recent(campaign->now, w_sample_at(inbox->seen, inbox->lag), OD_LAG);
}
#endif
