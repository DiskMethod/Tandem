#ifndef TANDEM_STATION_INTEREST_H
#define TANDEM_STATION_INTEREST_H

/* Participation depends on the live campaign directory on BOTH
   machines. A received command is not permission to stream an NPC.
   Blend two pilots' attention and sample only enrolled native drivers. */
static inline bool or_in(const ORVisit *v, unsigned n) {
    for (unsigned k = 0; k < v->count; k++)
        if (v->seats[k] == n)
            return true;
    return false;
}

static void or_retire(unsigned n) {
    ODDock *dock = od.slot + n;
    atomic_store(&dock->serial, 0);
    ot_cancel(dock);
    atomic_store(&dock->recover, 0);
    atomic_store(&dock->taken, 0);
    atomic_store(&dock->moving, false);
    atomic_store(&dock->engaged, 0);
    od_watch(n, false);
    atomic_store(&dock->actor, 0);
    atomic_store(&dock->remote, 0);
    atomic_store(&dock->com, 0);
    dock->qualify = dock->rest = 0;
    dock->clock = (OFTracker){0};
    dock->observed_clock = 0;
    od.life[n] = 0;
    od.reason[n] = 0;
    od.handoff[n] = 0;
    od.history[n].owed = false;
}

static bool or_identity(const Campaign *campaign, ORMap map, unsigned i, unsigned seat,
                        const WTrack *track) {
    const WRef *actor_ref = &track->ref;
    return seat < map.count && or_seat(map, i) == (int)seat && (unsigned)or_ac(i) == actor_ref->ac
           && actor_ref->map < W_MAPS && w_maps[actor_ref->map].first == map.first
           && w_maps[actor_ref->map].count == map.count && actor_ref->index == seat
           && actor_ref->actor && actor_ref->actor != campaign->self->actor
           && actor_ref->actor != campaign->guest->actor && actor_ref->handle
           && actor_ref->handle != campaign->guest->handle && actor_ref->command
           && track->seen == ws.sweep && track->life && !track->terminal && !track->inert
           && !w_proxy(i) && !w_staged_member(campaign->staged, i);
}

static int or_owner_cost(const Campaign *campaign, unsigned i, bool retained) {
    const WTrack *track = w_track(i);
    if (!wl_owner_ok(i, track->life) || !track->sent || !track->body || track->phase != W_ACTIVE
        || !w_recent(campaign->now, track->sampled, W_AUTH_MS))
        return INT_MAX;
    /* Clock trimming excludes AI ACs; their authored health bars still
       need ownership. Presentation eligibility is not controller rank. */
    bool prominent = w_bar(i) || w_driven[i] || w_special(campaign, w_slots[i]);
    bool current = w_recent(campaign->now, track->pace.at, W_AUTH_MS);
    if (!current && !prominent)
        return INT_MAX;
    double range = current ? wt_range(campaign, track->pace.position) : 0;
    if (!(range >= 0.) || (!prominent && range > WP_MEDIUM * WP_MEDIUM))
        return INT_MAX;
    unsigned sense = track->play.interest;
    bool handoff = range <= WT_FRONT * WT_FRONT && al_handoff(campaign, i, track);
    return or_score(
        (ORInterest){.metres = sqrt(range),
                     .scripted = prominent,
                     .retained = retained,
                     .target = !!(sense & (WP_LOCK | WP_SHOT)),
                     .urgent = !!(sense & (WP_THREAT | WP_RAY)) || track->rush
                               || (w_alerted(campaign, i) && range <= WT_CLOSE * WT_CLOSE),
                     .foreground = range <= WT_FRONT * WT_FRONT
                                   || (range <= WT_CLOSE * WT_CLOSE && (sense & WP_VIEW)),
                     .active = !wt_resting(campaign, i),
                     .handoff = handoff});
}

static int or_receiver_cost(const Campaign *campaign, unsigned i, unsigned n, bool retained) {
    const ODInbox *inbox = od.inbox + n;
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    uint64_t sent = w_sample_at(inbox->seen, inbox->lag);
    if (!wl_owner_ok(i, track->bound_to) || inbox->frame <= track->resume_floor
        || inbox->data.aim.family != track->ref.ac || !inbox->sequence
        || !w_recent(campaign->now, sent, OD_LAG) || sent <= track->bound
        || inbox->data.key != w_slots[i] || !track->bound_to || inbox->data.life != track->bound_to
        || remote->latest.lifetime != inbox->data.life || remote->latest.key != inbox->data.key
        || !w_recent(campaign->now, w_motion_at(remote), OD_LAG)
        || !w_recent(campaign->now, track->authority, OD_LAG) || !(remote->latest.flags & W_ACTIVE)
        || (remote->latest.flags & (W_HIDDEN | W_DEFEAT | W_SETTLING | W_DRAINED)))
        return INT_MAX;
    /* During a handoff 12 fresh offers may overlap retired ones. Prefer
       newer owner traffic with a small retention margin, NOT local range. */
    return or_planned_cost(campaign, inbox, n, (int)(campaign->now - sent) - (retained ? 10 : 0));
}

#include "world/actors/allocation.h"

static ORVisit or_schedule(const Campaign *campaign, bool enabled, bool send, bool report) {
    OrFronts pool = {.split = enabled && or_separated(campaign)};
    bool admitted[OR_SEATS] = {0};
    unsigned ac = 0, busy = 0, unknown = 0, removed = 0;
    ORMap map = od.map;
    if (enabled && map.count)
        for (unsigned b = 0; b < ws.units; b++) {
            unsigned i = ws.active[b];
            int slot = or_seat(map, i);
            if (slot < 0) {
                unknown++;
                continue;
            }
            unsigned n = (unsigned)slot;
            WTrack *track = w_track(i);
            if (!or_identity(campaign, map, i, n, track))
                continue;
            if (track->ref.ac && !OQ_ACTIVE) {
                ac++;
                continue;
            }
            ORHistory *h = od.history + n;
            if (h->life != track->life)
                *h = (ORHistory){.life = track->life};
            if (h->until && h->until > campaign->now) {
                busy++;
                continue;
            }
            bool retained = od.life[n] == track->life;
            int rank = campaign->host ? or_owner_cost(campaign, i, retained)
                                      : or_receiver_cost(campaign, i, n, retained);
            if (rank != INT_MAX && md_candidate(campaign, i)) {
                admitted[n] = true;
                or_nominate(campaign, &pool, track, (ORChoice){n, rank});
            }
        }
    unsigned cap = or_budget(campaign, enabled && send);
    ORSelection eligible = or_merge(&pool, cap);
    if (enabled && send) {
        or_declare(campaign, &eligible, cap, admitted);
        or_service_hint(campaign, &eligible);
    }
    ORVisit next = or_visit(&eligible, od.history, send);
    removed = or_finish_prior(campaign, &next, enabled);
    od.active = next;
    if (report && campaign->report) {
        campaign->report("or.scope", campaign->mission, map.count, ws.units);
        campaign->report("or.work", eligible.candidates, next.count, next.sent);
        if (pool.split || seats.preserved) {
            campaign->report("world.fronts", pool.side[0].candidates, pool.side[1].candidates,
                             seats.preserved);
            seats.preserved = 0;
        }
        campaign->report("or.plan", cap, campaign->host ? seats.offered.count : seats.latest.count,
                         campaign->host ? seats.changes : or_plan_fresh(campaign));
        campaign->report("or.skip", ac, busy, unknown);
        if (campaign->host && feedback.answers) {
            campaign->report("or.delivery", feedback.eligible, feedback.driven, feedback.priority);
            feedback.answers = feedback.priority = 0;
        }
    }
    if (removed && campaign->report)
        campaign->report("or.released", removed, next.count, eligible.candidates);
    return next;
}
#endif
