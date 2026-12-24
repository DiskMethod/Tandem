#ifndef TANDEM_STATION_RETARGET_H
#define TANDEM_STATION_RETARGET_H

/* A plan is scoped to one controller, its next eligible tick, one
   observed dead pilot and one independently chosen replacement. No
   worker follows the mutable campaign roster or calls the transport. */
static inline void ot_cancel(ODDock *dock) {
    atomic_store(&dock->planner, 0);
    atomic_store(&dock->completion, 0);
    dock->observed = (OTRun){0};
}

static bool ot_validate(TandemRead read, const OTPlan *p) {
    const WRef *actor_ref = &p->ref;
    const OTRecall *memory = &p->memory;
    uintptr_t focus, cmd = 0, shoot, modules, vital;
    uint64_t current, aim, locked, primary;
    uint8_t team, retire, disabled;
    WHead target;
    int32_t life;
    if (p->expiry <= w_clock() || !atomic_load(&w_live_lease)
        || p->revision != atomic_load(&w_revision))
        return false;
    ODLease lease = {.ref = *actor_ref,
                     .manager = p->manager,
                     .primary = p->primary,
                     .partner = p->partner,
                     .partner_id = p->partner_id,
                     .remote = p->remote,
                     .key = p->key,
                     .pose = {.area = p->region}};
    return od_seat(&lease, &cmd) && cmd == actor_ref->command && GET(p->primary, 8, primary)
           && primary == p->pilot_id && (memory->lost == primary || memory->lost == p->partner_id)
           && w_focus(read, actor_ref, w_image, &focus, &current) && focus == memory->system
           && current == memory->choice && GET(actor_ref->actor, 0x2f0, aim) && aim == memory->lost
           && GET(actor_ref->modules, 0x130, shoot)
           && w_owned(w_image, read, shoot, W_SHOOT, actor_ref->actor) && GET(shoot, 0xc80, locked)
           && locked == current && GET(actor_ref->actor, 0xa0, team) && team == p->enemy_team
           && p->choice != actor_ref->actor && GET(p->choice, 0, target) && target.id == current
           && (p->choice == p->primary || p->choice == p->partner
               || (p->choice == p->replacement.actor && p->replacement.handle == current
                   && p->replacement.slot == target.slot && oq_class(read, &p->replacement)
                   && w_keep(&p->replacement, read)))
           && (target.table == w_image + AC6_PLAYER_TYPE || target.table == w_image + ENEMY_TYPE)
           && ((ODLookup)(w_image + 0x97f220))(p->manager, &current) == p->choice
           && GET(p->choice, 0xa0, team) && team == p->choice_team && GET(p->choice, 0x365, retire)
           && !(retire & 64) && GET(p->choice, 0x366, disabled) && !(disabled & 0x27)
           && GET(p->choice, 0x320, modules) && GET(modules, 0, vital)
           && w_owned(w_image, read, vital, VITAL_TYPE, p->choice) && GET(vital, 0x278, life)
           && life > 0 && life <= 10000000 && w_keep(actor_ref, read)
           && ot_record(read, memory, memory->lost);
}

static void ot_apply(ODDock *dock, uintptr_t cmd) {
    uint32_t ticket = atomic_load_explicit(&dock->planner, memory_order_acquire);
    if (!ticket || !od_try(dock))
        return;
    OTPlan p = dock->transfer;
    od_drop(dock);
    if (p.ticket != ticket || p.ref.command != cmd || atomic_load(&dock->actor) != p.ref.actor
        || atomic_load(&dock->com) != cmd || atomic_load(&dock->remote) != p.remote)
        return;
    bool usable = ot_validate(od.read, &p);
    if (!atomic_compare_exchange_strong(&dock->planner, &ticket, 0))
        return;
    unsigned result = OT_SKIP;
    uint_fast64_t expected = (uint64_t)ticket << 8;
    if (atomic_load_explicit(&dock->completion, memory_order_acquire) == expected && usable
        && p.revision == atomic_load(&w_revision) && atomic_load(&w_live_lease)
        && w_clock() < p.expiry)
        result = ot_refresh(od.read, &p.memory);
    uint_fast64_t completed = expected | (result + 1u);
    atomic_compare_exchange_strong(&dock->completion, &expected, completed);
    atomic_fetch_add(&dock->outcome[result], 1);
}
#endif
