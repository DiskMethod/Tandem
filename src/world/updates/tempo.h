#ifndef TANDEM_WORLD_TEMPO_H
#define TANDEM_WORLD_TEMPO_H

/* Replication and simulation have different clocks. Re-rank from both
   *current* pilot positions even while the last enemy sample is waiting
   for its next turn. Never use the distance between the pilots alone
   as evidence of a slow NPC. The cached point selects work only. */
enum {
    WT_SLOTS = 8,
    WT_CLOSE = 650,
    WT_HOLD = 500,
    WT_FRONT = 350,
    WP_MEDIUM = 1500,
    WP_BUFFER = 100,
    WP_QUEUE = WP_SLOTS + WT_SLOTS
};

/* Where the receiving pilot is looking after a knockout is more
   important than where their abandoned AC was left. Use that origin
   for extra movement samples as well as for the regular budget. */
static const int32_t *wt_viewer(const Campaign *campaign) {
    return (campaign->host ? !campaign->peer_down : campaign->down) ? campaign->peer_xyz
                                                                    : campaign->state->xyz1000;
}

#include "world/updates/runway.h"

static double wt_range(const Campaign *campaign, const float position[4]) {
    return fmin(campaign->down ? 1.e20 : w_distance(position, campaign->state->xyz1000),
                campaign->peer_down ? 1.e20 : w_distance(position, campaign->peer_xyz));
}

/* A rotating turret or a weapon transition is work even if the feet
   don't move. Reuse only rows that the sender already validated. */
static void wt_activity(const Campaign *campaign, WTrack *track, const WFrame *frame) {
    if (!track->sent || !(track->phase & W_ACTIVE) || track->applied_hp != frame->health
        || track->pace.body != frame->body_epoch)
        track->pace.active_at = campaign->now;
    track->pace.body = frame->body_epoch;
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        if (track->pace.arms[j] != frame->arms[j].entries)
            track->pace.active_at = campaign->now;
        track->pace.arms[j] = frame->arms[j].entries;
    }
}

/* Require positive evidence that the authoritative body is parked.
   A local AI that's moving against the host, or one with no movement
   consumer, cannot provide it. Unobserved and new bodies stay eligible. */
static bool wt_resting(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    if (w_bar(i) || track->rush || track->reaction.held || track->reaction.waiting)
        return false;
    /* An objective's lack of locomotion says nothing about its progress
       meter. Retain the native timing check for registered interactions. */
    for (unsigned j = 0; j < W_COUNT(w_captures); j++)
        if (w_captures[j].index == i && w_captures[j].placement == track->ref.number)
            return false;
    if (campaign->host)
        return track->pace.still && !w_recent(campaign->now, track->pace.active_at, 180)
               && !w_recent(campaign->now, track->pace.displaced, 180);
    const WRemote *remote = w_remote(i);
    const WFrame *a = &remote->previous, *b = &remote->latest;
    uint64_t first = w_prior_at(remote), last = w_motion_at(remote);
    return first && first >= track->bound && first < last && remote->before < remote->when
           && w_recent(campaign->now, first, W_AUTH_MS) && w_recent(campaign->now, last, W_POSE_MS)
           && track->bound_to && track->bound_to == b->lifetime && a->lifetime == b->lifetime
           && a->placement == b->placement && a->key == b->key && (a->flags & b->flags & W_ACTIVE)
           && a->health && a->health == b->health && !(b->flags & W_ACS_HELD)
           && a->body_epoch == b->body_epoch && !memcmp(a->arms, b->arms, sizeof a->arms)
           && !memcmp(a->point, b->point, sizeof a->point)
           && !memcmp(a->rotation, b->rotation, sizeof a->rotation)
           && !w_recent(campaign->now, remote->glide.moved_at, 150);
}

static void wt_position(const Campaign *campaign, WTrack *track, const WLive *live) {
    track->play.rolling = false;
    if (w_recent(campaign->now, track->pace.at, campaign->host ? W_AUTH_MS : 50)
        && w_playing(live)) {
        double d = 0;
        for (unsigned j = 0; j < 3; j++) {
            double x = (double)live->pos[j] - track->pace.position[j];
            d += x * x;
        }
        if (campaign->host && d > .025 * .025 && d < 48. * 48.)
            track->pace.displaced = campaign->now;
        track->play.rolling =
            !campaign->host && campaign->now > track->pace.at && d > .035 * .035 && d < 10. * 10.;
        track->pace.still = campaign->host && campaign->now > track->pace.at && d <= .002 * .002
                            && !(live->blocked & 1)
                            && !memcmp(live->q, track->pace.orientation, sizeof live->q);
    } else
        track->pace.still = false;
    track->distance = wt_range(campaign, live->pos);
    memcpy(track->pace.position, live->pos, sizeof track->pace.position);
    if (campaign->host)
        memcpy(track->pace.orientation, live->q, sizeof track->pace.orientation);
    track->pace.at = w_playing(live) && !(live->blocked & 1) ? campaign->now : 0;
    if (!track->pace.at)
        track->pace.slow = track->pace.demand = 0;
}

static bool wt_period(int32_t n) {
    return n == -2 || (n >= 0 && n <= 120);
}

/* An interactable may have its own character/Access controller. Its
   being neutral is required by the mission, not a reason to simulate
   its meter at a distant character's rate while watching someone use it.
   Join the live area, field placement, script ID and actual team. */
static bool wt_captured(const Campaign *campaign, unsigned i, unsigned want) {
    const WRoute *route = w_route(campaign->mission);
    if (!route || i >= W_MAX || !w_session(campaign) || !campaign->scene
        || campaign->scene != campaign->peer_scene || (want != 3 && want != 12))
        return false;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    if (actor_ref->ac || !actor_ref->actor || track->terminal || track->inert
        || track->seen != ws.sweep || actor_ref->actor == campaign->self->actor
        || actor_ref->actor == campaign->guest->actor || w_driven[i] || w_proxy(i)
        || w_staged_member(campaign->staged, i))
        return false;
    for (unsigned j = 0; j < W_COUNT(w_captures); j++) {
        const WCapture *point = w_captures + j;
        if (route->mst != point->map || point->index != i || point->placement != actor_ref->number)
            continue;
        const WSubject *subject = w_subject(route, point->entity);
        TandemRead read = campaign->read;
        uint32_t name;
        uint8_t team;
        return subject && subject->named && subject->count == 1 && w_members[subject->first] == i
               && GET(actor_ref->actor, 0x380, name)
               && name == (210000u + route->mst) * 10000u + point->entity
               && GET(actor_ref->actor, 0xa0, team) && team == want && w_keep(actor_ref, read);
    }
    return false;
}

/* A controller already in use can expose geometry quite far from its
   root. The ordinary close-range budget uses the pilot position, not
   that geometry. Preserve that budget for ordinary actors; for an
   admitted, live boss allow one of the SAME eight visits even with
   its origin outside the close ring. Never ask for a load or a reveal. */
static bool wt_directed(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    int n = or_seat(od.map, i);
    if (n < 0 || !atomic_load(&od.ready) || od.attempt != campaign->epoch
        || od.party != campaign->peer_epoch || od.mission != campaign->mission || !track->life
        || track->life != od.life[n] || track->inert || track->terminal || track->seen != ws.sweep
        || !track->ref.actor || atomic_load(&od.slot[n].actor) != track->ref.actor
        || w_staged_member(campaign->staged, i) || w_proxy(i) || w_driven[i]
        || (campaign->down && campaign->peer_down))
        return false;
    const ODInbox *box = od.inbox + n;
    if (box->data.key != w_slots[i]
        || !w_recent(campaign->now, w_sample_at(box->seen, box->lag), OD_LAG))
        return false;
    if (campaign->host)
        return track->sent && track->phase == W_ACTIVE && box->data.life == track->life;
    return box->data.life && box->data.life == track->bound_to
           && box->data.life == w_remote(i)->latest.lifetime
           && (w_remote(i)->latest.flags & W_ACTIVE)
           && w_recent(campaign->now, track->authority, OD_LAG);
}

/* The viewer can receive poses out to WP_MEDIUM without the game
   advancing the corresponding leg or flight graph. Use otherwise
   spare inspections, never a new load request. Both roles must have
   their own recent motion and live drive; the view is just a hint. */
static bool wt_distant(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    return track->distance > WT_CLOSE * WT_CLOSE && track->distance <= WP_MEDIUM * WP_MEDIUM
           && (track->play.interest & WP_VIEW) && ws.audience.room && wp_budget_ok(campaign)
           && w_recent(campaign->now, wp_last_travel(campaign, i), W_AUTH_MS)
           && wl_owner_ok(i, campaign->host ? track->life : track->bound_to)
           && md_expected(campaign, i) && wt_directed(campaign, i);
}

static void wt_inspect(const Campaign *campaign, unsigned i, bool remote) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    int32_t rates[3];
    if (!GET(actor_ref->actor, 0x188, rates) || !wt_period(rates[1]) || !wt_period(rates[2])
        || rates[0] < -2 || rates[0] > 120)
        return;
    WTRates *q = ws.rates + remote;
    track->pace.rate_at = campaign->now;
    track->pace.period = (uint8_t)(rates[0] + 3);
    ++q->observed;
    if (rates[0] < 0) {
        q->untouched++;
        return;
    }
    WFrontSpan *rate = wm_current(campaign, track);
    if (rate && rate->inspected < UINT16_MAX) {
        rate->inspected++;
        rate->slow += rates[0] > 0;
    }
    if (track->pace.demand && campaign->now > track->pace.demand) {
        if (w_recent(campaign->now, track->pace.demand, 85)) {
            ++q->follow;
            if (!rates[0])
                ++q->full;
        }
        track->pace.demand = 0;
    }
    if (rates[0] > 0)
        q->slow++;
    if (rates[0] > 4)
        q->distant++;
    if (!rates[0] && !w_recent(campaign->now, track->pace.slow, WT_HOLD))
        return;
    /* Direct selection, actor leases and authored playback are distinct.
       No fixed/sleeping/streamed-out seat, inert phase or downed actor.
       Request a single ordinary tick only on a newly proven live body.
       Never assign +188, touch the script's +18C, wake a seat, or alter
       the global frequency, camera, frustum or a pilot's schedule. */
    WLive live;
    uint8_t fixed;
    bool directed = (actor_ref->ac || w_bar(i)) && wt_directed(campaign, i);
    bool distant = wt_distant(campaign, i);
    double limit = (directed && w_bar(i)) || distant ? WP_MEDIUM : WT_CLOSE;
    bool capture = campaign->down && !campaign->peer_down && remote && track->distance < 150. * 150.
                   && (wt_captured(campaign, i, 12) || wt_captured(campaign, i, 3));
    if (!rates[2] || !GET(actor_ref->actor, 0x364, fixed) || (fixed & 1)
        || !w_live(campaign, actor_ref, &live) || !w_playing(&live) || (live.blocked & 1)
        || wt_range(campaign, live.pos) > limit * limit
        || (distant && w_distance(live.pos, wt_viewer(campaign)) > WP_MEDIUM * WP_MEDIUM)
        || !w_keep(actor_ref, read)
        || !w_owned(campaign->image, read, actor_ref->body, AC6_PHYSICS_TYPE, actor_ref->actor)) {
        ++q->untouched;
        return;
    }
    /* A friendly AI AC runs an action graph too. Require an actual
       non-hostile answer, its AI-only placement and the current
       controller. Never mistake an unclassified actor for a friend. */
    if (!capture) {
        int relation = w_relation(read, campaign->self->actor, actor_ref->actor);
        if (relation != 1
            && !(relation == 0 && directed && actor_ref->ac && oq_map(read, actor_ref))) {
            ++q->untouched;
            return;
        }
    }
    int32_t again[3], result;
    if (!GET(actor_ref->actor, 0x188, again) || memcmp(again, rates, sizeof again)
        || !GET(actor_ref->actor, 0x364, fixed) || (fixed & 1) || !w_keep(actor_ref, read))
        return;
    /* Once slow, retain demand only while it is still in this small
       live set. Do not deliberately drop an animation tick twice a
       second just to rediscover the same local slowdown. */
    track->pace.slow = campaign->now;
    ++q->requested;
    w_path.cadence(actor_ref->actor, 0);
    if (!GET(actor_ref->actor, 0x190, result) || result || !w_keep(actor_ref, read))
        return;
    ++q->confirmed;
    track->pace.demand = campaign->now;
    if (capture)
        ++ws.capture_ticks;
}

#include "world/controller/motion/frequency.h"

static void wt_tick(const Campaign *campaign) {
    AFWork work = {0};
    wp_begin(campaign);
    if (!w_path.cadence || !campaign->engine || !campaign->linked || !campaign->synced
        || !campaign->world || !campaign->self || !campaign->guest
        || (campaign->down && campaign->peer_down))
        return;
    wp_selection(campaign);

    /* The list of bodies worth *sending* need not be the same size as
       the small set we can afford to inspect for a native rate change. */
    struct Candidate {
        double cost;
        unsigned index;
        bool remote, foreground, parked;
    } pick[WT_SLOTS];

    WPQueue playback = {0};
    unsigned count = 0, front = 0, parked = 0;
    for (unsigned n = 0; n < ws.units; n++) {
        unsigned i = ws.active[n];
        WTrack *track = w_track(i);
        track->pace.priority = track->pace.nearby = false;
        track->pace.meter = 0;
        if (campaign->host && track->play.level)
            track->play.serviced = campaign->now;
        track->play.level = track->play.interest = track->play.slack = track->play.gap = 0;
        if (!w_recent(campaign->now, track->pace.at, W_AUTH_MS) || track->seen != ws.sweep
            || track->terminal || track->inert || !track->ref.actor
            || track->ref.actor == campaign->self->actor
            || track->ref.actor == campaign->guest->actor || w_proxy(i) || w_driven[i]
            || w_staged_member(campaign->staged, i))
            continue;
        double primary_range =
            campaign->down ? 1.e20 : w_distance(track->pace.position, campaign->state->xyz1000);
        double other =
            campaign->peer_down ? 1.e20 : w_distance(track->pace.position, campaign->peer_xyz);
        track->distance = fmin(primary_range, other);
        if (track->distance > WP_MEDIUM * WP_MEDIUM
            || !w_recent(campaign->now, track->verified, W_REBIND_MS)
            || (campaign->host
                    ? (!track->sent || !(track->phase & W_ACTIVE))
                    : (!track->bound_to || track->bound_to != w_remote(i)->latest.lifetime
                       || !(w_remote(i)->latest.flags & W_ACTIVE)
                       || !w_recent(campaign->now, track->authority, W_POSE_MS))))
            continue;
        bool remote = other < primary_range;
        /* Score the receiver's foreground. If either pilot is down,
           both screens follow the surviving pilot, not the wreck. */
        double viewer = (campaign->down || campaign->peer_down) ? track->distance
                        : campaign->host                        ? other
                                                                : primary_range;
        unsigned sense = wp_interest(campaign, i, viewer);
        track->play.interest = (uint8_t)sense;
        bool foreground = viewer < WT_FRONT * WT_FRONT
                          || ((sense & (WP_RAY | WP_SHOT | WP_THREAT | WP_CENTER | WP_LOCK))
                              && viewer < WT_CLOSE * WT_CLOSE);
        double cost = foreground ? viewer - WT_CLOSE * WT_CLOSE : track->distance;
        /* Reserve fast updates for movers while keeping stationary foreground actors ahead of
         * background actors. Never skip an AP, spawn or retirement observation. */
        bool quiet = foreground && wt_resting(campaign, i);
        if (foreground)
            front++;
        if (quiet) {
            cost += WT_FRONT * WT_FRONT * .5;
            parked++;
        } else if (foreground)
            cost -= wp_preference(sense);
        if (w_recent(campaign->now, track->pace.slow, WT_HOLD))
            cost -= 90. * 90.;
        /* A short stop can keep a trajectory slot only behind moving
           contenders. Never use it to promote a parked body into one
           of the eight expensive rate inspections. */
        if (wp_trackable(campaign, i)) {
            bool moving = w_recent(campaign->now, wp_last_travel(campaign, i), W_AUTH_MS);
            if (wp_visible_run(viewer, sense, moving)) {
                double priority =
                    foreground ? cost : WT_CLOSE * WT_CLOSE + viewer - wp_preference(sense);
                if (quiet || !moving)
                    priority = WT_CLOSE * WT_CLOSE + WP_MEDIUM * WP_MEDIUM + viewer;
                wp_choose(&playback, i, priority);
            }
        }
        /* A distant boss may earn a rate visit, not a second foreground
           or playback priority. The next inspection rechecks ownership. */
        if (track->distance > WT_CLOSE * WT_CLOSE) {
            if ((w_bar(i) && wt_directed(campaign, i)) || wt_distant(campaign, i))
                af_plan(&work, campaign, i, cost, remote, sense);
            continue;
        }
        af_plan(&work, campaign, i, cost, remote, sense);
        unsigned at = count;
        while (at && pick[at - 1].cost > cost)
            --at;
        if (at == WT_SLOTS)
            continue;
        if (count < WT_SLOTS)
            ++count;
        for (unsigned k = count - 1; k > at; k--)
            pick[k] = pick[k - 1];
        pick[at] = (struct Candidate){cost, i, remote, foreground, quiet};
    }
    if (front > WT_SLOTS) {
        unsigned skipped = parked;
        for (unsigned j = 0; j < WT_SLOTS; j++)
            skipped -= pick[j].parked;
        ++ws.crowded_views;
        ws.parked_views += parked;
        ws.unselected_views += skipped;
    }
    ws.audience.spill = playback.total > WP_QUEUE;
    ws.audience.overflow += ws.audience.spill;
    for (unsigned j = 0; j < playback.size; j++)
        wp_admit(campaign, playback.item[j].key, j);
    /* F9 should include a distant selected actor when it's the reason
       for the mark. This only meters existing decisions. It does not
       make a ninth native inspection or ask for another world sample. */
    unsigned metered = 0;
    for (unsigned j = 0; j < playback.size; j++) {
        unsigned i = playback.item[j].key;
        if (!(w_track(i)->play.interest & WP_LOCK))
            continue;
        wm_select(campaign, i);
        metered += !!w_track(i)->pace.meter;
        break;
    }
    for (unsigned j = 0; j < count; j++) {
        WTrack *t = w_track(pick[j].index);
        t->pace.priority = pick[j].foreground && j < WT_SLOTS / 2;
        /* Keep the next four eligible for motion when the battlefield
           gets busy. The sender requires measured travel, not proximity
           alone. A frozen receiver cannot make that same observation. */
        t->pace.nearby = pick[j].foreground && !t->pace.priority
                         && (!campaign->host || w_recent(campaign->now, t->pace.displaced, 180));
        if (!t->pace.meter && metered < WM_FOCUS) {
            wm_select(campaign, pick[j].index);
            metered += !!t->pace.meter;
        }
        if (t->pace.priority && (campaign->down || campaign->peer_down))
            ++ws.watch_ticks;
    }
    af_service(campaign, &work);
    for (unsigned j = 0; j < playback.size && metered < WM_FOCUS; j++) {
        unsigned i = playback.item[j].key;
        if (w_track(i)->pace.meter || !(w_track(i)->play.interest & WP_VIEW))
            continue;
        wm_select(campaign, i);
        metered += !!w_track(i)->pace.meter;
    }
}

static void wt_sample(const Campaign *campaign, WTrack *track) {
    uint64_t last = track->pace.sample;
    track->pace.sample = campaign->now;
    WFrontSpan *front = wm_current(campaign, track);
    if (front) {
        if (front->samples < UINT16_MAX)
            front->samples++;
        wm_gap(&front->sample_gap, campaign->now, last);
    }
    if (!last || !w_recent(campaign->now, last, W_VITAL_MS) || track->distance > WT_CLOSE * WT_CLOSE
        || !track->pace.at)
        return;
    uint64_t dt = campaign->now - last;
    ++ws.intervals;
    if (dt > WG_DELAY)
        ++ws.starved;
    if (dt > ws.oldest)
        ws.oldest = (unsigned)dt;
    if (track->pace.priority) {
        ++ws.close_intervals;
        if (dt > WG_DELAY)
            ++ws.close_late;
        if (dt > ws.close_max)
            ws.close_max = (unsigned)dt;
    }
}

static void wt_report(const Campaign *campaign) {
    if (ws.crowded_views) {
        campaign->report("npc.audience", ws.crowded_views, ws.parked_views, ws.unselected_views);
        ws.crowded_views = ws.parked_views = ws.unselected_views = 0;
    }
    WTRates *a = ws.rates, *b = a + 1;
    if (a->observed || b->observed) {
        campaign->report("npc.rate-local", a->observed, a->slow, a->distant);
        campaign->report("npc.rate-wing", b->observed, b->slow, b->distant);
        campaign->report("npc.rate-ask", a->requested + b->requested, a->confirmed + b->confirmed,
                         a->untouched + b->untouched);
        campaign->report("npc.rate-seen", a->follow + b->follow, a->full + b->full,
                         (a->follow - a->full) + (b->follow - b->full));
        campaign->report("npc.spacing", ws.intervals, ws.starved, ws.oldest);
        campaign->report("npc.viewer", ws.close_intervals, ws.close_late, ws.close_max);
    }
    ws.intervals = ws.starved = ws.oldest = 0;
    ws.close_intervals = ws.close_late = ws.close_max = 0;
    memset(ws.rates, 0, sizeof ws.rates);
}
#endif
