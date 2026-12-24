#ifndef TANDEM_WORLD_ALLOCATION_H
#define TANDEM_WORLD_ALLOCATION_H

/* The host budgets one simulation, not two AI owners. Two pilots fighting
   in different places can each have a foreground. Balance *within* an
   urgency tier; never trade a boss, lock or incoming threat for distance.
   No balancing when a spectator and a survivor share one interest point. */
typedef struct {
    ORSelection side[2];
    bool split;
} OrFronts;

static bool or_separated(const Campaign *campaign) {
    if (!campaign->host || !campaign->state || !wl_can_talk(campaign) || campaign->down
        || campaign->peer_down)
        return false;
    double gap = 0;
    for (unsigned j = 0; j < 3; j++) {
        double d = (campaign->state->xyz1000[j] - (double)campaign->peer_xyz[j]) * .001;
        gap += d * d;
    }
    return gap >= 180. * 180.;
}

static void or_nominate(const Campaign *campaign, OrFronts *pool, const WTrack *track,
                        ORChoice pick) {
    unsigned side = 0;
    if (pool->split && track->pace.at
        && w_distance(track->pace.position, campaign->peer_xyz)
               < w_distance(track->pace.position, campaign->state->xyz1000))
        side = 1;
    or_offer(&pool->side[side], pick);
}

static int or_tier(int cost) {
    /* or_score uses groups of 4096, subtracts at most 445, and adds at
       most 3000. Don't use this on receiver costs (host ordinals). */
    return (cost + 512) / 4096;
}

static ORSelection or_merge(const OrFronts *p, unsigned cap) {
    ORSelection set = {.candidates = p->side[0].candidates + p->side[1].candidates};
    unsigned used[2] = {0}, taken[2] = {0};
    int tier = -1;
    while (set.count < cap && set.count < OR_LIVE) {
        const ORChoice *a = used[0] < p->side[0].count ? &p->side[0].pick[used[0]] : NULL;
        const ORChoice *b = used[1] < p->side[1].count ? &p->side[1].pick[used[1]] : NULL;
        if (!a && !b)
            break;
        unsigned side = !a || (b && or_before(*b, *a));
        if (p->split) {
            int next = or_tier(side ? b->cost : a->cost);
            if (next != tier) {
                taken[0] = taken[1] = 0;
                tier = next;
            }
            if (a && b && tier >= 3 && or_tier(a->cost) == or_tier(b->cost)
                && taken[side] > taken[!side])
                side = !side;
            ++taken[side];
        }
        set.pick[set.count++] = p->side[side].pick[used[side]++];
    }
    return set;
}

/* A budget handoff is not the same as losing a target. No new commands
   and no deadline extensions. Keep a running, non-firing locomotion
   page only if the host explicitly names that particular transmission
   as still eligible. A new action or any identity change retires it. */
static bool or_can_finish(const Campaign *campaign, unsigned n) {
    if (campaign->host || campaign->down || campaign->peer_down || !wl_can_talk(campaign)
        || !or_plan_fresh(campaign) || n >= od.map.count)
        return false;
    unsigned i = od.map.first + n;
    const WTrack *track = w_track(i);
    const WRemote *remote = w_remote(i);
    const ODInbox *inbox = od.inbox + n;
    const ODDock *dock = od.slot + n;
    const OrCarry *v = &seats.latest.coast;
    if (!al_ordinary(od.map, i) || !md_expected(campaign, i)
        || !or_identity(campaign, od.map, i, n, track) || track->life != od.life[n]
        || atomic_load(&dock->actor) != track->ref.actor || !atomic_load(&dock->engaged)
        || !atomic_load(&dock->taken) || !inbox->sequence || inbox->sequence != od_number(dock)
        || !ct_ready(campaign, i, track->bound_to, inbox->frame) || inbox->data.aim.trigger
        || inbox->data.key != w_slots[i] || inbox->data.life != track->bound_to
        || !wl_owner_ok(i, track->bound_to) || inbox->data.body != remote->latest.body_epoch
        || !(remote->latest.flags & W_ACTIVE) || (remote->latest.flags & W_ACS_HELD)
        || remote->latest.lifetime != track->bound_to
        || !w_recent(campaign->now, track->authority, OD_LAG)
        || !w_recent(campaign->now, w_motion_at(remote), OD_LAG)
        || !w_recent(campaign->now, w_sample_at(inbox->seen, inbox->lag), OR_COAST)
        || w_clock() >= dock->admission.exposed)
        return false;
    for (unsigned k = 0; k < OR_CARRY; k++)
        if (v->seat[k] == n && v->life[k] == track->bound_to && v->serial[k] == inbox->sequence)
            return true;
    return false;
}

static unsigned or_finish_prior(const Campaign *campaign, const ORVisit *next, bool enabled) {
    uint16_t keep[OR_CARRY];
    unsigned retained = 0, removed = 0;
    for (unsigned k = 0; k < od.active.count + seats.finishes; k++) {
        unsigned n =
            k < od.active.count ? od.active.seats[k] : seats.finishing[k - od.active.count];
        if (or_in(next, n))
            continue;
        if (enabled && retained < OR_CARRY && or_can_finish(campaign, n)) {
            keep[retained++] = (uint16_t)n;
            if (k < od.active.count)
                seats.preserved++;
        } else {
            or_retire(n);
            removed++;
        }
    }
    if (retained)
        memcpy(seats.finishing, keep, retained * sizeof(*keep));
    seats.finishes = (uint8_t)retained;
    return removed;
}
#endif
