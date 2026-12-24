#ifndef TANDEM_STATION_TRIGGER_H
#define TANDEM_STATION_TRIGGER_H

/* The counter belongs to this game. Read again after measuring the row.
   No forecast, native registry handles or cross-process serials here. */
static inline bool ol_current(TandemRead read, const WRef *actor_ref, unsigned lane, WPart *part) {
    if (lane >= W_MOUNTS || !actor_ref->act)
        return false;
    uintptr_t unit = actor_ref->act + 0x2700 + lane * 0x1340;
    uint32_t count;
    int32_t pending;
    float value;
    uint8_t pulse;
    return GET(unit, 0x170, count) && count && count != UINT32_MAX
           && w_row(read, unit, false, lane, &part->row, &part->entries, &value, &pending, &pulse)
           && pending == -1 && part->entries == count && part->row.stamp && w_keep(actor_ref, read);
}

static inline uint64_t ol_trigger(TandemRead read, const WTrack *track, unsigned lane, bool owner) {
    WPart part;
    if (!ol_current(read, &track->ref, lane, &part))
        return 0;
    uint32_t entry = owner ? part.entries
                           : ol_confirm(track->trigger + lane, &track->ref, track->bound_to,
                                        atomic_load(&w_revision), &part);
    return entry ? ((uint64_t)entry << 32) | part.row.stamp : 0;
}

/* At the observation just after the final round, the serial
   thread may already have queued the next arm entry. It did not
   produce this shot. Confirm both sides of an adjacent, local transition
   before labeling that release with the prior order. Never let this
   relaxed observation authorize gameplay, a continuation or a delay. */
static inline uint64_t ol_born_in(TandemRead read, const WTrack *track, unsigned lane) {
    if (lane >= W_MOUNTS || !track->bound_to)
        return 0;
    const WRef *actor_ref = &track->ref;
    const OLTrail *trail = track->trigger + lane;
    const OLOrder *old = &trail->previous, *next = &trail->current;
    WPart part;
    WGraph graph;
    uint32_t size, before, after, authored;
    unsigned rev = atomic_load(&w_revision);
    int32_t pending, again;
    float value;
    uint8_t pulse;
    uintptr_t p = actor_ref->act + 0x2700 + lane * 0x1340;
    if (!actor_ref->act || !next->entry || !old->entry || next->entry != old->entry + 1u
        || next->local != old->local + 1u || next->entry != track->part_received[lane]
        || next->revision != rev || next->life != track->bound_to || !GET(p, 0x170, before)
        || before != old->local
        || !w_row(read, p, false, lane, &part.row, &part.entries, &value, &pending, &pulse)
        || part.entries != before || pending < 0 || !w_graph(read, p, false, &graph, &size)
        || (unsigned)pending >= size || next->row.rows != size
        || !GET(graph.base, 96 + 160 * (unsigned)pending, authored)
        || next->row.state != (uint16_t)authored
        || next->row.stamp != w_stamp(size, (unsigned)pending, authored) || !GET(p, 0x170, after)
        || after != before || !GET(p, 4, again) || again != pending || !w_keep(actor_ref, read)
        || ol_confirm(trail, actor_ref, track->bound_to, rev, &part) != old->entry
        || rev != atomic_load(&w_revision))
        return 0;
    return ((uint64_t)old->entry << 32) | old->row.stamp;
}
#endif
