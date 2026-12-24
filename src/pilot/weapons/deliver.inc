/* Match pending remote releases to local behavior and discard stale deliveries. */
static bool group_aim(TandemRead read, uintptr_t group, const ShotLocal *reuse) {
    struct {
        uint8_t kind, pad[7];
        uint64_t target;
    } aim;

    return !reuse
           || (GET(group, 0x5a0, aim) && aim.kind == reuse->kind
               && (!aim.kind || aim.kind >= 4 || aim.target == reuse->target));
}

static bool group_match(TandemRead read, uint32_t serial, uint64_t owner, uint32_t series,
                        const LaunchPermit *p, const ShotLocal *reuse) {
    uintptr_t base;
    uint32_t idx = serial & CS_KEY_BITS, check, tag, count;
    uint64_t name;
    uint8_t flags;
    if (idx >= CAP_GROUPS || !GET(state.manager, 0x20, base) || !valid(base))
        return false;
    uintptr_t group = base + GROUP_BYTES * idx;
    LaunchView view = {0};
    return group_aim(read, group, reuse) && GET(group, 0x418, check) && check == serial
           && GET(group, 0x434, flags) && (flags & 9) == 9 && GET(group, 0x490, name)
           && name == owner && GET(group, 0x41c, tag) && tag == nr_source_tag(series)
           && launch_read(read, state.manager, group, owner, &view) && view.serial == check
           && view.behavior == p->behavior && view.bullet == p->projectile
           && launch_instance(read, &view, &count) && group_aim(read, group, reuse);
}

static unsigned receive_due(const Campaign *campaign, const CShot *shot, Delivery *delivery) {
    bool early = delivery && campaign->now < delivery->due;
    if ((shot->actor == CS_PILOT && campaign->peer_down)
        || (shot->actor != CS_PILOT && campaign->host))
        return CS_WRONG_OWNER;
    uintptr_t actor, mgr, pool;
    uint64_t local;
    LaunchPermit p;
    if (!cs_permit(campaign, shot, true, &p, &actor, &local))
        return CS_NO_PERMIT;
    int32_t pos[3];
    if (!location(campaign, shot->actor, true, pos))
        return CS_NO_POSITION;
    CTransform t;
    if (!cs_transform(shot, campaign->center, &t))
        return CS_BAD_TRANSFORM;
    double d2 = 0;
    for (unsigned i = 0; i < 3; i++) {
        double delta = pos[i] - campaign->center[i] * 1000. - shot->origin[i];
        d2 += delta * delta;
    }
    if (d2 > 800000. * 800000.)
        return CS_TOO_DISTANT;
    /* The partner's animation graph starts and stops core expansions
       such as Assault Armor. Each release describes a stage of that action,
       not a new attack. A second effect would have no matching stop. */
    if (shot->actor == CS_PILOT && td_core_action(p.behavior)
        && assembly_expansion(campaign, true, p.behavior)) {
        if (campaign->report)
            campaign->report("pilot.core-owned", shot->serial, p.behavior, p.projectile);
        return CS_GRAPH_OWNED;
    }
    if (shot->actor >= CS_NPC && campaign->projection_fence) {
        ProjectionFence f = campaign->projection_fence(campaign, shot->actor);
        if (f.local && campaign->now >= f.local && campaign->now - f.local <= CS_NPC_FRESH)
            for (unsigned j = 0; j < CS_CACHE; j++)
                if (state.observed[j].actor == shot->actor && state.observed[j].time <= f.local)
                    state.observed[j].used = true;
    }
    bool core = false, rack = false;
    if (shot->actor >= CS_NPC && (td_core_action(p.behavior) || td_volley(p.behavior))) {
        enum WEmitter origin = world_emitter(campaign, shot->actor, actor, local, &p);
        if (origin == WE_EXPIRED)
            return CS_NO_PERMIT;
        core = origin == WE_AC && td_core_action(p.behavior);
        rack = origin == WE_VOLLEY;
    }
    unsigned late = delivery && !early ? (unsigned)(campaign->now - delivery->due) : 0;
    enum CSPrediction prior_shot =
        core || rack ? cy_predict(shot, campaign->now, core, true) : predicted(shot, campaign->now);
    if (prior_shot == CS_PREDICTED || prior_shot == CS_DIFFERENT_RAY) {
        cy_matched(campaign, shot, prior_shot, late, core || rack,
                   delivery && delivery->checked_at);
        return NF_ACCEPTED;
    }
    /* A core or authored volley stage belongs to its native action. A
       second independent ReceiveGroup has no matching graph exit. Do not
       start one, even on a missing, ambiguous or very late local birth.
       This does not suppress, authorize or deduplicate the game's hits. */
    if (core || rack) {
        if (cy_check(campaign, shot, delivery, true))
            cy_observe_later(delivery, local);
        else
            cy_unseen(campaign, shot, late);
        return CS_GRAPH_OWNED;
    }
    if (prior_shot == CS_CONFLICT) {
        world_trace_aim(campaign, shot->actor, shot->serial, WA_CONFLICT, 0, 0);
        ++state.conflicts;
        return CS_HOLD_LOCAL;
    }
    if (cy_check(campaign, shot, delivery, false))
        return CS_CHECK_LOCAL;
    if (!shot_ready(campaign, &mgr, &pool) || mgr != state.manager || pool != state.pool)
        return CS_POOL_UNAVAILABLE;
    ShotLocal job = {.binding = {.image = campaign->image,
                                 .actor = actor,
                                 .manager = mgr,
                                 .owner = local,
                                 .dispatch = 1},
                     .local = t,
                     .auth = p,
                     .series = shot->series,
                     .kind = shot->target_kind,
                     .target = UINT64_MAX,
                     .bone = shot->bone,
                     .component = !!(shot->flags & CS_OFFSET),
                     .weapon = !!(shot->flags & CS_WEAPON),
                     .extra = !!(shot->flags & CS_EXTRA)};
    if (shot->target) {
        job.target = target_handle(campaign, shot->target);
        ++state.targets;
        if (job.target == UINT64_MAX || job.target == local) {
            /* Never downgrade a lock just because we looked earlier. */
            if (early)
                return NF_TARGET;
            if (down_target(campaign, other_seat(shot->target)))
                ++state.unlocked;
            job.kind = CS_FREE;
            ++state.substituted;
        }
    }
    TandemRead read = campaign->read;
    uintptr_t base;
    if (!GET(mgr, 0x20, base) || !valid(base))
        return CS_POOL_UNAVAILABLE;
    Sequence *prior = &state.mirror[shot->series % CS_CACHE];
    LaunchMembers before;
    if (prior->series == shot->series && prior->owner == local
        && campaign->now - prior->updated <= 5000) {
        uintptr_t pg = base + (prior->group & CS_KEY_BITS) * GROUP_BYTES;
        LaunchMembers compare;
        if (group_match(read, prior->group, local, shot->series, &p, &job)
            && cr_keys(read, pg, &before) && before.count && cr_keys(read, pg, &compare)
            && cr_same(&before, &compare)) {
            job.binding.reuse = 1;
            job.binding.previous = prior->group;
        } else
            ++state.regrouped;
    }
    uint32_t fresh;
    ++state.checked;
    uint64_t revision = world_launch_revision();
    unsigned step = cs_project(&job, &fresh);
    if (!early && job.kind > 0 && job.kind < 4 && (step == NF_GEOMETRY || step == NF_TARGET)) {
        /* The target was unloaded in this frame. The exact prior check
           failed before submission; one free point may be substituted. */
        job.kind = CS_FREE;
        job.target = UINT64_MAX;
        job.binding.reuse = 0;
        job.binding.previous = 0;
        ++state.substituted;
        step = cs_project(&job, &fresh);
    }
    if (step == NF_ACCEPTED) {
        ++state.accepted;
        if (shot->actor >= CS_NPC)
            cy_trace(campaign, shot, CY_REPLICA, late);
        if (campaign->host && campaign->report && shot->actor == CS_PILOT)
            campaign->report("oc.accepted", shot->serial, p.behavior, p.projectile);
        if (delivery && campaign->host && campaign->report && shot->actor == CS_PILOT) {
            campaign->report("ab.service", shot->serial, campaign->now - delivery->at,
                             early ? delivery->due - campaign->now : 0);
            campaign->report("ab.origin", shot->serial, (int32_t)lround(sqrt(d2)),
                             shot->target_kind);
        }
        if (job.binding.reuse)
            ++state.reused;
        *prior = (Sequence){local, campaign->now, fresh, shot->series};
        unsigned ix = fresh & CS_KEY_BITS;
        if (ix < CAP_GROUPS) {
            LaunchClaim claim = {.room = campaign->room,
                                 .epoch = campaign->epoch,
                                 .peer = campaign->peer_epoch,
                                 .scene = campaign->scene,
                                 .at = campaign->now,
                                 .revision = revision,
                                 .manager = mgr,
                                 .pool = pool,
                                 .group = base + ix * GROUP_BYTES,
                                 .subject = shot->actor,
                                 .order = shot->order,
                                 .actor = actor,
                                 .owner = local,
                                 .serial = fresh,
                                 .release = shot->serial,
                                 .tag = nr_source_tag(shot->series),
                                 .kind = (uint8_t)job.kind,
                                 .target = job.target,
                                 .component = job.component,
                                 .bone = job.bone,
                                 .behavior = p.behavior,
                                 .bullet = p.projectile,
                                 .dummy = p.dummy};
            memcpy(claim.point, shot->aim, sizeof(claim.point));
            bool retained = job.binding.reuse && job.binding.previous == fresh;
            CRPending *pending = cr_begin(&state.book, &claim, retained ? &before : NULL);
            if (pending)
                cr_observe(&state.book, campaign, pending);
        } else if (ix == 0x3ffe && shot->actor == CS_PILOT) {
            LaunchView view = {0};
            uint32_t count;
            if (launch_newest(campaign->image, campaign->read, campaign->guest->actor, fresh, &view)
                && view.owner == local && view.behavior == p.behavior && view.bullet == p.projectile
                && launch_instance(campaign->read, &view, &count))
                ++state.book.overflow;
            else
                ++state.book.invalid;
        } else
            ++state.book.invalid;
    }
    return step;
}

static inline unsigned receive_one(const Campaign *campaign, const CShot *shot) {
    return receive_due(campaign, shot, NULL);
}
