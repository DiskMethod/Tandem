#ifndef TANDEM_STATION_MOUNTS_H
#define TANDEM_STATION_MOUNTS_H

/* A mounted weapon has a real action graph distinct from the body.
   The existing WPart stream already identifies a row and entry number.
   Guard only the part whose graph the receiver independently resolved.
   No forced ordinals, triggers, ammo, aim or fire calls are made here. */
typedef struct {
    uintptr_t object;
    uint32_t entries;
    int32_t before, pending;
    unsigned lane, script;
    uint64_t tenure;
    bool armed, scoped;
    int32_t prior;
} OGPort;

/* Full world frames establish existence and body eligibility.
   A drive may carry a *newer complete* action for a previously accepted
   port of this exact incarnation. It cannot infer a release or override
   a pending local request. Both paths still use w_issue_part; there is
   just one monotonically increasing receipt per port. */
enum { OB_ADVANCE = 1 };

enum { OB_QUANTUM = 1 };

static bool ob_live(uint64_t now, const WTrack *track, const WRemote *remote, unsigned j) {
    const WFrame *frame = &remote->latest;
    return j < W_MOUNTS && track->bound_to && frame->lifetime == track->bound_to && remote->frame
           && frame->key && track->body_received && track->body_received == frame->body_epoch
           && !track->terminal && !track->inert && (frame->flags & W_ACTIVE)
           && !(frame->flags & (W_ACS_HELD | W_HIDDEN | W_SETTLING | W_DEFEAT | W_DRAINED))
           && frame->arms[j].entries && frame->arms[j].row.stamp && track->part_received[j]
           && w_recent(now, w_motion_at(remote), OD_LAG);
}

static const WPart *ob_next(uint64_t now, const WTrack *track, const WRemote *remote,
                            const ODInbox *inbox, unsigned j) {
    if (!inbox || inbox->sequence <= remote->frame || !ob_live(now, track, remote, j))
        return NULL;
    const WFrame *frame = &remote->latest;
    const ODDrive *drive = &inbox->data;
    const WPart *v = drive->arms + j, *past = frame->arms + j;
    uint64_t sample = w_sample_at(inbox->seen, inbox->lag);
    if (drive->key != frame->key || drive->life != frame->lifetime
        || drive->body != frame->body_epoch || drive->pose.placement != frame->placement
        || !w_recent(now, sample, 79) || sample <= track->bound || !v->entries
        || v->entries < past->entries || v->entries < track->part_received[j] || !w_row_ok(v->row)
        || v->row.rows != past->row.rows
        || (v->entries == past->entries && memcmp(&v->row, &past->row, sizeof(v->row))))
        return NULL;
    return v;
}

/* A body transition is not a weapon release. A newer drive may
   keep an ALREADY accepted exact same mount running across such a
   transition. This path is not used by ob_next or w_issue_part and
   never admits a new request. Require positive evidence from both
   streams as well as the local physical row, not a packet-age grace. */
enum { OB_BRIDGE = 1 };

/* A separately confirmed body can now arrive one turn before its full
   world frame. Keep the SAME already-running weapon through that turn,
   without using this permission to initiate or repeat another release. */
static bool ob_joined(uint64_t now, const WTrack *track, const WRemote *remote,
                      const ODInbox *inbox, unsigned j) {
    if (!inbox || j >= W_MOUNTS || !track->body_received || !track->part_received[j] || track->inert
        || track->terminal || !track->bound_to || !remote->frame || track->reaction.held
        || track->reaction.waiting || inbox->sequence <= remote->frame
        || !w_recent(now, w_motion_at(remote), OD_LAG))
        return false;
    const WFrame *frame = &remote->latest;
    const ODDrive *drive = &inbox->data;
    return frame->body_epoch && frame->body_epoch + 1u == track->body_received
           && drive->body == track->body_received && drive->order.row.rows
           && drive->life == track->bound_to && frame->lifetime == track->bound_to
           && drive->key == frame->key && drive->pose.placement == frame->placement
           && (frame->flags & W_ACTIVE)
           && !(frame->flags & (W_ACS_HELD | W_HIDDEN | W_SETTLING | W_DRAINED | W_DEFEAT))
           && frame->arms[j].entries == track->part_received[j]
           && !memcmp(frame->arms + j, drive->arms + j, sizeof(WPart));
}

static uint64_t ob_bridge(uint64_t now, const WTrack *track, const WRemote *remote,
                          const ODInbox *inbox, unsigned j) {
    if (!inbox || inbox->sequence <= remote->frame
        || (!ob_live(now, track, remote, j) && !ob_joined(now, track, remote, inbox, j)))
        return 0;
    const WFrame *frame = &remote->latest;
    const ODDrive *drive = &inbox->data;
    const WPart *current = frame->arms + j;
    uint64_t sample = w_sample_at(inbox->seen, inbox->lag);
    return drive->body > frame->body_epoch && drive->body - frame->body_epoch <= 4
                   && drive->key == frame->key && drive->life == frame->lifetime
                   && drive->pose.placement == frame->placement
                   && current->entries == track->part_received[j]
                   && !memcmp(current, &drive->arms[j], sizeof(WPart)) && w_recent(now, sample, 79)
                   && sample > track->bound
               ? sample
               : 0;
}

static uint64_t ob_current(uint64_t now, const WTrack *track, const WRemote *remote,
                           const ODInbox *inbox, unsigned j) {
    if (!ob_live(now, track, remote, j))
        return OB_BRIDGE ? ob_bridge(now, track, remote, inbox, j) : 0;
    const WPart *active = remote->latest.arms + j;
    uint64_t observed = w_motion_at(remote);
    if (inbox && inbox->sequence > remote->frame) {
        active = ob_next(now, track, remote, inbox, j);
        if (!active)
            return OB_BRIDGE ? ob_bridge(now, track, remote, inbox, j) : 0;
        if (!OB_ADVANCE && active->entries != remote->latest.arms[j].entries)
            return 0;
        observed = w_sample_at(inbox->seen, inbox->lag);
    }
    return active->entries == track->part_received[j] && w_recent(now, observed, 79) ? observed : 0;
}

static bool ob_bound(const ODDock *dock, const WRef *actor_ref) {
    return atomic_load(&dock->engaged) && od_number(dock)
           && atomic_load(&dock->actor) == actor_ref->actor
           && atomic_load(&dock->com) == actor_ref->command;
}

/* If both lanes arrive on this tick, never queue an already superseded
   action just before processing the newer one. Check the previous live
   assignment, not a pose or a remote offer by itself. */
static bool ob_superseded(const Campaign *campaign, unsigned i, const WFrame *frame, unsigned j) {
    if (!OB_ADVANCE || frame != &w_remote(i)->latest || j >= W_MOUNTS || !frame->arms[j].entries
        || frame->arms[j].entries <= w_track(i)->part_received[j])
        return false;
    int n = or_seat(od.map, i);
    if (n < 0 || od.mission != campaign->mission || !atomic_load(&od.ready))
        return false;
    WTrack *track = w_track(i);
    const WPart *v = ob_next(campaign->now, track, w_remote(i), od.inbox + n, j);
    if (!v || v->entries <= frame->arms[j].entries)
        return false;
    ODDock *dock = od.slot + n;
    ODLease lease;
    uintptr_t current;
    return ob_bound(dock, &track->ref) && od_load(dock, &lease)
           && lease.ref.handle == track->ref.handle && lease.ref.actor == track->ref.actor
           && lease.index == i && od_seat(&lease, &current) && current == lease.remote;
}

static inline void og_lanes(const Campaign *campaign, const WTrack *track, const WFrame *frame,
                            const ODInbox *inbox, ODLease *lease) {
    TandemRead read = campaign->read;
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        const WRemote *reference = w_remote(lease->index);
        const WPart *newer = OB_ADVANCE ? ob_next(campaign->now, track, reference, inbox, j) : NULL;
        const WPart *wanted = newer ? newer : &frame->arms[j];
        if (!wanted->entries || wanted->entries != track->part_received[j])
            continue;
        uintptr_t part = lease->ref.act + 0x2700 + j * 0x1340;
        WGraph g;
        uint32_t count;
        int32_t pending, ordinal;
        if (!w_graph(read, part, false, &g, &count) || count != wanted->row.rows
            || !GET(part, 0, ordinal) || !GET(part, 4, pending) || ordinal < 0
            || (unsigned)ordinal >= count || pending < -1 || pending >= (int32_t)count)
            continue;
        lease->lanes[j].entries = wanted->entries;
        lease->lanes[j].graph = g;
        lease->lanes[j].count = count;
        lease->lanes[j].owner = wanted->row;
        uint64_t observed = ob_current(campaign->now, track, reference, inbox, j);
        if (frame == &reference->latest && observed) {
            /* Use the actual capture deadline in the high resolution
               campaign clock. Converting the remaining interval to the
               separate combat timer can lose a frame at the boundary. */
            OGLane *order = lease->lanes + j;
            order->valid_before = observed + 80;
            const OLTrail *trail = track->trigger + j;
            const OLOrder *last = &trail->current;
            if (OB_QUANTUM && trail->handle == track->ref.handle && trail->act == track->ref.act
                && last->life == track->bound_to && last->entry == wanted->entries && last->local
                && last->revision == lease->revision
                && !memcmp(&last->row, &wanted->row, sizeof(WRow))) {
                order->accepted_at = campaign->now;
                order->native_entry = last->local;
            }
        }
    }
}

/* A higher-priority search can still run before the ordinary one. Check both before relying on a
 * mount's state. */
enum { OB_ENABLED = 1 };

/* Do not confuse admission to the next engine tick with the start
   time of that tick. The source still has the same strict 80 ms gate.
   A just-admitted, already-running native instance can finish ONE
   pending dispatch. Never initiate, restart, bump or renew an order
   here. No grace for an unconfirmed entry, a prior claim or a stall. */
static bool ob_turn(OGPortCounter *meter, const OGLane *v, const OGPort *p, uintptr_t actor,
                    TandemRead read, uint64_t now) {
    if (!v->valid_before || now + 80 < v->valid_before)
        return false;
    bool late = now >= v->valid_before;
    uint_fast64_t seen = atomic_load(&meter->served);
    if (!v->accepted_at || !v->native_entry || !OB_QUANTUM)
        return !late;
    if (v->accepted_at > now || v->accepted_at >= v->valid_before
        || v->accepted_at + 80 < v->valid_before)
        return false;
    if (late) {
        atomic_fetch_add(&meter->late, 1);
        float dt;
        int32_t period;
        if (p->entries != v->native_entry || seen >= v->accepted_at || !GET(actor, 0x180, dt)
            || !(dt >= .004f && dt <= .040f) || !GET(actor, 0x188, period) || period > 1
            || period < -2 || now - v->accepted_at > (uint64_t)ceilf(dt * 1000.f) + 2) {
            atomic_fetch_add(&meter->miss, 1);
            return false;
        }
    }
    if (seen < v->accepted_at
        && !atomic_compare_exchange_strong(&meter->served, &seen, v->accepted_at))
        return !late;
    if (late)
        atomic_fetch_add(&meter->extended, 1);
    return true;
}

static bool ob_continues(const ODLease *lease, unsigned j, const OGPort *p, TandemRead read) {
    const OGLane *v = lease->lanes + j;
    uint32_t authored, entries;
    int32_t state[2];
    uint8_t script;
    if (!v->valid_before || w_clock() >= lease->expires || !lease->serial || !v->entries
        || p->pending != -1 || p->script != 6 || p->before < 0 || (unsigned)p->before >= v->count
        || v->owner.rows != v->count
        || !GET(v->graph.base, 96u + 160u * (unsigned)p->before, authored)
        || (uint16_t)authored != v->owner.state
        || w_stamp(v->count, (unsigned)p->before, authored) != v->owner.stamp
        || !GET(p->object, 0, state) || state[0] != p->before || state[1] != -1
        || !GET(p->object, 0x1bc, script) || script != 6 || !GET(p->object, 0x170, entries)
        || entries != p->entries)
        return false;
    return true;
}

static inline bool og_port(ODDock *dock, const ODLease *lease, unsigned j, OGPort *out) {
    TandemRead read = od.read;
    const OGLane *v = lease->lanes + j;
    if (!v->entries)
        return false;
    uintptr_t part = lease->ref.act + 0x2700 + j * 0x1340;
    WGraph g;
    uint32_t count;
    uint8_t lane, prior, control[2];
    if (!w_graph(read, part, false, &g, &count) || g.base != v->graph.base
        || g.head != v->graph.head || count != v->count || !GET(part, 0x88, lane) || lane != j
        || !GET(part, 0x1bc, prior) || !GET(part, 0x2d0, control) || control[0] || control[1]
        || !GET(part, 0x170, out->entries) || !out->entries || !GET(part, 0, out->before)
        || out->before < 0 || (unsigned)out->before >= count || !GET(part, 4, out->pending)
        || out->pending < -1 || out->pending >= (int32_t)count)
        return false;
    out->lane = j;
    out->object = part;
    out->script = prior;
    /* +1bc has a separate explicit graph request. Allow AC6 to run that
       as normal. Suppress just its ordinary condition search (+2d1). */
    if (prior == 6) {
        OGPortCounter *meter = dock->port + j;
        int32_t empty = 0;
        bool preserve = OB_ENABLED && oj_allowed(&meter->unsafe, lease->tenure)
                        && ob_continues(lease, j, out, read) && GET(part, 0x2cc, empty)
                        && (empty == -1 || empty == 0) && od_number(dock) == lease->serial
                        && atomic_load(&dock->engaged) == lease->serial
                        && ob_turn(meter, v, out, lease->ref.actor, read, steer_clock());
        *(volatile uint8_t *)(part + 0x2d1) = 1;
        out->armed = true;
        if (preserve) {
            out->prior = empty;
            out->tenure = lease->tenure;
            *(volatile int32_t *)(part + 0x2cc) = -1;
            *(volatile uint8_t *)(part + 0x2d0) = 1;
            out->scoped = true;
            atomic_fetch_add(&meter->kept, 1);
        } else if (OB_ENABLED && out->pending == -1)
            atomic_fetch_add(&meter->masked, 1);
    }
    return true;
}

static inline void og_port_close(ODDock *dock, const OGPort *p) {
    TandemRead read = od.read;
    uintptr_t part = p->object;
    if (!part)
        return;
    OGPortCounter *count = dock->port + p->lane;
    if (p->scoped) {
        if (*(volatile uint8_t *)(part + 0x2d0) == 1 && *(volatile int32_t *)(part + 0x2cc) == -1) {
            *(volatile uint8_t *)(part + 0x2d0) = 0;
            *(volatile int32_t *)(part + 0x2cc) = p->prior;
            atomic_fetch_add(&count->returned, 1);
        } else {
            /* Another writer owns the new state. Never replay our saved values over it. */
            oj_stop(&count->unsafe, p->tenure);
            atomic_fetch_add(&count->conflict, 1);
        }
    }
    if (p->armed && *(volatile uint8_t *)(part + 0x2d1) == 1)
        *(volatile uint8_t *)(part + 0x2d1) = 0;
    if (p->armed)
        atomic_fetch_add(&count->armed, 1);
    else
        atomic_fetch_add(&count->other, 1);
    int32_t state;
    uint32_t entries;
    if (!GET(part, 0, state) || !GET(part, 0x170, entries) || entries < p->entries
        || (entries == p->entries && state != p->before)) {
        atomic_fetch_add(&count->invalid, 1);
        return;
    }
    if (entries > p->entries) {
        unsigned delta = entries - p->entries;
        if (p->pending == state)
            atomic_fetch_add(&count->confirmed, 1);
        else
            atomic_fetch_add(&count->unsolicited, 1);
        if (delta > 1)
            atomic_fetch_add(&count->extra, delta - 1);
    } else if (p->pending >= 0)
        atomic_fetch_add(&count->held, 1);
}

static void og_ports(const Campaign *campaign, unsigned i, ODDock *dock) {
    if (!campaign->report)
        return;
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        OGPortCounter *p = &dock->port[j];
        unsigned armed = atomic_exchange(&p->armed, 0), other = atomic_exchange(&p->other, 0);
        unsigned done = atomic_exchange(&p->confirmed, 0),
                 local = atomic_exchange(&p->unsolicited, 0);
        unsigned extra = atomic_exchange(&p->extra, 0), held = atomic_exchange(&p->held, 0);
        unsigned bad = atomic_exchange(&p->invalid, 0);
        unsigned kept = atomic_exchange(&p->kept, 0), clear = atomic_exchange(&p->returned, 0),
                 mask = atomic_exchange(&p->masked, 0), conflict = atomic_exchange(&p->conflict, 0);
        unsigned late = atomic_exchange(&p->late, 0), extended = atomic_exchange(&p->extended, 0),
                 missed = atomic_exchange(&p->miss, 0);
        if (late || extended || missed)
            campaign->report("ol.turn", i + (j << 16), late + 65536LL * extended, missed);
        if (kept || clear || mask || conflict)
            campaign->report("og.held", i + (j << 16), kept + 65536LL * clear,
                             mask + 65536LL * conflict);
        if (!armed && !other && !bad)
            continue;
        campaign->report("og.port", i + (j << 16), armed + 65536LL * other, done + 65536LL * local);
        if (extra || held || bad)
            campaign->report("og.delay", i + (j << 16), extra + 65536LL * held, bad);
    }
}
#endif
