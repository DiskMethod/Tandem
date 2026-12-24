#ifndef TANDEM_WORLD_CLEANUP_H
#define TANDEM_WORLD_CLEANUP_H

/* Locate a straggler. Never count anonymous kills, set health, make a
   script condition true, release an arena or issue a clear. An optional
   placement in a group is NOT evidence that a pilot owes another kill.
   Each side needs the original script wait plus its own witnesses. */
static void w_cleanup_sample(unsigned i, const WFrame *frame, uint32_t local_ap) {
    WCleanup *g = &ws.cleanup;
    if (!g->team || !frame->lifetime || i >= W_MAX || frame->key != w_slots[i])
        return;
    for (unsigned n = 0; n < g->team->count; n++) {
        if (w_members[g->team->first + n] != i)
            continue;
        unsigned bit = 1u << n;
        if (frame->lifetime < g->life[n])
            return;
        if (frame->lifetime != g->life[n]) {
            g->life[n] = frame->lifetime;
            g->zero &= (uint8_t)~bit;
            g->witnessed &= (uint8_t)~bit;
            g->since = 0;
        }
        if ((frame->flags & W_ACTIVE) && !(frame->flags & W_HIDDEN) && frame->health && local_ap) {
            if (g->zero & bit)
                g->since = 0;
            g->witnessed |= (uint8_t)bit;
            g->zero &= (uint8_t)~bit;
        } else if (!frame->health && !local_ap && (g->witnessed & bit) && !(frame->flags & W_HIDDEN)
                   && (frame->flags & (W_DRAINED | W_DEFEAT))) {
            if (!(g->zero & bit))
                g->since = 0;
            g->zero |= (uint8_t)bit;
        }
        return;
    }
}

static int w_cleanup_last(const WCleanup *g) {
    if (!g->team || !g->finish || !g->finish->required || g->team->count != g->finish->count
        || g->team->count > 8 || __builtin_popcount(g->witnessed) != g->finish->required
        || __builtin_popcount(g->zero) + 1 != g->finish->required || (g->zero & ~g->witnessed))
        return -1;
    int pending = -1;
    bool bar = false;
    for (unsigned n = 0; n < g->team->count; n++) {
        if (!(g->witnessed & (1u << n)))
            continue;
        unsigned i = w_members[g->team->first + n];
        if (g->zero & (1u << n)) {
            bar |= w_bar(i);
            continue;
        }
        if (pending != -1 || !g->life[n])
            return -1;
        pending = (int)n;
    }
    return bar ? pending : -1;
}

static bool w_cleanup_visible(const Campaign *campaign, unsigned i, uint32_t lifetime) {
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    if (!w_path.bestow || !track->ref.actor || track->inert || track->terminal
        || track->seen != ws.sweep || w_proxy(i) || w_driven[i]
        || w_staged_member(campaign->staged, i)
        || (campaign->host ? (!track->sent || track->life != lifetime || !(track->phase & W_ACTIVE))
                           : (track->bound_to != lifetime || track->set_zero == lifetime))
        || !w_recent(campaign->now, track->authority, W_AUTH_MS)
        || actor_ref->actor == campaign->self->actor || actor_ref->actor == campaign->guest->actor
        || actor_ref->body == campaign->self->physics
        || actor_ref->body == campaign->guest->physics)
        return false;
    const WArea *area = w_event_area(campaign);
    if (!area || !w_aligned(campaign, area, i)
        || !w_hostile(campaign->read, campaign->self->actor, actor_ref->actor))
        return false;
    /* Stock 102 marker as a zero-duration pulse. Do not apply the
       permanent script row or compete with an existing mission icon.
       No network input supplies a status key or actor reference. */
    static const int32_t present[] = {2010140, 9991000, 9991001, 9991002, 9991003, 9991004,
                                      9991010, 9991020, 9991030, 9991040, 9994845, 9994846};
    const WRegistry visual = {.list = present, .count = W_COUNT(present)};
    uint64_t flags;
    TandemRead read = campaign->read;
    uintptr_t session, repo;
    uint32_t mode;
    if (!w_membership(campaign, actor_ref, visual, &flags) || flags
        || !GET(campaign->image, AC6_SESSION_RVA, session) || !GET(session, 0x10, mode) || mode == 6
        || !GET(campaign->image, 0x4e27300, repo) || !valid(repo) || !w_keep(actor_ref, read)
        || !w_anchors(campaign) || !w_path.bestow(actor_ref->actor, present[0]))
        return false;
    ++ws.cleanup.pulses;
    if (w_keep(actor_ref, read) && w_membership(campaign, actor_ref, visual, &flags) && (flags & 1))
        ++ws.cleanup.observed;
    return true;
}

static void w_cleanup_tick(const Campaign *campaign) {
    WCleanup *g = &ws.cleanup;
    int last = -1;
    if (g->finish && campaign->cleanup_wait == g->finish->group && campaign->engine
        && campaign->world && campaign->linked && campaign->synced && campaign->guest
        && campaign->self && campaign->scene && campaign->scene == campaign->peer_scene
        && !(campaign->down && campaign->peer_down) && w_session(campaign))
        last = w_cleanup_last(g);
    if (last < 0) {
        if (g->reported && campaign->report)
            campaign->report("npc.last-end", g->slot, g->pulses, g->observed);
        g->since = g->checked = g->announced = 0;
        g->marked = g->reported = g->slot = g->pulses = g->observed = 0;
        return;
    }
    unsigned i = w_members[g->team->first + (unsigned)last];
    if (!g->since || g->since > campaign->now || g->slot != i || g->marked != g->life[last]) {
        g->since = campaign->now;
        g->slot = i;
        g->marked = g->life[last];
        g->checked = g->announced = 0;
        g->pulses = g->observed = g->reported = 0;
        return;
    }
    if (w_recent(campaign->now, g->since, 5999) || w_recent(campaign->now, g->checked, 31))
        return;
    g->checked = campaign->now;
    /* The effect is only a hint for a separated enemy. Stop as soon
       as the local viewer can see it up close. */
    const WTrack *track = w_track(i);
    const int32_t *view = campaign->down ? campaign->peer_xyz : campaign->state->xyz1000;
    if (w_recent(campaign->now, track->pace.at, W_AUTH_MS)
        && w_distance(track->pace.position, view) > 95. * 95.)
        w_cleanup_visible(campaign, i, g->marked);
    if (campaign->report && !w_recent(campaign->now, g->announced, 4000)) {
        campaign->report("npc.last-watch", g->slot, g->pulses, g->observed);
        g->announced = campaign->now;
        g->reported = 1;
    }
}
#endif
