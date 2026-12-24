#ifndef TANDEM_STATION_AUXILIARY_H
#define TANDEM_STATION_AUXILIARY_H

/* A part outside the four common weapon ports can be an entire
   encounter's visible attack. The existing world census still discovers
   active part graphs and provides the reliable W_LIMBS format. Give known
   graphs a bounded, independent service on command ticks. Read each entry
   number at most once per observation; resolve a local row only on change.
   Never interpret a remote lane as an animation id. */
/* A graph sighting does not authorize an animation. Only remember a
   consecutive transition; the owner must still have sent it, the replica
   must re-read an incremented native counter, and both must agree on the
   live row. Simultaneous changes are intentionally ambiguous. */
static void of_mark(const Campaign *campaign, WTrack *track, unsigned lane, const WPart *a,
                    unsigned life, unsigned native) {
    OFMark *m = &track->of_mark;
    if (m->when == campaign->now || !native || !life || a->entries <= 1
        || track->part_received[lane] != a->entries - 1) {
        *m = (OFMark){.when = campaign->now};
        return;
    }
    *m = (OFMark){.when = campaign->now,
                  .lane = lane,
                  .stamp = a->row.stamp,
                  .entry = a->entries,
                  .native = native,
                  .life = life};
}

static bool ox_collect(const Campaign *campaign, WTrack *track, unsigned lane, const WFrame *frame,
                       WLimbs *out) {
    if (lane < W_MOUNTS || lane >= W_LANES || out->header.count >= W_CHANGES)
        return false;
    uint64_t bit = UINT64_C(1) << lane;
    if (track->ox_at != campaign->now) {
        track->ox_at = campaign->now;
        track->ox_seen = 0;
    }
    if (track->ox_seen & bit)
        return false;
    track->ox_seen |= bit;
    TandemRead read = campaign->read;
    uintptr_t part = track->ref.act + 0x2700 + 0x1340 * lane;
    uint32_t entries;
    if (!GET(part, 0x170, entries) || !entries || entries == track->part_received[lane])
        return false;
    WPart action;
    float ignored;
    uint8_t pulse;
    int32_t pending;
    if (!w_row(read, part, false, lane, &action.row, &action.entries, &ignored, &pending, &pulse)
        || pending != -1 || action.entries != entries)
        return false;
    track->animated |= bit;
    of_mark(campaign, track, lane, &action, frame->lifetime, entries);
    out->row[out->header.count++] = (WLimb){.key = frame->key,
                                            .lifetime = frame->lifetime,
                                            .maximum = frame->maximum,
                                            .action = action,
                                            .lane = (uint16_t)lane};
    return true;
}

enum { OX_SPAN = W_LANES - W_MOUNTS };

_Static_assert(W_LANES <= 64 && OR_ROWS <= OX_SPAN, "auxiliary service bound");

/* At most 42 additional four-byte counter reads across *the entire
   cohort* per command tick. No hard-coded actor, animation or part. */
static unsigned ox_quota(unsigned count) {
    return count && count <= OR_ROWS ? OX_SPAN / count : 0;
}

static unsigned ox_follow(const Campaign *campaign, unsigned i, unsigned allowance,
                          const WFrame *frame, WLimbs *out) {
    WTrack *track = w_track(i);
    if (!track->animated || !allowance || !track->life || track->inert || track->terminal
        || track->ref.ac || !track->ref.act || frame->lifetime != track->life
        || frame->key != w_slots[i] || !frame->health || !frame->maximum
        || !(frame->flags & W_ACTIVE)
        || (frame->flags & (W_HIDDEN | W_SETTLING | W_DEFEAT | W_DRAINED)))
        return 0;
    uint64_t seen = track->ox_at == campaign->now ? track->ox_seen : 0;
    uint64_t watch = track->animated & ~seen;
    unsigned cost = 0;
    for (unsigned n = 0; n < OX_SPAN && watch && cost < allowance && out->header.count < W_CHANGES;
         n++) {
        unsigned lane = W_MOUNTS + track->ox_cursor++ % OX_SPAN;
        uint64_t bit = UINT64_C(1) << lane;
        if (!(watch & bit))
            continue;
        watch &= ~bit;
        cost++;
        ox_collect(campaign, track, lane, frame, out);
    }
    return cost;
}
#endif
