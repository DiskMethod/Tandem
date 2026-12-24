#ifndef TANDEM_WORLD_LIMBS_H
#define TANDEM_WORLD_LIMBS_H

/* The base actor admits up to 46 local part graphs. Four frequent mount lanes travel with the pose;
 * other parts use the sparse path. */
static bool w_receive_limbs(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                            size_t n, uint32_t lag) {
    if (header->count > W_CHANGES || n != header->count * sizeof(WLimb))
        return false;
    WLimb rows[W_CHANGES];
    int map[W_CHANGES];
    memcpy(rows, src, n);
    for (unsigned j = 0; j < header->count; j++) {
        const WLimb *v = rows + j;
        map[j] = w_find(v->key);
        if (map[j] < 0 || !v->lifetime || !v->maximum || v->maximum > 10000000 || !v->back
            || v->back >= header->serial || v->lane < W_MOUNTS || v->lane >= W_LANES
            || !v->action.entries || !v->action.row.rows || !w_row_ok(v->action.row))
            return false;
        for (unsigned k = 0; k < j; k++)
            if (map[k] == map[j] && rows[k].lane == v->lane)
                return false;
    }
    for (unsigned j = 0; j < header->count; j++) {
        const WLimb *v = rows + j;
        const WTrack *track = w_track(map[j]);
        if (header->serial - v->back <= track->resume_floor || v->lifetime <= track->blocked_life
            || v->lifetime < track->bound_to
            || (v->lifetime == track->bound_to
                && v->action.entries <= track->part_received[v->lane])) {
            ws.stale++;
            continue;
        }
        unsigned k = 0;
        while (k < ws.queued_parts
               && (ws.pending[k].index != (unsigned)map[j] || ws.pending[k].limb.lane != v->lane))
            k++;
        if (k < ws.queued_parts) {
            const WPending *p = ws.pending + k;
            if (header->serial <= p->serial || p->limb.lifetime > v->lifetime
                || (p->limb.lifetime == v->lifetime
                    && p->limb.action.entries >= v->action.entries)) {
                ws.stale++;
                continue;
            }
        } else if (k == W_PENDING) {
            ws.lost_parts++;
            continue;
        } else
            ++ws.queued_parts;
        ws.pending[k] =
            (WPending){*v, w_sample_at(campaign->now, lag), header->serial, (unsigned)map[j]};
        ++ws.rx;
    }
    return true;
}

#include "world/controller/animation/auxiliary.h"
#include "world/controller/combat/trigger.h"
#include "world/controller/scheduling/meter.h"

static void w_parts_observe(const Campaign *campaign, unsigned i, const WFrame *frame,
                            WLimbs *batch) {
    WTrack *track = w_track(i);
    unsigned count = 0,
             probe = track->distance < 650. * 650. || track->ref.ac || frame->focus ? 5u : 2u;
    uint64_t seen = 0;
    /* Follow discovered graphs on every sample when possible. Probe a
       rotating, small portion of the remaining counters, not 42 complete
       graph views for every character in the map. */
    for (unsigned step = 0; step < 2; step++) {
        unsigned budget = step ? probe : 4;
        if (!step && !track->animated)
            continue;
        unsigned *cursor = step ? &track->examine : &track->follow;
        for (unsigned offset = 0; offset < W_LANES - W_MOUNTS && budget; offset++) {
            if (batch->header.count >= W_CHANGES || count >= 4)
                return;
            unsigned lane = W_MOUNTS + (*cursor)++ % (W_LANES - W_MOUNTS);
            uint64_t bit = UINT64_C(1) << lane;
            if ((seen & bit) || (!step && !(track->animated & bit)))
                continue;
            seen |= bit;
            --budget;
            if (ox_collect(campaign, track, lane, frame, batch))
                count++;
        }
    }
}

static void w_parts_send(const Campaign *campaign, WLimbs *batch) {
    unsigned ready = 0;
    for (unsigned j = 0; j < batch->header.count; j++) {
        WLimb part = batch->row[j];
        int i = w_find(part.key);
        if (i < 0 || !ct_live(campaign, (unsigned)i, part.lifetime))
            continue;
        const WTrack *track = w_track(i);
        if (track->sampled == campaign->now && track->timeline.sample != campaign->now)
            continue;
        part.back = ct_back(ws.serial + 1, track->timeline.at.frame);
        if (part.back)
            batch->row[ready++] = part;
    }
    batch->header.count = (uint16_t)ready;
    if (!w_send(campaign, W_LIMBS, &batch->header, sizeof(WLimb)))
        return;
    for (unsigned j = 0; j < batch->header.count; j++) {
        const WLimb *v = batch->row + j;
        int i = w_find(v->key);
        if (i >= 0 && w_track(i)->life == v->lifetime) {
            w_track(i)->part_received[v->lane] = v->action.entries;
            ws.wire_parts++;
        }
    }
}

static bool w_issue_part(const Campaign *campaign, WTrack *track, unsigned lane, const WPart *a) {
    if (lane >= W_LANES || !a->entries || a->entries <= track->part_received[lane])
        return true;
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    uintptr_t part = actor_ref->act + 0x2700 + 0x1340 * lane;
    uint32_t now;
    int row = w_resolve(read, part, false, lane, a->row);
    if (row < 0 || !GET(part, 0, now) || !w_keep(actor_ref, read))
        return false;
    bool changed = now != (unsigned)row || track->part_received[lane] != 0;
    if (lane >= W_MOUNTS) {
        uint32_t prior = 0;
        bool expected = changed && GET(part, 0x170, prior) && prior && prior != UINT32_MAX;
        of_mark(campaign, track, lane, a, track->bound_to, expected ? prior + 1 : 0);
    } else {
        if (changed && ol_wait(campaign, track, lane, a))
            return false;
        uint32_t native = 0;
        GET(part, 0x170, native);
        ol_remember(track->trigger + lane, actor_ref, track->bound_to, atomic_load(&w_revision), a,
                    native, changed);
    }
    track->part_received[lane] = a->entries;
    if (changed) {
        w_path.part(actor_ref->act, (unsigned)row, (int32_t)lane);
        ws.actions++;
        if (lane >= W_MOUNTS)
            ws.played_parts++;
    }
    return true;
}

static void w_parts_apply(const Campaign *campaign) {
    unsigned budget = 4;
    for (unsigned checked = 0; ws.queued_parts && checked < ws.queued_parts && budget; checked++) {
        unsigned j = ws.next++ % ws.queued_parts;
        WPending *pending = ws.pending + j;
        const WLimb *v = &pending->limb;
        unsigned i = pending->index;
        WTrack *track = w_track(i);
        WRemote *remote = w_remote(i);
        uint32_t frame = pending->serial - v->back;
        if (!w_recent(campaign->now, pending->received, W_VITAL_MS)
            || track->blocked_life >= v->lifetime || frame <= track->resume_floor
            || track->bound_to > v->lifetime || remote->latest.lifetime > v->lifetime) {
            ++ws.lost_parts;
        } else if (!ct_ready(campaign, i, v->lifetime, frame)) {
            ++ws.timing.parts;
            continue;
        } else if (track->bound_to == v->lifetime && remote->latest.lifetime == v->lifetime
                   && track->last_frame && remote->latest.maximum == v->maximum
                   && (remote->latest.flags & W_ACTIVE)
                   && w_recent(campaign->now, track->authority, W_AUTH_MS)) {
            WLive live;
            --budget;
            if (!w_current(campaign, i, &live) || !w_playing(&live)
                || (uint32_t)live.ap.maximum != v->maximum
                || !w_issue_part(campaign, track, v->lane, &v->action))
                continue;
        } else
            continue;
        ws.pending[j] = ws.pending[--ws.queued_parts];
    }
}
#endif
