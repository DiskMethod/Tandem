#ifndef TANDEM_STATION_SHIELD_H
#define TANDEM_STATION_SHIELD_H

/* A scalar is a state, not a damage command. Give the native
   comparison boundaries the same delivery as a change of phase. Keep
   changes inside one band lossy and supersedable. No AP inference.
   4:1009 on this build uses current/maximum, compared as floats:
   below full, <= half and <= 0. Negative spent charge is valid. */
static inline unsigned ag_band(const WArmor *armor) {
    if (!(armor->fields & W_SHIELD))
        return 0;
    float q = armor->barrier / armor->capacity;
    return q <= 0.f ? 1u : q <= .5f ? 2u : q < 1.f ? 3u : 4u;
}

static inline bool ag_change(const WArmor *armor, const WArmor *b) {
    return (b->fields & W_SHIELD)
           && (armor->key != b->key || armor->lifetime != b->lifetime
               || armor->capacity != b->capacity || ag_band(armor) != ag_band(b));
}

static inline bool ag_current(const Campaign *campaign, const WTrack *track,
                              const WRemote *remote) {
    const WArmor *armor = &remote->armor;
    return !campaign->host && campaign->engine && campaign->synced && campaign->linked
           && campaign->world && ct_prepared(track, remote, armor->frame) && track->ref.actor
           && !track->terminal && !track->inert && track->bound_to && remote->latest.health
           && (remote->latest.flags & W_ACTIVE) && (armor->fields & W_SHIELD)
           && armor->lifetime == track->bound_to && armor->lifetime == remote->latest.lifetime
           && remote->latest.key == armor->key && armor->maximum == remote->latest.maximum
           && remote->armor_time >= track->bound && remote->when >= track->bound
           && w_recent(campaign->now, remote->when, W_AUTH_MS)
           && w_recent(campaign->now, remote->armor_time, W_POSE_MS);
}

/* Service can be deferred only BEFORE the native commit. Refuse every
   newer sample, even if the new one is unevaluable. Never feed it back
   into the script, status, AP or protection consumers. */
static bool ag_pending(const Campaign *campaign, WTrack *track, const WRemote *remote) {
    AGTicket *t = &track->shield;
    if (!t->serial)
        return false;
    if (t->serial != track->last_armor || t->serial != remote->armoring || t->owner != track->life
        || t->revision != atomic_load(&w_revision) || !t->remaining
        || !w_recent(campaign->now, t->start, 130) || !ag_current(campaign, track, remote)) {
        *t = (AGTicket){0};
        ++ws.shield_lapsed;
        return false;
    }
    return campaign->now > t->when;
}

static inline bool ag_service(const Campaign *campaign, WTrack *track, const WRemote *remote) {
    return (ag_pending(campaign, track, remote) || remote->armoring > track->last_armor)
           && ct_prepared(track, remote, remote->armor.frame)
           && remote->armor.lifetime == remote->latest.lifetime
           && remote->armor.maximum == remote->latest.maximum
           && w_recent(campaign->now, remote->armor_time, W_VITAL_MS)
           && remote->armor_time >= track->bound;
}

static inline bool ag_urgent(const Campaign *campaign, WTrack *track, const WRemote *remote) {
    return (track->shield.serial || (remote->armoring > track->last_armor && remote->charge_edge))
           && ag_service(campaign, track, remote) && (remote->latest.flags & W_ACTIVE);
}

enum AGResult { AG_READY, AG_WAIT, AG_REJECT };

/* The native encoder writes only into our temporary. When a prior local
   module was acquired it cannot be replaced in a retry. A different
   module on this actor is not an excuse to spend the same observation
   twice. Setting the 4-byte gauge never sets the mode, recharge timers,
   phase flags, damage attribution, shield FX or AP. */
static enum AGResult ag_project(const Campaign *campaign, const WRef *actor_ref,
                                const WArmor *armor, AGTicket *t) {
    WShield b, next;
    TandemRead read = campaign->read;
    uintptr_t module;
    if (!w_path.barrier_write || !w_path.barrier_read || !w_keep(actor_ref, read))
        return AG_REJECT;
    if (!GET(actor_ref->modules, 0x148, module) || !module)
        return AG_WAIT;
    if ((t->module && t->module != module) || !valid(module)
        || !w_owned(campaign->image, read, module, W_BARRIER, actor_ref->actor))
        return AG_REJECT;
    t->module = module;
    if (!w_shield(campaign, actor_ref, &b))
        return AG_WAIT;
    if (b.module != module)
        return AG_REJECT;
    if (b.maximum != armor->capacity)
        return AG_WAIT;
    float local = fminf(b.maximum, fmaxf(-.0001f, armor->barrier));
    if (local == b.current)
        return AG_READY;
    _Alignas(16) unsigned char temporary[0x90] = {0}, encoded[16] = {0};
    memcpy(temporary + 0x84, &local, sizeof(local));
    uint32_t used = 0;
    if (!w_path.barrier_write(temporary, encoded, sizeof(encoded), &used) || used != 4
        || memcmp(encoded, &local, 4))
        return AG_REJECT;
    if (!w_shield(campaign, actor_ref, &next))
        return AG_WAIT;
    if (next.module != module || !w_keep(actor_ref, read)
        || t->revision != atomic_load(&w_revision))
        return AG_REJECT;
    if (next.current != b.current || next.maximum != b.maximum)
        return AG_WAIT;
    if (!w_path.barrier_read(module, encoded, used) || !w_shield(campaign, actor_ref, &next)
        || next.module != module || next.current != local || next.maximum != b.maximum)
        return AG_REJECT;
    ++ws.shields;
    return AG_READY;
}

static void ag_deliver(const Campaign *campaign, WTrack *track, const WRemote *remote, bool retry) {
    AGTicket t = retry ? track->shield
                       : (AGTicket){.owner = track->life,
                                    .serial = remote->armoring,
                                    .revision = atomic_load(&w_revision),
                                    .remaining = 3,
                                    .start = campaign->now};
    track->shield = (AGTicket){0};
    if (!(remote->armor.fields & W_SHIELD) || campaign->host || !remote->latest.health
        || !(remote->latest.flags & W_ACTIVE) || remote->latest.key != remote->armor.key
        || remote->latest.maximum != remote->armor.maximum)
        return;
    if (retry) {
        if (!t.remaining)
            return;
        --t.remaining;
    }
    enum AGResult rc = ag_project(campaign, &track->ref, &remote->armor, &t);
    if (rc == AG_WAIT && t.remaining && t.revision == atomic_load(&w_revision)
        && ag_current(campaign, track, remote)) {
        t.when = campaign->now;
        track->shield = t;
        if (!retry)
            ++ws.shield_held;
    } else if (rc == AG_READY) {
        /* A pending, rejected or exhausted ticket is NOT a successful
           readback. A successful retry may acknowledge only its row. */
        if (t.serial == track->receipt.serial && t.owner == track->life
            && t.revision == track->receipt.revision && ag_current(campaign, track, remote))
            track->receipt.pending &= ~W_SHIELD;
        if (ag_current(campaign, track, remote) && track->ref.map < W_MAPS
            && track->ref.index < w_maps[track->ref.map].count
            && t.revision == atomic_load(&w_revision))
            charge_confirm(w_maps[track->ref.map].first + track->ref.index, track->ref.handle,
                           t.module, remote->armor_time, t.revision, remote->armor.capacity,
                           remote->armor.barrier);
        if (retry)
            ++ws.shield_recovered;
    } else {
        if (retry)
            ++ws.shield_lapsed;
        ++ws.phase_rejects;
    }
}
#endif
