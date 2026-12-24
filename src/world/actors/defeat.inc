/* A zero reading and a confirmed terminal receipt are different observations. */
static uint32_t w_end_life(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    unsigned revision = atomic_load(&w_revision);
    if (campaign->host) {
        if (!track->terminal)
            return 0;
        for (unsigned k = 0; k < W_CUES; k++) {
            const WTerminal *t = ws.terminal + k;
            if (t->index == i && t->deliveries && t->frame.lifetime == track->life
                && t->frame.key == w_slots[i] && w_retained(campaign, t, revision)
                && revision == atomic_load(&w_revision))
                return track->life;
        }
        return 0;
    }
    const WFrame *frame = &w_remote(i)->latest;
    if (!track->bound_to || track->bar_defeat != track->bound_to
        || track->proof_revision != revision || !w_recent(campaign->now, track->proof_at, 4200)
        || frame->lifetime != track->bound_to || frame->key != w_slots[i]
        || !(frame->flags & W_DEFEAT) || (frame->flags & W_HIDDEN) || frame->health)
        return 0;
    /* A released slot is not evidence by itself. At this point we have
       the prior independent local readback for the same terminal. */
    TandemRead read = campaign->read;
    uintptr_t here, again;
    if (!GET(track->ref.slot, 0, here))
        return 0;
    if (here) {
        WLive live;
        if (here != track->ref.actor || !w_current(campaign, i, &live) || live.ap.current
            || !(live.ended & 7) || frame->base != (uint32_t)live.ap.base
            || frame->maximum != (uint32_t)live.ap.maximum)
            return 0;
    }
    return GET(track->ref.slot, 0, again) && again == here && revision == atomic_load(&w_revision)
               ? track->bound_to
               : 0;
}

uint32_t world_defeat_receipt(const Campaign *campaign, uint32_t entity) {
    int i = w_end_index(campaign, entity);
    return i < 0 ? 0 : w_end_life(campaign, (unsigned)i);
}

/* The story may consume paired AP=0 before the actor finishes dying.
   Pin only a previously active, independently read dry actor. A fresh
   confirmed ending may continue (never start) this trail. A new active
   frame, even on the SAME slot and host lifetime, changes last_live. */
bool world_zero_trail(const Campaign *campaign, uint32_t entity, WorldTrail *trail) {
    int pos = w_end_index(campaign, entity);
    if (pos < 0 || !trail || !campaign->now || ws.now != campaign->now || !campaign->scene
        || campaign->scene == UINT32_MAX || campaign->scene != campaign->peer_scene)
        return false;
    unsigned i = (unsigned)pos;
    const WTrack *track = w_track(i);
    WorldTrail seen = {.last_live = track->authority,
                       .sender = campaign->host ? track->life : track->bound_to,
                       .local = track->life,
                       .revision = atomic_load(&w_revision)};
    if (!seen.sender || seen.sender > UINT16_MAX || !seen.local || !seen.last_live
        || seen.last_live < track->bound || w_proxy(i)
        || !w_recent(campaign->now, seen.last_live, 18000))
        return false;
    if (trail->sender) {
        if (seen.sender != trail->sender || seen.local != trail->local
            || seen.revision != trail->revision || seen.last_live != trail->last_live)
            return false;
        if (w_end_life(campaign, i) == seen.sender) {
            /* A slot already released by the game still needs its own
               retained receipt; an occupied one must remain the same. */
            TandemRead read = campaign->read;
            uintptr_t slot;
            WLive live;
            if (!GET(track->ref.slot, 0, slot)
                || (slot
                    && (!w_live(campaign, &track->ref, &live) || live.ap.current
                        || !(live.ended & 7) || live.spawn != trail->placement
                        || live.ap.maximum != trail->maximum || live.ap.base != trail->base)))
                return false;
            return seen.revision == atomic_load(&w_revision);
        }
    }
    WLive v;
    /* AC6 can raise the local ending bits between two world sends. Keep
       checking a still-zero body; only w_end_life can certify the end. */
    bool current = trail->sender && w_recent(campaign->now, track->verified, 180)
                       ? w_live(campaign, &track->ref, &v)
                       : w_current(campaign, i, &v);
    if (!current || v.ap.current || (v.ended & 0x20) || (v.retiring & 0x40) || (v.spawn & 1)
        || (v.seat.flags & 3) || v.seat.want != 4 || (v.blocked & 1))
        return false;
    seen.maximum = v.ap.maximum;
    seen.base = v.ap.base;
    seen.placement = v.spawn;
    if (trail->sender
        && (seen.maximum != trail->maximum || seen.base != trail->base
            || seen.placement != trail->placement))
        return false;
    if (campaign->host) {
        if (!track->drains || !track->sent || track->terminal || track->phase != W_DRAINED
            || track->applied_hp || !w_recent(campaign->now, track->sampled, W_VITAL_MS))
            return false;
    } else {
        const WRemote *remote = w_remote(i);
        const WFrame *frame = &remote->latest;
        if (!track->last_frame || track->set_zero != seen.sender
            || remote->frame != track->last_frame || frame->flags != W_DRAINED || frame->health
            || frame->lifetime != seen.sender || frame->key != w_slots[i]
            || frame->placement != v.spawn || frame->maximum != (uint32_t)v.ap.maximum
            || frame->base != (uint32_t)v.ap.base
            || !w_recent(campaign->now, remote->when, W_VITAL_MS))
            return false;
    }
    if (seen.revision != atomic_load(&w_revision))
        return false;
    *trail = seen;
    return true;
}
