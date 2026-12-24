/* Keep participant, arrival and damage observations scoped to the current actor life. */
static unsigned w_trace_role(bool host, uint64_t handle, uint64_t local, uint64_t partner) {
    if (handle == local)
        return host ? 1u : 2u;
    if (handle == partner)
        return host ? 2u : 1u;
    return !handle || (uint32_t)handle == UINT32_MAX ? 0u : 3u;
}

void world_trace_aim(const Campaign *campaign, uint64_t subject, uint32_t release, unsigned stage,
                     unsigned kind, uint64_t local_target) {
    if (!campaign || !campaign->report || !campaign->engine || !campaign->synced || !campaign->guest
        || !release || stage < WA_SOURCE || stage > WA_CHANGED || kind > 5
        || campaign->host != (stage == WA_SOURCE) || !w_session(campaign))
        return;
    if (!ws.trace_start || campaign->now < ws.trace_start
        || campaign->now - ws.trace_start >= 250) {
        ws.trace_count = 0;
        ws.trace_start = campaign->now;
    }
    if (ws.trace_count >= 6)
        return;
    int i = w_participant(campaign, subject, false);
    if (i < 0)
        return;
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    uint64_t local, partner = campaign->guest->handle, ordinary = 0, held = 0, check;
    uintptr_t sys;
    uint32_t life = w_launch_life(campaign, (unsigned)i);
    if (!life || !GET(campaign->self->actor, 8, local) || !local || !partner || local == partner
        || !GET(campaign->guest->actor, 8, check) || check != partner
        || !GET(actor_ref->actor, 8, check) || check != actor_ref->handle)
        return;
    /* Retained aim is separate from the ordinary target cache. Observe without selecting or
     * retargeting. Keep missing evidence unknown. */
    if (w_focus(read, actor_ref, campaign->image, &sys, &ordinary)) {
        if (!GET(actor_ref->actor, 0x2f0, held) || !GET(actor_ref->actor, 0x2f0, check)
            || held != check)
            held = 0;
    } else
        ordinary = 0;
    if (!GET(actor_ref->actor, 8, check) || check != actor_ref->handle)
        return;
    uint32_t epoch = campaign->host ? track->body : track->body_received;
    ++ws.trace_count;
    campaign->report("npc.aim-sample", ((int64_t)life << 16) | (unsigned)i,
                     ((int64_t)release << 16) | (stage << 12) | (kind << 8)
                         | w_trace_role(campaign->host, local_target, local, partner),
                     ((int64_t)epoch << 8)
                         | (w_trace_role(campaign->host, held, local, partner) << 4)
                         | w_trace_role(campaign->host, ordinary, local, partner));
}

static bool w_note(const Campaign *campaign, uint64_t key, uint32_t serial,
                   const LaunchClaim *claim, const LaunchMembers *members) {
    bool native = !claim;
    if (!w_session(campaign) || !campaign->engine || campaign->host)
        return false;
    int i = w_participant(campaign, key, false);
    WLive live;
    if (i < 0 || !w_lookup(campaign, i, &live))
        return false;
    WRelease item = {.revision = atomic_load_explicit(&w_revision, memory_order_acquire),
                     .lifetime = w_launch_life(campaign, (unsigned)i)};
    uint64_t ids[W_ROUNDS];
    if (!w_rounds(campaign, &w_track(i)->ref, w_slots[i], serial, native, &item, ids))
        return native
               && ((serial & 0x3fff) >= W_POOL
                   || (item.tag == serial && item.source == UINT32_MAX));
    if (!native && !w_arrived(campaign, &item, ids, claim, members))
        return false;
    item.order = native ? world_launch_order(campaign, key, item.hand, true) : claim->order;
    item.when = w_clock();
    return w_register(item, ids, native);
}

void world_note_arrival(const Campaign *campaign, const LaunchClaim *claim,
                        const LaunchMembers *members) {
    if (!claim || !members || !campaign->guest || !campaign->engine || !campaign->synced
        || !campaign->world || !w_session(campaign))
        return;
    if (claim->subject == W_PLAYER && campaign->host) {
        w_register_wing(campaign, claim, members);
        return;
    }
    (void)w_note(campaign, claim->subject, claim->serial, claim, members);
}

bool world_note_local(const Campaign *campaign, uint64_t key, uint32_t serial) {
    return w_note(campaign, key, serial, NULL, NULL);
}

void world_wing_origin(const Campaign *campaign, uint32_t code, uint32_t release, int32_t behavior,
                       int32_t projectile, const LaunchMembers *members) {
    if (!campaign || !campaign->report || campaign->host || !campaign->engine || !campaign->world
        || campaign->down || !campaign->pin || !campaign->self || !campaign->guest
        || !campaign->synced || !w_session(campaign) || !release || !members || !members->count
        || members->count > CR_MEMBERS)
        return;
    WRef source = {.actor = campaign->self->actor, .handle = campaign->pin->local_handle};
    WRelease item = {.revision = atomic_load(&w_revision)};
    uint64_t ids[W_ROUNDS];
    if (!w_rounds(campaign, &source, W_PLAYER, code, true, &item, ids)
        || item.rounds != members->count || memcmp(ids, members->ids, item.rounds * 8)
        || item.behavior != behavior || item.bullet != projectile || !w_anchors(campaign))
        return;
    oc_record(campaign, &item, ids, release);
}

void world_release_target(const Campaign *campaign, uint64_t key) {
    if (!campaign || campaign->host || !campaign->engine || campaign->down || !campaign->synced
        || !w_session(campaign))
        return;
    int i = w_participant(campaign, key, false);
    if (i < 0 || w_driven[i] || w_proxy((unsigned)i)
        || w_staged_member(campaign->staged, (unsigned)i))
        return;
    WTrack *track = w_track(i);
    track->play.focused = track->bound_to;
    track->play.fired = campaign->now;
}

static bool w_pilot(const Campaign *campaign, bool guest, WRef *out, Vital *ap) {
    if (!w_ready || !w_domain(campaign) || w_image != campaign->image || !w_anchors(campaign))
        return false;
    TandemRead read = campaign->read;
    uintptr_t actor = guest ? campaign->guest->actor : campaign->self->actor, p;
    WRef actor_ref = {.actor = actor};
    if (!GET(actor, 8, actor_ref.handle) || !GET(actor, 0x320, actor_ref.modules)
        || !GET(actor_ref.modules, 0xa0, actor_ref.damage)
        || !w_owned(campaign->image, read, actor_ref.damage, W_AC_DAMAGE, actor)
        || !vital_read(campaign->image, read, actor, AC6_PLAYER_TYPE, ap) || !ap->current
        || !GET(actor, 0x320, p) || p != actor_ref.modules || !GET(p, 0xa0, p)
        || p != actor_ref.damage)
        return false;
    *out = actor_ref;
    return true;
}

static WImpact w_gauge(const WingImpact *s) {
    WImpact t = {.key = 1,
                 .lifetime = 1,
                 .maximum = s->maximum,
                 .time = s->time,
                 .total = s->total,
                 .count = s->count,
                 .residual = s->residual};
    memcpy(t.entries, s->entries, sizeof(t.entries));
    return t;
}

bool world_valid_impact(const WingImpact *s) {
    if (!s)
        return false;
    WImpact t = w_gauge(s);
    return w_impact_ok(&t);
}

bool world_impact(const Campaign *campaign, bool guest, WingImpact *out) {
    if (!out)
        return false;
    *out = (WingImpact){0};
    WRef a, b;
    Vital ap, again;
    if (!w_pilot(campaign, guest, &a, &ap))
        return false;
    WImpact t = {.key = 1, .lifetime = 1, .maximum = (uint32_t)ap.maximum};
    if (!w_impact(campaign->read, &a, &t) || !w_pilot(campaign, guest, &b, &again)
        || a.damage != b.damage || a.handle != b.handle || again.maximum != ap.maximum)
        return false;
    *out = (WingImpact){.maximum = t.maximum,
                        .time = t.time,
                        .total = t.total,
                        .count = t.count,
                        .residual = t.residual};
    memcpy(out->entries, t.entries, sizeof(out->entries));
    return true;
}

bool world_restore_impact(const Campaign *campaign, const WingImpact *in) {
    WRef guest, primary;
    Vital partner, pilot;
    if (!campaign || !campaign->engine || !world_valid_impact(in) || campaign->peer_down
        || !w_pilot(campaign, true, &guest, &partner) || !w_pilot(campaign, false, &primary, &pilot)
        || guest.damage == primary.damage || guest.handle == primary.handle
        || (uint32_t)partner.maximum != in->maximum)
        return false;
    WImpact t = w_gauge(in);
    return w_restore_impact(campaign, &w_path, guest.damage, &t);
}
