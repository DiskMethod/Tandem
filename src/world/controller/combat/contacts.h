#ifndef TANDEM_STATION_CONTACTS_H
#define TANDEM_STATION_CONTACTS_H

/* Observe the native collision callback; never synthesize one. The reporting
   side sees only scalars. A change across a nested call isn't an independent
   second AP award. Unclassified sink paths pass through without inference. */
typedef struct {
    uint64_t at, origin;
    unsigned i, role, dispatch, revision, family;
    int before, after, barrier, remaining, cost;
} OCHit;

static struct {
    atomic_bool busy;
    atomic_uint loss;
    atomic_uintptr_t pilot[2];
    OCHit hit[40];
    unsigned count;
} oc;

static inline int oc_gauge(const WContact *contact) {
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    uintptr_t barrier;
    float max, value;
    if (!GET(actor_ref->modules, 0x148, barrier)
        || !w_owned(w_image, read, barrier, W_BARRIER, actor_ref->actor) || !GET(barrier, 0x60, max)
        || !GET(barrier, 0x84, value) || !(max > .0001f && max <= 1.e7f)
        || !(value >= -.000101f && value <= max))
        return -1;
    return (int)lround(10000. * value / max);
}

static inline OCHit oc_begin(const WContact *contact, uintptr_t source, enum WDispatch d) {
    bool local_native = d == W_ORIGINAL && contact->pilot_contact && contact->ref.actor;
    if (!source
        || (!local_native && d != W_HOST_HIT && d != W_WATCH && d != W_GUARDED && d != W_OBSERVE))
        return (OCHit){0};
    unsigned role = source == atomic_load(&oc.pilot[0])   ? 1
                    : source == atomic_load(&oc.pilot[1]) ? 2
                                                          : 0;
    const WRef *actor_ref = &contact->ref;
    if (!role || !contact->read || !actor_ref->actor
        || actor_ref->actor == atomic_load(&oc.pilot[0])
        || actor_ref->actor == atomic_load(&oc.pilot[1]) || actor_ref->map >= W_MAPS
        || actor_ref->index >= w_maps[actor_ref->map].count
        || contact->revision != atomic_load(&w_revision))
        return (OCHit){0};
    return (OCHit){.at = w_clock(),
                   .i = w_maps[actor_ref->map].first + actor_ref->index,
                   .revision = contact->revision,
                   .origin = role == 2 ? oc_label(contact, source, d) : 0,
                   .family = !!actor_ref->ac,
                   .role = role,
                   .dispatch = (unsigned)d,
                   .before = contact->before.ap.current,
                   .after = -1,
                   .barrier = oc_gauge(contact),
                   .remaining = -1,
                   .cost = -1};
}

static inline void oc_end(const WContact *contact, OCHit item) {
    if (!item.role || item.revision != atomic_load(&w_revision))
        return;
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    uintptr_t m;
    uint64_t handle;
    Vital life;
    if (GET(actor_ref->slot, 0, m) && m == actor_ref->actor && GET(actor_ref->actor, 8, handle)
        && handle == actor_ref->handle && GET(actor_ref->actor, 0x320, m) && m == actor_ref->modules
        && GET(m, 0, m) && m == actor_ref->data
        && w_owned(w_image, read, m, VITAL_TYPE, actor_ref->actor)
        && GET(actor_ref->modules, 0xa0, m) && m == actor_ref->damage && GET(m, 8, m)
        && m == actor_ref->actor && GET(actor_ref->data, 0x278, life)
        && life.maximum == contact->before.ap.maximum && life.base == contact->before.ap.base
        && life.current >= 0 && life.current <= life.maximum && GET(actor_ref->actor, 8, handle)
        && handle == actor_ref->handle) {
        item.after = life.current;
        item.remaining = oc_gauge(contact);
        /* Host contact with no AP delta still deserves a real world
           observation. This hint cannot set the gauge or award damage. */
        if ((item.dispatch == W_HOST_HIT || item.dispatch == W_WATCH) && item.barrier > 0
            && item.remaining >= 0 && item.remaining < item.barrier && item.i < W_MAX
            && item.revision == atomic_load(&w_revision))
            atomic_store(&charge_changed[item.i], handle);
        GET(contact->hit, 0x248, item.cost);
    }
    if (atomic_exchange_explicit(&oc.busy, true, memory_order_acquire)) {
        atomic_fetch_add(&oc.loss, 1);
        return;
    }
    if (oc.count < W_COUNT(oc.hit))
        oc.hit[oc.count++] = item;
    else
        atomic_fetch_add(&oc.loss, 1);
    atomic_store_explicit(&oc.busy, false, memory_order_release);
}

static void oc_drain(const Campaign *campaign, bool running) {
    atomic_store(&oc.pilot[0],
                 running ? (campaign->host ? campaign->self->actor : campaign->guest->actor) : 0);
    atomic_store(&oc.pilot[1],
                 running ? (campaign->host ? campaign->guest->actor : campaign->self->actor) : 0);
    if (atomic_exchange_explicit(&oc.busy, true, memory_order_acquire))
        return;
    unsigned count = oc.count;
    OCHit copy[W_COUNT(oc.hit)];
    memcpy(copy, oc.hit, sizeof(*copy) * count);
    oc.count = 0;
    atomic_store_explicit(&oc.busy, false, memory_order_release);
    unsigned lost = atomic_exchange(&oc.loss, 0);
    if (!campaign->report || !running)
        return;
    if (lost)
        campaign->report("og.lost", lost, 0, 0);
    for (unsigned j = 0; j < count; j++) {
        OCHit *v = copy + j;
        if (v->revision != atomic_load(&w_revision))
            continue;
        unsigned key = v->i + (v->role << 16) + (v->dispatch << 20);
        uint64_t at = w_clock();
        if (v->dispatch == W_ORIGINAL) {
            campaign->report("oc.local-ap", v->i, v->before, v->after);
            continue;
        }
        campaign->report("og.sink", key, v->cost, at >= v->at ? (int64_t)(at - v->at) : -1);
        campaign->report("og.health", key, v->before, v->after);
        if (v->origin) {
            unsigned subject = key | (v->family << 24);
            campaign->report("oc.touch", v->origin, subject,
                             v->after < 0 ? INT32_MIN : v->before - v->after);
            if (v->barrier >= 0 && v->remaining >= 0)
                campaign->report("oc.shield", v->origin, subject, v->barrier - v->remaining);
        }
        if (v->barrier >= 0 || v->remaining >= 0)
            campaign->report("og.guard-hp", key, v->barrier, v->remaining);
    }
}
#endif
