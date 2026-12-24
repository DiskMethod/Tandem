#ifndef STATION_EFFECT_CYCLE_H
#define STATION_EFFECT_CYCLE_H

/* The armor mailbox is deliberately latest-value: never play a backlog
   of shields, floors, immunity or AP. A local script can consume a marker
   in between service turns, though. A proved *opposite* pair in that gap
   is evidence that a previous local delivery no longer covers this signal.
   Store only a mask, not operands, object references or replay commands. */
static bool ec_live(const Campaign *campaign, const WTrack *track, const WRemote *remote,
                    const WArmor *armor) {
    return track->life && track->last_armor && track->bound_to == armor->lifetime
           && track->ref.actor && !track->terminal && !track->inert
           && remote->latest.lifetime == armor->lifetime && remote->latest.key == armor->key
           && remote->latest.maximum == armor->maximum && remote->latest.health
           && (remote->latest.flags & W_ACTIVE) && remote->when >= track->bound
           && w_recent(campaign->now, remote->when, W_VITAL_MS);
}

static bool ec_matches(const Campaign *campaign, const WTrack *track, const EffectCycle *v) {
    return v->owner == track->life && v->applied == track->last_armor
           && v->revision == atomic_load(&w_revision) && v->first >= track->bound
           && w_recent(campaign->now, v->first, W_VITAL_MS);
}

/* Serialized with world consumption. No game reads or writes here.
   Sample order is local to the sender. A receipt clock may be identical
   for an entire burst. Even a new serial is not a second engine sample. */
static void ec_receive(const Campaign *campaign, unsigned i, const WArmor *armor, uint64_t source) {
    WRemote *remote = w_remote(i);
    WTrack *track = w_track(i);
    EffectCycle *v = &remote->effects;
    uint64_t before = v->source;
    v->source = source;
    if (source && before && source <= before)
        remote->steady = 0;
    if (!source || !before || source <= before || source - before > W_VITAL_MS
        || !(remote->constant & W_STATUS) || remote->armor_before < track->bound
        || !w_recent(campaign->now, remote->armor_before, W_VITAL_MS)
        || !ec_live(campaign, track, remote, armor)) {
        v->opposite = 0;
        return;
    }
    if (v->opposite && !ec_matches(campaign, track, v))
        v->opposite = 0;
    uint64_t flipped = remote->steady
                       & ((track->settled_effects & (track->authored_effects ^ armor->effects))
                          | (track->played & ~armor->effects));
    if (!flipped)
        return;
    if (!v->opposite) {
        v->owner = track->life;
        v->revision = atomic_load(&w_revision);
        v->first = remote->armor_before;
        v->applied = track->last_armor;
    }
    v->opposite |= flipped;
}

/* Used immediately before replacing last_armor. Do not carry evidence
   through another owner, unobserved gap or retirement. */
static uint64_t ec_consume(const Campaign *campaign, const WTrack *track, WRemote *remote) {
    EffectCycle *v = &remote->effects;
    uint64_t available = v->opposite;
    v->opposite = 0;
    return available && ec_matches(campaign, track, v)
                   && ec_live(campaign, track, remote, &remote->armor)
               ? available
               : 0;
}
#endif
