#ifndef TANDEM_STATION_EXECUTION_H
#define TANDEM_STATION_EXECUTION_H
/* The state queue is consumed inline by the controller. Match only the validated local fields. None
 * authorizes a launch, AP change or action replay. */
typedef void (*ODMode)(uintptr_t, uint8_t);

static inline void od_execute(const ODLease *lease, ODDock *dock) {
    TandemRead read = od.read;
    const ODOutput *s = &lease->output;
    const WRef *actor_ref = &lease->ref;
    uintptr_t shoot = 0, logic = 0, sync = 0, owner = 0;
    if (!GET(actor_ref->modules, 0x30, sync) || !valid(sync) || !GET(sync, 8, owner)
        || owner != actor_ref->actor || !GET(actor_ref->modules, 0x130, shoot) || shoot != s->shoot
        || !w_owned(w_image, read, shoot, W_SHOOT, actor_ref->actor)
        || !GET(actor_ref->modules, 8, logic) || logic != actor_ref->logic
        || !w_owned(w_image, read, logic, W_LOGIC, actor_ref->actor) || !w_keep(actor_ref, read)) {
        atomic_fetch_add(&dock->unbound, 1);
        return;
    }
    uintptr_t a = actor_ref->actor;
    if (s->flags & OD_DIRECTION) {
        memcpy((void *)(lease->remote + 0x3d0), s->point[3], 16);
        *(uint8_t *)(lease->remote + 0x3c0) = 2; /* resolved point, not a foreign object ID */
    } else
        *(uint8_t *)(lease->remote + 0x3c0) = 0;
    if (s->flags & OD_LOOK) {
        memcpy((void *)(a + 0x1e0), s->point[1], 16);
        *(uint8_t *)(a + 0x1f0) = 1;
    } else if (s->flags & OD_LOOK_CLEAR)
        *(uint8_t *)(a + 0x1f0) = 0;
    if (!(s->flags & OD_MODE_UNKNOWN))
        ((ODMode)(w_image + 0x7456e0))(a, (s->flags & OD_OVERRIDE) != 0);
    if (s->flags & OD_CAST)
        memcpy((void *)(a + 0x1c0), s->point[0], 16);
    if (s->flags & OD_LOCK) {
        /* Independent retained and shooter identities. An unresolved
           identity is a clear, never a guess based on the local pilot. */
        *(uint64_t *)(a + 0x2f0) = s->lock[0].actor ? s->lock[0].handle : UINT64_MAX;
        memcpy((void *)(a + 0x2e0), s->offset, 16);
        *(uint64_t *)(shoot + 0xc80) = s->lock[1].actor ? s->lock[1].handle : UINT64_MAX;
        atomic_fetch_add(&dock->targets, 1);
    }
    if (s->flags & OD_PREDICT) {
        memcpy((void *)(logic + 0x430), s->point[2], 16);
        *(uint32_t *)(logic + 0x10) |= 64u;
    } else if (s->flags & OD_PREDICT_CLEAR)
        *(uint32_t *)(logic + 0x10) &= ~64u;
    if (s->unresolved)
        atomic_fetch_add(&dock->stale_aim, 1);
}
#endif
