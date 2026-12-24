#ifndef TANDEM_STATION_ORIGIN_H
#define TANDEM_STATION_ORIGIN_H

/* A physical launch and its actuator decision are separate facts.
   An enemy's guest graph can be on local entry 13 for owner entry 12.
   Record each issued mapping. A new request may be outstanding while
   we observe the final launch of the preceding native state. No network
   value is used as a local address or a command to create a shot. */
typedef struct {
    uint32_t life, entry, local, revision;
    WRow row;
} OLOrder;

typedef struct {
    uint64_t handle;
    uintptr_t act;
    OLOrder previous, current;
} OLTrail;

static inline void ol_remember(OLTrail *trail, const WRef *actor_ref, uint32_t life,
                               unsigned revision, const WPart *order, uint32_t local,
                               bool changing) {
    if (actor_ref->handle != trail->handle || actor_ref->act != trail->act
        || life != trail->current.life || revision != trail->current.revision)
        *trail = (OLTrail){.handle = actor_ref->handle, .act = actor_ref->act};
    if (!life || !actor_ref->act || !actor_ref->handle || !local || local == UINT32_MAX
        || !order->entries || order->entries <= trail->current.entry || !order->row.stamp) {
        *trail = (OLTrail){0};
        return;
    }
    trail->previous = trail->current;
    trail->current = (OLOrder){.life = life,
                               .entry = order->entries,
                               .local = local + (unsigned)changing,
                               .revision = revision,
                               .row = order->row};
}

static inline bool ol_equal(const OLOrder *m, uint32_t life, unsigned revision, const WPart *part) {
    return m->life == life && m->revision == revision && m->entry && m->local == part->entries
           && !memcmp(&m->row, &part->row, sizeof(WRow));
}

static inline uint32_t ol_confirm(const OLTrail *trail, const WRef *actor_ref, uint32_t life,
                                  unsigned revision, const WPart *part) {
    if (!life || !part->row.stamp || !part->entries || trail->handle != actor_ref->handle
        || trail->act != actor_ref->act)
        return 0;
    bool first = ol_equal(&trail->previous, life, revision, part);
    bool last = ol_equal(&trail->current, life, revision, part);
    if (first == last)
        return 0; /* ambiguous or unobserved */
    return (last ? trail->current : trail->previous).entry;
}

/* A transfer is not one-to-one with a native engine update.
   Measure the owner's observed range for a verified action, separately
   from when the local graph was actually observed playing it. */
typedef struct {
    uint64_t role[4];
    uint32_t life[4];
} OLTarget;

typedef struct {
    OLTarget target;
    uint64_t order, first, last, offered, began, held, tenure;
    uint32_t body, life, epoch, span;
    bool fired;
} OLBeat;

static inline bool ol_interval(const OLBeat *b, uint64_t now, unsigned millis) {
    if (!b->fired || !b->began || now <= b->began || !b->offered || b->began < b->offered
        || b->began - b->offered > millis + 3 || !b->first || b->last <= b->first || millis < 4
        || millis > 40 || now - b->began > 2500 || b->last - b->first > 2500)
        return false;
    uint64_t local = now - b->began, owner = b->last - b->first;
    if (local < 2 * millis || local >= owner)
        return false;
    uint64_t shortfall = owner - local;
    return 2 * shortfall > millis && shortfall <= millis + 4;
}
#endif
