#ifndef TANDEM_AUTHORITY_OBSERVE_H
#define TANDEM_AUTHORITY_OBSERVE_H

/* Player telemetry. Pick from the existing discovery cache. Additional
   native reads are bounded to one focus actor regardless of crowd size.
   Scope the dispatch counter by command; never publish a handle. */
typedef struct {
    uint64_t epoch, peer, room, info, period;
    unsigned index, life, active;
    uint32_t corrections, large, peak, up, mask, missing;
} OAStats;

static OAStats oa;
static atomic_uintptr_t oa_observed;
static atomic_uint oa_calls, oa_seen;

static void oa_tick_seen(uintptr_t cmd, float dt, uintptr_t caller) {
    if (caller == w_image + WD_INPUT_RET && dt > 0 && dt < .2f) {
        ODDock *dock = od_source(cmd, false);
        if (dock)
            atomic_fetch_add(&dock->local_step, 1);
        atomic_fetch_add_explicit(&oa_calls, 1, memory_order_relaxed);
        if (cmd == atomic_load_explicit(&oa_observed, memory_order_relaxed))
            atomic_fetch_add_explicit(&oa_seen, 1, memory_order_relaxed);
    }
}

static void oa_adjust(unsigned i, double gap) {
    if (!oa.active || i != oa.index || !(gap >= 0 && gap < 1.e8))
        return;
    uint32_t mm = (uint32_t)llround(sqrt(gap) * 1000.);
    ++oa.corrections;
    if (mm > 10000)
        ++oa.large;
    if (mm > oa.peak)
        oa.peak = mm;
}

static unsigned oa_role(const Campaign *campaign, uint64_t target) {
    uint64_t self;
    if (!target || (uint32_t)target == UINT32_MAX
        || !field(campaign->read, campaign->self->actor, 8, &self, sizeof self))
        return 0;
    if (self == target)
        return campaign->host ? 1 : 2;
    if (campaign->guest->handle == target)
        return campaign->host ? 2 : 1;
    int j = w_by_handle(target);
    return j < 0 ? 3 : 4 + (unsigned)j;
}

/* Bit 0: ordinary typed AI, 1: remote non-null, 2: remote table,
   3: same owner, 4: same valid map identity, 5: +3D0 unchanged,
   6: +58 on local command, 7: +6B8 empty, 8: effective +58 on remote,
   9: AC path. The controller type is not evidence it ran. */
static unsigned oa_drivers(const Campaign *campaign, const WRef *actor_ref, uintptr_t *replica) {
    TandemRead read = campaign->read;
    uintptr_t p = 0, a = 0, b = 0, d = 0, e = 0, u = 0, tag = 0;
    uint64_t first = 0, last = 0;
    unsigned mask = actor_ref->ac ? 512u : 0u;
    if (GET(actor_ref->actor, actor_ref->ac ? 0x4710 : 0x4700, p) && p == actor_ref->command
        && GET(p, 0, tag) && tag == campaign->image + W_COM)
        mask |= 1;
    if (GET(actor_ref->actor, actor_ref->ac ? 0x4718 : 0x4708, a) && valid(a) && a != p) {
        mask |= 2;
        if (GET(a, 0, tag) && tag == campaign->image + 0x37dcb98)
            mask |= 4;
        if (GET(a, 0x170, e) && e == actor_ref->actor)
            mask |= 8;
        if (GET(a, 0x1a0, first) && GET(actor_ref->actor, 0xa8, last) && first == last
            && (uint32_t)(first >> 32) != UINT32_MAX)
            mask |= 16;
    }
    if (GET(actor_ref->actor, 0x3d0, d) && d == actor_ref->command)
        mask |= 32;
    if (GET(actor_ref->control, 0x58, b)) {
        if (b == actor_ref->command)
            mask |= 64;
        if (a && a == b)
            mask |= 256;
    }
    if (GET(actor_ref->control, 0x6b8, u) && !u)
        mask |= 128;
    if (replica)
        *replica = a;
    return mask;
}

/* A roster selection can persist for seconds with no oa.alive row.
   Reuse this same read and report only a change of failure reason.
   The next ordinary oa.alive is the recovery evidence, not a timeout. */
enum { OA_NO_READ = 1, OA_DIFFERENT, OA_END, OA_EMPTY, OA_FLAGS, OA_PENDING, OA_CHANGED };

static void oa_miss(const Campaign *campaign, unsigned i, unsigned reason) {
    if (reason != oa.missing)
        campaign->report("oa.unavailable", i, oa.life, reason);
    oa.missing = reason;
}

static void oa_sample(const Campaign *campaign) {
    if (!campaign->report || !campaign->world || !campaign->guest || !campaign->self)
        return;
    if (oa.epoch != campaign->epoch || oa.peer != campaign->peer_epoch
        || oa.room != campaign->room) {
        atomic_store(&oa_observed, 0);
        atomic_store(&oa_seen, 0);
        atomic_store(&oa_calls, 0);
        memset(&oa, 0, sizeof oa);
        oa.epoch = campaign->epoch;
        oa.peer = campaign->peer_epoch;
        oa.room = campaign->room;
        campaign->report("oa.begin", campaign->mission, campaign->host, 1);
    }
    TandemRead read = campaign->read;
    bool survey = !w_recent(campaign->now, oa.info, 410);
    if (survey) {
        oa.info = campaign->now;
        double best = 1.e20;
        unsigned pick = W_MAX;
        for (unsigned k = 0; k < ws.units; k++) {
            unsigned i = ws.active[k];
            const WTrack *track = w_track(i);
            if (track->seen != ws.sweep || !track->ref.actor || !wm_life(campaign, i)
                || w_staged_member(campaign->staged, i))
                continue;
            double bias = i == oa.index && oa.active ? .55 : 1.;
            double score = (track->distance + 10.) * bias;
            if (w_terminal_profile(campaign, w_slots[i]))
                score = -4;
            else if (w_bar(i))
                score = -3. + bias;
            if (score < best) {
                best = score;
                pick = i;
            }
        }
        if (pick < W_MAX) {
            const WTrack *t = w_track(pick);
            unsigned life = campaign->host ? t->life : t->bound_to;
            if (!oa.active || oa.index != pick || oa.life != life) {
                oa.index = pick;
                oa.life = life;
                oa.active = 1;
                oa.mask = UINT_MAX;
                oa.corrections = oa.large = oa.peak = oa.missing = 0;
                campaign->report("oa.select", pick, life, campaign->mission);
                atomic_store(&oa_seen, 0);
            }
            atomic_store(&oa_observed, t->ref.command);
        } else {
            oa.active = 0;
            atomic_store(&oa_observed, 0);
        }
        if (oa.up++ % 3 == 0)
            campaign->report("oa.dispatch", oa.active ? (int)oa.index : -1,
                             atomic_exchange(&oa_calls, 0), atomic_exchange(&oa_seen, 0));
    }
    if (!oa.active || (!survey && w_recent(campaign->now, oa.period, 185)))
        return;
    oa.period = campaign->now;
    unsigned i = oa.index;
    WTrack *s = w_track(i);
    const WRef *actor_ref = &s->ref;
    const WRemote *remote = w_remote(i);
    WLive live;
    if (!w_current(campaign, i, &live)) {
        oa_miss(campaign, i, OA_NO_READ);
        return;
    }
    if ((campaign->host ? s->life : s->bound_to) != oa.life) {
        oa_miss(campaign, i, OA_DIFFERENT);
        return;
    }
    if (!w_playing(&live)) {
        oa_miss(campaign, i,
                (live.ended & 0x27)     ? OA_END
                : !live.ap.current      ? OA_EMPTY
                : (live.seat.flags & 3) ? OA_FLAGS
                                        : OA_PENDING);
        return;
    }
    if (survey) {
        unsigned mask = oa_drivers(campaign, actor_ref, NULL);
        if (mask != oa.mask)
            campaign->report("oa.seat", i, mask, oa.life);
        oa.mask = mask;
    }
    uint64_t held = 0, ordinary = 0;
    uintptr_t sys = 0;
    bool focus = w_focus(read, actor_ref, campaign->image, &sys, &ordinary);
    bool lock = GET(actor_ref->actor, 0x2f0, held);
    WRow body = {0};
    uint32_t number = 0;
    uint8_t pulse = 0;
    float parameter = 0;
    int32_t pending = -1;
    bool valid_body =
        w_row(read, actor_ref->act, true, 0, &body, &number, &parameter, &pending, &pulse);
    if (!w_keep(actor_ref, read)) {
        oa_miss(campaign, i, OA_CHANGED);
        return;
    }
    oa.missing = 0;
    campaign->report("oa.intent", i, focus ? (int)oa_role(campaign, ordinary) : -1,
                     lock ? (int)oa_role(campaign, held) : -1);
    campaign->report("oa.body", i, valid_body ? (int64_t)body.stamp : -1,
                     valid_body ? (int64_t)(body.state | ((unsigned)(pending + 1) << 16)
                                            | ((unsigned)pulse << 30))
                                : -1);
    campaign->report("oa.action", i, campaign->host ? s->body : s->body_received,
                     campaign->host ? s->previous.stamp : remote->latest.body.stamp);
    uint32_t states =
        (unsigned)live.spawn | ((unsigned)live.blocked << 16) | ((unsigned)live.ended << 24);
    campaign->report("oa.alive", i, states, live.ap.current);
    if (!campaign->host) {
        campaign->report("oa.movement", i, oa.corrections, oa.peak);
        oa.corrections = oa.large = oa.peak = 0;
        if (remote->when && campaign->now >= w_motion_at(remote)) {
            double dy =
                ((double)live.pos[1] - campaign->center[1]) * 1000. - remote->latest.point[1];
            campaign->report("oa.height", i, llround(dy), campaign->now - w_motion_at(remote));
        }
    }
    const TDActor *role = td_actor(campaign->mission, w_slots[i]);
    if (role && (role->shield || role->observed > role->count)) {
        og_sight(campaign, i, actor_ref);
        WShield b;
        if (w_shield(campaign, actor_ref, &b)) {
            int64_t fraction = llround(10000. * b.current / b.maximum);
            campaign->report("oa.shield", i, fraction,
                             !campaign->host && remote->armor.capacity > 0
                                 ? llround(10000. * remote->armor.barrier / remote->armor.capacity)
                                 : -1);
        }
        WRegistry reg = {.list = role->effects, .count = role->observed};
        uint64_t mask = 0;
        if (w_membership(campaign, actor_ref, reg, &mask))
            campaign->report("oa.status", i, mask,
                             campaign->host ? -1 : (int64_t)remote->armor.effects);
    }
}
#endif
