#ifndef TANDEM_ATTENTION_H
#define TANDEM_ATTENTION_H

/* Host only. Give either AC the same chance to draw an ordinary enemy's
   attention. No round-robin selection, blind target insertion, AI list or
   lock writes. A scripted priority, third actor or unrecognized candidate
   stays under AC6 control. Never change an attack already in flight. */

static void w_recognize(const Campaign *campaign, unsigned i, uintptr_t system, uint64_t observed) {
    WTrack *track = w_track(i);
    WAttention *a = &track->attention;
    if (!w_vision_area[i] || !w_vision.installed || w_recent(campaign->now, a->vision, 85))
        return;
    const WRoute *route = w_route(campaign->mission);
    a->vision = campaign->now;
    uint64_t other =
        w_vision_offer(campaign, i, &track->ref, system, observed, route ? route->mst : 0);
    if (!other)
        return;
    if (campaign->report && !w_recent(campaign->now, a->notice, 3000)) {
        unsigned role =
            other == campaign->guest->handle ? (campaign->host ? 2 : 1) : (campaign->host ? 1 : 2);
        campaign->report("npc.vision-seat", i, 3 - role, role);
        a->notice = campaign->now;
    }
    /* Visibility is not itself a candidate. Acknowledge the second AC
       through normal recognition only if there is a single present,
       recognized, unblocked pilot. Never disturb a special/extra list. */
    if (observed == other || w_recent(campaign->now, a->invite, 1600))
        return;
    TandemRead read = campaign->read;
    uintptr_t table[7], owner;
    WBCandidate n;
    if (!GET(system, 0, table) || table[0] != campaign->image + WB_SYSTEM || table[6] || !table[4]
        || !GET(table[4], 0, n) || n.table != campaign->image + WB_PRIMARY || n.next || n.previous
        || n.id != observed || n.type != 1 || n.active != 1 || n.recognized != 1 || n.blocked
        || n.alternate > 1 || n.target != campaign->image + WB_ACTOR
        || !(n.rank >= 0 && n.rank <= WB_MAX) || !GET(table[4], 0x210, owner) || owner != table[1])
        return;
    a->invite = campaign->now;
    w_suggest(campaign, track, other);
}

static void w_contact_pressure(const Campaign *campaign, unsigned i, unsigned pilots) {
    WTrack *track = w_track(i);
    if (!pilots || !campaign->host || track->terminal)
        return;
    for (unsigned k = 0; k < 2; k++)
        if (pilots & (1u << k)) {
            track->attention.strikes[k] =
                w_recent(campaign->now, track->attention.hit[k], 1850) ? 2 : 1;
            track->attention.hit[k] = campaign->now;
        }
    if (campaign->down || campaign->peer_down || pilots == 3
        || w_recent(campaign->now, track->last_target, 500))
        return;
    uintptr_t system;
    uint64_t observed, primary;
    WLive live;
    TandemRead read = campaign->read;
    if (!w_current(campaign, i, &live) || !w_playing(&live)
        || !w_hostile(read, campaign->self->actor, track->ref.actor)
        || !w_focus(read, &track->ref, campaign->image, &system, &observed)
        || !GET(campaign->self->actor, 8, primary)
        || (observed != primary && observed != campaign->guest->handle
            && (uint32_t)observed != UINT32_MAX))
        return;
    w_suggest(campaign, track, pilots == 1 ? primary : campaign->guest->handle);
}

/* An actor losing AP and the one making the next targeting decision can be different. Refreshing
 * sight alone is not a damage notification. */
static void w_referred_attacker(const Campaign *campaign, const WReferral *d, unsigned pilots) {
    WTrack *track = w_track(d->source), *child = w_track(d->target);
    if (!w_bias.react || (pilots != 1 && pilots != 2) || !campaign->host || !campaign->engine
        || !campaign->linked || !campaign->world || !campaign->synced || campaign->down
        || campaign->peer_down || !w_lease.host
        || w_recent(campaign->now, track->attention.reaction, 1500))
        return;
    TandemRead read = campaign->read;
    WLive body, hit;
    uintptr_t system, agent, owner, think, table;
    uint64_t observed, primary, linked;
    if (!w_proxy_current(campaign, d->target, &hit) || hit.ap.current <= 0 || (hit.ended & 0x27)
        || !w_current(campaign, d->source, &body) || !w_playing(&body) || (body.blocked & 1)
        || !w_focus(read, &track->ref, campaign->image, &system, &observed)
        || !GET(campaign->self->actor, 8, primary)
        || observed != (pilots == 1 ? campaign->guest->handle : primary))
        return;
    uint64_t target = pilots == 1 ? primary : campaign->guest->handle;
    WBChoice p;
    uintptr_t object = w_recipient(campaign, d->source, system, primary, target, 0, &p);
    if (!object)
        return;
    WBChoice q = p;
    q.chosen = observed;
    uint8_t enabled;
    uint16_t weight;
    float term[2];
    if (!w_bias_target(read, &q) || !GET(system, 0x18, owner) || owner != p.owner
        || !GET(owner, 0, table) || table != campaign->image + WV_OWNER || !GET(owner, 8, agent)
        || !valid(agent) || agent + 0x2310 != owner || !GET(agent, 0x38, think) || !valid(think)
        || !GET(think, 0x81, enabled) || enabled != 1 || !GET(think, 0x52, weight) || !weight
        || weight > 100 || !GET(object - 0x80, 0x40, term) || !(term[0] >= 0.f && term[0] <= 10.f)
        || !(term[1] >= 0.f && term[1] <= 1.f) || (term[0] > 0.f && term[1] >= .01f * weight)
        || !GET(track->ref.damage, 0x230, linked) || linked != child->ref.handle
        || !w_keep(&child->ref, read) || !w_bias_current(read, &p)
        || !w_focus(read, &track->ref, campaign->image, &agent, &primary) || agent != system
        || primary != observed || !w_bias_target(read, &q) || w_bias_target(read, &p) != object
        || p.revision != atomic_load(&w_revision) || !atomic_load(&w_live_lease)
        || p.generation != atomic_load(&w_bias.generation) || p.expires <= w_clock())
        return;
    track->attention.reaction = campaign->now;
    w_bias.react(system, pilots == 1 ? p.pilot : p.partner);
    if (campaign->report) {
        bool active = w_bias_target(read, &p) == object && GET(object - 0x80, 0x40, term)
                      && term[0] > 0.f && term[0] <= 10.f && term[1] > 0.f && term[1] <= 1.f;
        campaign->report("npc.threat", d->source, pilots, active);
    }
}

static void w_shell_pressure(const Campaign *campaign, unsigned i, unsigned pilots) {
    TandemRead read = campaign->read;
    if (!pilots)
        return;
    for (unsigned j = 0; j < W_COUNT(w_referrals); j++) {
        const WReferral *d = w_referrals + j;
        if (d->target != i)
            continue;
        const WTrack *track = w_track(d->source);
        uint64_t current;
        if (track->ref.actor && track->seen == ws.sweep && !track->terminal
            && track->ref.map == w_track(i)->ref.map && GET(track->ref.damage, 0x230, current)
            && current == w_track(i)->ref.handle) {
            w_referred_attacker(campaign, d, pilots);
            w_contact_pressure(campaign, d->source, pilots);
        }
        return;
    }
}

/* Measure consumption on this director. A missed 900 ms slice in the
   middle of a long attack is not a completed request. Only
   allow another slice on continued evidence (each individual publication
   still expires with the fresh actor/party proof), not by extending the
   lease. 1=changed focus, 2=evaluated, 3=budget, 4=withdrawn. */
static void w_end_challenge(const Campaign *campaign, unsigned i, unsigned why) {
    WAttention *a = &w_track(i)->attention;
    if (a->window) {
        w_bias_drop(i);
        unsigned count = atomic_load(&w_bias.answered[i]) - a->evaluated;
        if (campaign->report)
            campaign->report("npc.challenge", i, why, count);
    }
    a->window = a->advantage = 0;
}

/* The current target is the *observed* engine cache, never our preference.
   Only a persistent disparity can ask for a short evaluation window. */
static void w_contest(const Campaign *campaign, unsigned i, uintptr_t system, unsigned role,
                      const WLive *live) {
    WTrack *track = w_track(i);
    WAttention *a = &track->attention;
    if (!campaign->host || campaign->down || campaign->peer_down || !campaign->synced
        || !campaign->state->positioned || (role != W_PLAYER && role != W_PARTNER)
        || (live->blocked & 1)) {
        w_end_challenge(campaign, i, 4);
        a->focus = 0;
        a->since = 0;
        return;
    }
    if (a->focus != role || !w_recent(campaign->now, a->seen, 520)) {
        w_end_challenge(campaign, i,
                        a->focus != role && w_recent(campaign->now, a->seen, 520) ? 1 : 4);
        a->focus = role;
        a->since = campaign->now;
    }
    a->seen = campaign->now;
    if (w_recent(campaign->now, a->since, 2900) || w_recent(campaign->now, a->rest, 5800))
        return;
    unsigned current = role - 1, other = 1 - current;
    double dist[2] = {sqrt(w_distance(live->pos, campaign->state->xyz1000)),
                      sqrt(w_distance(live->pos, campaign->peer_xyz))};
    bool close = dist[other] + 65. < dist[current] && dist[other] < dist[current] * .67;
    bool under_fire = a->strikes[other] >= 2 && w_recent(campaign->now, a->hit[other], 2000)
                      && !w_recent(campaign->now, a->hit[current], 2250);
    if (!close && !under_fire) {
        w_end_challenge(campaign, i, 4);
        return;
    }
    if (!a->advantage) {
        a->advantage = campaign->now;
        return;
    }
    if (w_recent(campaign->now, a->advantage, 700) || w_recent(campaign->now, a->poll, WB_POLL))
        return;
    if (a->window && !w_recent(campaign->now, a->window, 900)) {
        bool consumed = atomic_load(&w_bias.answered[i]) != a->evaluated;
        if (consumed || !w_recent(campaign->now, a->window, 4500)) {
            a->rest = campaign->now;
            w_end_challenge(campaign, i, consumed ? 2 : 3);
            return;
        }
    }
    TandemRead read = campaign->read;
    uint64_t primary;
    if (!GET(campaign->self->actor, 8, primary))
        return;
    a->poll = campaign->now;
    if (!a->window)
        a->evaluated = atomic_load(&w_bias.answered[i]);
    unsigned before = ws.focus_offers;
    w_bias_offer(campaign, i, system, primary, other ? campaign->guest->handle : primary, 0,
                 UINT64_MAX);
    if (ws.focus_offers != before && !a->window) {
        a->window = campaign->now;
        if (campaign->report)
            campaign->report("npc.contest", i, other + 1, (int)close + 2 * (int)under_fire);
    }
}

/* A retained attack target can differ from the ordinary focus. Include
   the two roles even if a weapon release uses an unrelated launch path.
   No actor identifiers or positions. Unknown is distinct from no lock. */
static void w_director_trace(const Campaign *campaign, unsigned i, unsigned ordinary, bool known) {
    if (!campaign->report)
        return;
    const WReferral *pair = NULL;
    for (unsigned j = 0; j < W_COUNT(w_referrals); j++)
        if (w_referrals[j].source == i) {
            pair = w_referrals + j;
            break;
        }
    if (!pair)
        return;
    WTrack *track = w_track(i);
    if (w_recent(campaign->now, track->attention.diag, 1500))
        return;
    track->attention.diag = campaign->now;
    TandemRead read = campaign->read;
    uint64_t primary, held, other, linked;
    unsigned aim = 4, flags = 0;
    if (GET(campaign->self->actor, 8, primary) && GET(track->ref.actor, 0x2f0, held)
        && GET(track->ref.actor, 0x2f0, other) && other == held)
        aim = w_trace_role(campaign->host, held, primary, campaign->guest->handle);
    const WTrack *child = w_track(pair->target);
    if (child->ref.actor && child->seen == ws.sweep && GET(track->ref.damage, 0x230, linked)
        && linked == child->ref.handle)
        flags |= 1;
    if (w_hostile(read, campaign->self->actor, track->ref.actor))
        flags |= 2;
    WLive present;
    if (child->ref.actor && child->seen == ws.sweep && child->verified
        && w_recent(campaign->now, child->verified, 180)
        && w_proxy_current(campaign, pair->target, &present)
        && w_hostile(read, campaign->self->actor, child->ref.actor))
        flags |= 4;
    campaign->report("npc.director", i, (known ? ordinary : 4) * 10 + aim, flags);
    uintptr_t system;
    uint64_t observed;
    if (known && (ordinary == 1 || ordinary == 2) && GET(campaign->self->actor, 8, primary)
        && w_focus(read, &track->ref, campaign->image, &system, &observed)) {
        WBChoice choice = {
            .system = system, .primary = primary, .secondary = campaign->guest->handle};
        int score[2] = {-1, -1};
        if (!GET(system, 8, choice.owner))
            return;
        for (unsigned j = 0; j < 2; j++) {
            choice.chosen = j ? choice.secondary : choice.primary;
            uintptr_t object = w_bias_target(read, &choice);
            float rank;
            if (object && GET(object - 0x80, 0x38, rank) && rank >= 0.f && rank <= WB_MAX)
                score[j] = (int)(rank * 100.f + .5f);
        }
        campaign->report("npc.candidates", i, score[0], score[1]);
    }
}
#endif
