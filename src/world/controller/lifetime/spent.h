#ifndef TANDEM_STATION_SPENT_H
#define TANDEM_STATION_SPENT_H

/* A named companion's AP may be a mission input seconds BEFORE its ending
   bit. The session, lifetime and two observations in drain.h remain
   mandatory. This supplies independent, brief permission only for those
   placements that have a matching native AP wait AND an authored zero
   selector. It is not a general escort, neutral, or defeat permission. */
static bool av_listening(const Campaign *campaign) {
    return campaign && campaign->engine && campaign->world && campaign->synced && campaign->linked
           && campaign->now && campaign->now == ws.now
           && campaign->mission == campaign->peer_mission && campaign->scene
           && campaign->scene != UINT32_MAX && campaign->scene == campaign->peer_scene
           && !(campaign->down && campaign->peer_down) && w_session(campaign);
}

static bool av_bound(const Campaign *campaign, const AVWatch *v, const WTrack *track) {
    return v->local && v->sender && v->local == track->life
           && v->revision == atomic_load(&w_revision)
           && v->sender == (campaign->host ? track->life : track->bound_to)
           && v->handle == track->ref.handle && !track->terminal && !track->inert
           && track->authority >= track->bound
           && w_recent(campaign->now, track->authority, W_VITAL_MS);
}

static bool av_target(const Campaign *campaign, const AVWait *r, const WLive *live) {
    unsigned i = r->index;
    const WRef *ref = &w_track(i)->ref;
    const WRoute *route = w_route(campaign->mission);
    if (!route || route->mst != r->mst || !ref->ac || ref->definition != r->definition
        || !w_slots[i] || w_bar(i) || w_driven[i] || w_proxy(i) || !w_rule_index[i]
        || w_staged_member(campaign->staged, i) || w_end_index(campaign, r->entity) != (int)i
        || !w_phase_subject(campaign, route, i, r->entity) || live->seat.flags & 3
        || live->seat.want != 4 || (live->retiring & 0x40) || (live->spawn & 1)
        || (live->ended & 0x27) || (live->blocked & 1) || ref->actor == campaign->self->actor
        || ref->actor == campaign->guest->actor || ref->body == campaign->self->physics
        || ref->body == campaign->guest->physics || !w_path.entity
        || w_relation(campaign->read, campaign->self->actor, ref->actor) != 0)
        return false;
    WRegistry reg = w_registry(campaign, w_slots[i]);
    uint32_t key[3] = {reg.local, 0, UINT16_MAX};
    return reg.generic && reg.local == 2100000000u + 10000u * r->mst + r->entity
           && w_named(campaign, ref, reg, key);
}

/* Called on the engine thread AFTER world_tick. Bind a real live body
   before either wait becomes true. Repeated negative polls use that
   receipt, not an extra map traversal every frame. Recheck at spend. */
void world_vital_watch(const Campaign *campaign, unsigned j, uint64_t occurrence, bool local,
                       bool peer) {
    if (j >= AV_WAITS || !av_listening(campaign) || !(occurrence >> 8) || (occurrence & 255) != 1)
        return;
    const AVWait *r = av_waits + j;
    WTrack *track = w_track(r->index);
    AVWatch *v = ws.waits + j;
    if (v->occurrence != occurrence || !av_bound(campaign, v, track)
        || !w_recent(campaign->now, v->at, 230)) {
        *v = (AVWatch){0};
        uint32_t sender = campaign->host ? track->life : track->bound_to;
        if (local || peer || !sender || !track->life || track->inert || track->terminal
            || track->authority < track->bound
            || !w_recent(campaign->now, track->authority, W_AUTH_MS))
            return;
        WLive live;
        if (!w_current(campaign, r->index, &live) || !w_playing(&live)
            || !av_target(campaign, r, &live))
            return;
        if (campaign->host) {
            if (!track->sent || !(track->phase & W_ACTIVE) || !track->applied_hp)
                return;
        } else {
            const WRemote *remote = w_remote(r->index);
            if (!track->last_frame || track->last_frame != remote->frame
                || remote->latest.lifetime != sender || !(remote->latest.flags & W_ACTIVE)
                || !remote->latest.health || live.spawn != remote->latest.placement
                || remote->latest.maximum != (uint32_t)live.ap.maximum
                || remote->latest.base != (uint32_t)live.ap.base)
                return;
        }
        *v = (AVWatch){.occurrence = occurrence,
                       .handle = track->ref.handle,
                       .revision = atomic_load(&w_revision),
                       .local = track->life,
                       .sender = sender,
                       .spawn = live.spawn,
                       .base = live.ap.base,
                       .maximum = live.ap.maximum};
        if (campaign->report)
            campaign->report("av.bind", r->index, r->site, sender);
    }
    /* The host must be polling TRUE, the recipient FALSE for the same
       waited site, with a new peer announcement. No grant is predicted. */
    bool permit = campaign->host ? local : (!local && peer);
    if (permit && !v->permit) {
        if (campaign->host)
            track->rush = true;
        if (campaign->report)
            campaign->report("av.level", r->index, r->site, v->sender);
    }
    v->permit = permit;
    v->turn = ws.watch_turn;
    v->at = campaign->now;
}

/* The pre-AP lane must not turn a prediction into a debit through a
   local protection AC6's negative-delta path would have honored. Normal
   terminal readback and notification retain their own policy. */
static inline bool av_blocked(const WRef *actor_ref, TandemRead read) {
    uint8_t state, extra;
    uint32_t control;
    return !GET(actor_ref->actor, 0x367, state) || (state & 4)
           || !GET(actor_ref->actor, 0x36a, extra) || (extra & 16)
           || !GET(actor_ref->logic, 0x148, control) || (control & 3);
}

/* A previously active body that is already dry, but doesn't qualify
   for a DRAINED lease, isn't equivalent to an unopened spawn. The game
   may confirm its ending during the 650 ms idle interval. Observe one
   byte as an early scheduling hint only. w_capture must independently
   revalidate the whole identity and the native ending before sending. */
static inline bool av_closing(const Campaign *campaign, const WTrack *track, unsigned age) {
    if (!track->sent || track->applied_hp || track->phase || track->terminal || track->inert
        || age < 30 || track->authority < track->bound
        || !w_recent(campaign->now, track->authority, 13000))
        return false;
    TandemRead read = campaign->read;
    uint8_t ended;
    return GET(track->ref.actor, 0x366, ended) && (ended & 7);
}

static bool av_check(const Campaign *campaign, unsigned i, const WLive *live, unsigned j) {
    if (j >= AV_WAITS || i != av_waits[j].index || !av_listening(campaign))
        return false;
    const AVWatch *v = ws.waits + j;
    const WTrack *track = w_track(i);
    TandemRead read = campaign->read;
    uint8_t flags;
    if (!v->permit || v->turn + 1u != ws.watch_turn || !w_recent(campaign->now, v->at, 120)
        || !av_bound(campaign, v, track) || v->spawn != live->spawn
        || v->maximum != live->ap.maximum || v->base != live->ap.base
        || (campaign->host ? live->ap.current != 0 : !w_playing(live))
        || !av_target(campaign, av_waits + j, live) || !GET(track->ref.actor, 0x365, flags)
        || (flags & 0x20) || (!campaign->host && av_blocked(&track->ref, read))
        || av_open(read, track->ref.data, 0x33) != AV_RATIO)
        return false;
    WLive after;
    return w_current(campaign, i, &after) && !memcmp(live, &after, sizeof after)
           && av_bound(campaign, v, track) && av_open(read, track->ref.data, 0x33) == AV_RATIO;
}
#endif
