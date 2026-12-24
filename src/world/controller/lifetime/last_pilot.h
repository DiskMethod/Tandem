#ifndef TANDEM_STATION_LAST_PILOT_H
#define TANDEM_STATION_LAST_PILOT_H

/* One host-authorized correction of a *retained* target. A live selection
   must originate in this NPC's ordinary decision AND shooting module.
   Do not send a survivor preference, replace a still-living target, pick
   between allies, edit a projectile or make a second attack request. */
static void ot_retire_offer(ODDock *dock, uint64_t now) {
    atomic_store(&dock->completion, 0);
    dock->observed.ticket = 0;
    dock->observed.deadline = 0;
    dock->observed.first = now;
}

/* Diagnostic counters can be delayed across an actor handoff. They
   cannot establish that the *present* ticket was used. Count them, but
   advance the readback only on an exact tagged completion. */
static void ot_flush(const Campaign *campaign, unsigned i, ODDock *dock) {
    unsigned skipped = atomic_exchange(&dock->outcome[OT_SKIP], 0);
    unsigned used = atomic_exchange(&dock->outcome[OT_APPLIED], 0);
    unsigned different = atomic_exchange(&dock->outcome[OT_CHANGED], 0);
    if (campaign->report && (skipped || used || different))
        campaign->report("ot.consume", i, used, skipped + 65536LL * different);
    OTRun *p = &dock->observed;
    if (!p->ticket || p->applied || p->closed)
        return;
    uint_fast64_t done = atomic_load_explicit(&dock->completion, memory_order_acquire);
    if ((done >> 8) != p->ticket)
        return;
    unsigned code = (unsigned)(done & 255);
    if (!code) {
        if (p->deadline && w_clock() >= p->deadline) {
            unsigned expected = p->ticket;
            if (atomic_compare_exchange_strong(&dock->planner, &expected, 0)) {
                if (campaign->report)
                    campaign->report("ot.expired", i, od_label(p->choice), p->ticket);
                ot_retire_offer(dock, campaign->now);
            }
        }
        return;
    }
    if (code == OT_SKIP + 1u) {
        ot_retire_offer(dock, campaign->now);
        return;
    }
    /* Only the world update thread reads the actual target descriptors.
       A native call (including a changed or withdrawn record) has happened,
       so never repeat it merely because the next observation is partial. */
    p->applied = campaign->now;
    atomic_store(&dock->completion, 0);
}

static bool ot_readback(const OTRun *p, const ODDrive *drive) {
    if (!drive || !(drive->aim.flags & OD_LOCK)
        || (drive->aim.flags
            & (OD_COMMAND_UNKNOWN | OD_AIM_UNKNOWN | OD_OVERRIDE | OD_MODE_UNKNOWN)))
        return false;
    const uint64_t id = p->choice;
    const uint32_t life = p->generation;
    return id && drive->lane[0].role == id && drive->lane[1].role == id && drive->held == id
           && drive->aim.trigger == id && drive->lane[0].life == life && drive->lane[1].life == life
           && drive->held_life == life && drive->aim.life == life;
}

static bool ot_resolve(const Campaign *campaign, unsigned i, const ODDrive *drive, uintptr_t *actor,
                       WRef *replacement) {
    uint64_t role = drive->lane[1].role;
    if (role == W_PLAYER || role == W_PARTNER) {
        if ((role == W_PLAYER ? campaign->down : campaign->peer_down) || drive->lane[1].life)
            return false;
        *actor = role == W_PLAYER ? campaign->self->actor : campaign->guest->actor;
        return true;
    }
    int site = w_find(role);
    if (site < 0 || (unsigned)site == i || or_seat(od.map, (unsigned)site) < 0
        || w_staged_member(campaign->staged, (unsigned)site))
        return false;
    const WTrack *track = w_track(site);
    WLive live;
    if (!track->life || track->life != drive->lane[1].life || track->terminal || track->inert
        || !w_current(campaign, (unsigned)site, &live) || !w_playing(&live)
        || !w_keep(&track->ref, campaign->read))
        return false;
    *actor = track->ref.actor;
    *replacement = track->ref;
    return true;
}

static void ot_offer(const Campaign *campaign, unsigned n, uintptr_t remote, const ODDrive *drive) {
    ODDock *dock = od.slot + n;
    unsigned i = od.map.first + n;
    OTRun *state = &dock->observed;
    if (!campaign->host || campaign->down == campaign->peer_down || !campaign->engine
        || !w_session(campaign) || !w_anchors(campaign) || !atomic_load(&w_live_lease)) {
        ot_cancel(dock);
        return;
    }
    unsigned lost = campaign->down ? W_PLAYER : W_PARTNER;
    const WRef *actor_ref = &w_track(i)->ref;
    if (state->ticket && (state->lost != lost || state->handle != actor_ref->handle))
        ot_cancel(dock);
    if (state->applied) {
        if (!w_recent(campaign->now, state->applied, 700)) {
            if (campaign->report)
                campaign->report("ot.miss", i, drive ? (int)od_label(drive->lane[0].role) : -1,
                                 drive ? (int)od_label(drive->held) : -1);
            state->applied = 0;
            state->closed = true;
        } else if (ot_readback(state, drive)) {
            if (campaign->report)
                campaign->report("ot.readback", i, od_label(state->choice),
                                 campaign->now - state->applied);
            ot_cancel(dock);
        }
        return;
    }
    if (state->closed) {
        /* One quiet period ends on a positive change of the old lock.
           A missing observation is not permission to submit again. */
        if (drive && (drive->aim.flags & OD_LOCK)
            && !(drive->aim.flags & (OD_AIM_UNKNOWN | OD_COMMAND_UNKNOWN)) && drive->held != lost
            && drive->lane[0].role != lost)
            ot_cancel(dock);
        return;
    }
    if (!drive) {
        ot_cancel(dock);
        return;
    }
    uint64_t next = drive->lane[1].role;
    if (drive->lane[0].role != lost || drive->held != lost || !next || next == lost
        || !(drive->aim.flags & OD_LOCK) || drive->aim.trigger != next
        || drive->aim.life != drive->lane[1].life
        || (drive->aim.flags
            & (OD_COMMAND_UNKNOWN | OD_AIM_UNKNOWN | OD_OVERRIDE | OD_MODE_UNKNOWN))) {
        if (campaign->report && drive->lane[0].role == lost
            && !w_recent(campaign->now, od.handoff[n], 400)) {
            campaign->report("ot.wait", i, od_label(next) + 65536LL * od_label(drive->aim.trigger),
                             od_label(drive->held) + 65536LL * drive->aim.flags);
            od.handoff[n] = campaign->now;
        }
        ot_cancel(dock);
        return;
    }
    if (state->lost != lost || state->choice != next || state->handle != actor_ref->handle
        || state->generation != drive->lane[1].life
        || !w_recent(campaign->now, state->last, OD_LAG)) {
        ot_cancel(dock);
        *state = (OTRun){.lost = lost,
                         .choice = next,
                         .handle = actor_ref->handle,
                         .generation = drive->lane[1].life,
                         .last = campaign->now,
                         .first = campaign->now};
        return;
    }
    state->last = campaign->now;
    if (state->ticket || w_recent(campaign->now, state->first, 100))
        return;
    TandemRead read = campaign->read;
    OTPlan p = {.ref = *actor_ref,
                .primary = campaign->self->actor,
                .partner = campaign->guest->actor,
                .manager = campaign->self->manager,
                .partner_id = campaign->guest->handle,
                .remote = remote,
                .region = (uint32_t)od.raw[n],
                .revision = atomic_load(&w_revision),
                .expiry = w_clock() + OD_LAG};
    if (!ot_resolve(campaign, i, drive, &p.choice, &p.replacement) || !GET(p.primary, 8, p.pilot_id)
        || !GET(actor_ref->actor, 0xa8, p.key) || !GET(actor_ref->actor, 0xa0, p.enemy_team)
        || !GET(p.choice, 0xa0, p.choice_team) || !w_hostile(read, p.primary, actor_ref->actor)
        || !w_hostile(read, actor_ref->actor, p.choice))
        return;
    OTRecall *m = &p.memory;
    m->lost = campaign->down ? p.pilot_id : p.partner_id;
    uint64_t ordinary;
    if (!GET(p.choice, 8, m->choice) || !w_focus(read, actor_ref, w_image, &m->system, &ordinary)
        || ordinary != m->choice || !GET(m->system, 8, m->owner) || !GET(m->system, 0x50, m->record)
        || !ot_validate(read, &p) || !w_anchors(campaign) || !od_try(dock))
        return;
    if (!++dock->next_plan)
        ++dock->next_plan;
    p.ticket = state->ticket = dock->next_plan;
    state->deadline = p.expiry;
    dock->transfer = p;
    atomic_store_explicit(&dock->completion, (uint64_t)p.ticket << 8, memory_order_release);
    atomic_store_explicit(&dock->planner, p.ticket, memory_order_release);
    od_drop(dock);
    if (campaign->report)
        campaign->report("ot.offer", i, lost, od_label(next));
}
#endif
