#ifndef TANDEM_STATION_RETURN_H
#define TANDEM_STATION_RETURN_H

/* A budget release revokes execution immediately. AC6 reselects
   the ordinary command on its own schedule. Until then the exact same
   observed actor may still need to be *recognized* by world, impact and
   launch readers. A receipt cannot be used to find a worker, extend any
   lease, nominate an actor, or apply a command. */
static void ov_selected(ODDock *dock, const ODLease *lease) {
    const WRef *actor_ref = &lease->ref;
    TandemRead read = od.read;
    uintptr_t selected;
    if (!actor_ref->actor || !actor_ref->command || actor_ref->index >= OR_SEATS
        || dock != od.slot + actor_ref->index || !lease->remote
        || lease->remote == actor_ref->command || !lease->serial || !lease->expires
        || !GET(actor_ref->control, 0x58, selected) || selected != lease->remote)
        return;
    OVView *v = &dock->view;
    if (atomic_exchange_explicit(&v->busy, true, memory_order_acquire))
        return;
    if (atomic_load(&od.ready) && od_number(dock) == lease->serial
        && atomic_load(&dock->actor) == actor_ref->actor && atomic_load(&dock->remote) == selected
        && lease->revision == atomic_load(&w_revision)) {
        v->ref = *actor_ref;
        v->revision = lease->revision;
        v->expires = lease->expires;
        v->key = lease->key;
        atomic_store_explicit(&v->motor, selected, memory_order_release);
    }
    atomic_store_explicit(&v->busy, false, memory_order_release);
}

/* Called after the ordinary local slot, actor, control owner, actor class
   and handle reads. The remainder of w_bind_visibility still rechecks
   both commands, their actor and key, and the complete typed component
   chain. A missing receipt fails closed for NET; COM needs none. */
bool od_claimed(const WRef *actor_ref, uintptr_t *original, uint64_t *owner) {
    if (!actor_ref || !actor_ref->command || actor_ref->index >= OR_SEATS
        || !atomic_load(&od.ready))
        return false;
    ODDock *dock = od.slot + actor_ref->index;
    OVView *v = &dock->view;
    if (!atomic_load_explicit(&v->motor, memory_order_acquire))
        return false;
    if (atomic_exchange_explicit(&v->busy, true, memory_order_acquire))
        return false;
    uintptr_t net = atomic_load_explicit(&v->motor, memory_order_acquire);
    const WRef *x = &v->ref;
    bool same = net && x->actor == actor_ref->actor && x->handle == actor_ref->handle
                && x->slot == actor_ref->slot && x->map == actor_ref->map && x->ac == actor_ref->ac
                && x->control == actor_ref->control && x->policy == actor_ref->policy
                && x->modules == actor_ref->modules;
    /* This is a receipt for the identity of the ACTUALLY SELECTED
       executor, not permission to tick it. During a pause AC6 can
       keep this exact executor selected for minutes. The command
       page still expires in real time; od_load enforces that even
       when this read-only observation succeeds. A different executor,
       actor or authority revision ends recognition immediately. */
    bool valid = same && actor_ref->command == net && atomic_load(&w_revision) == v->revision
                 && atomic_load(&od.ready);
    if (valid) {
        *original = x->command;
        *owner = v->key;
        if (!od_number(dock) || w_clock() >= v->expires)
            atomic_fetch_add(&v->handoffs, 1);
    } else if ((actor_ref->slot == x->slot && actor_ref->map == x->map)
               || atomic_load(&w_revision) != v->revision || !atomic_load(&od.ready))
        atomic_store_explicit(&v->motor, 0, memory_order_release);
    atomic_store_explicit(&v->busy, false, memory_order_release);
    return valid;
}
#endif
