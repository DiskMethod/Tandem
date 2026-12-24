#ifndef TANDEM_WORLD_MOVEMENT_OWNER_H
#define TANDEM_WORLD_MOVEMENT_OWNER_H
#include "world/controller/drive_result.h"

/* Motion state is not health. A functioning, visible AC6 actor can have
   no autonomous controller while it is sequenced, docked or in a native
   attachment. Decide that BEFORE admitting a drive. Never convert a
   missing AI grant into a disappearance or a declaration of death. */
enum { MD_RECHECK = 42, MD_REST = 72 };

static struct {
    unsigned enter[7], skip[7], renewed, returns, clipped, events;
    uint64_t report, paused;
} md;

static bool md_owned(unsigned kind) {
    return kind == MOVE_SCRIPT || kind == MOVE_SUPPORT || kind == MOVE_ATTACHMENT
           || kind == MOVE_STAGED || kind == MOVE_SUSPENDED;
}

static WorldMotion md_kind(unsigned flags, unsigned riding, unsigned interval, bool script,
                           bool attached) {
    if (riding)
        return MOVE_SUPPORT;
    if (attached)
        return MOVE_ATTACHMENT;
    if (script || (flags & 31) != 15)
        return MOVE_SCRIPT;
    if (interval > 1)
        return MOVE_SUSPENDED;
    return MOVE_DRIVE;
}

/* Stop publication on the actual hand-off, not at the next scheduled
   controller visit. The selector can still recognize the outgoing
   command while AC6 chooses its next executor. No game call here. */
static void md_yield(unsigned i) {
    int n = or_seat(od.map, i);
    if (n < 0 || !atomic_load(&od.ready))
        return;
    ODDock *dock = od.slot + n;
    if (!od.life[n] || od.life[n] != w_track(i)->life)
        return;
    atomic_store(&dock->serial, 0);
    atomic_store(&dock->engaged, 0);
    atomic_store(&dock->moving, false);
    atomic_store(&dock->recover, 0);
    atomic_store(&dock->taken, 0);
    dock->qualify = 0;
    dock->clock = (OFTracker){0};
    dock->observed_clock = 0;
    ot_cancel(dock);
}

static void md_change(const Campaign *campaign, unsigned i, WorldMotion next, unsigned reason) {
    WTrack *track = w_track(i);
    WMovement *movement = &track->movement;
    unsigned previous = movement->kind;
    if (next == previous) {
        if (reason)
            movement->reason = (uint8_t)reason;
        return;
    }
    movement->reason = (uint8_t)reason;
    movement->kind = (uint8_t)next;
    movement->changed = campaign->now;
    movement->seen = 0;
    if (next != MOVE_DRIVE) {
        md_yield(i);
        movement->blocked = campaign->now;
        movement->transitioning = true;
        if (i < W_MAX && !campaign->host) {
            steer_retire(i);
            w_bias_drop(i);
            track->play.rolling = false;
            track->attention = (WAttention){0};
        }
    } else if (movement->transitioning) {
        movement->ready = campaign->now;
        movement->after = campaign->host ? ws.serial : w_remote(i)->frame;
    }
    ++md.enter[next];
    if (campaign->report && md.events < 16 && (md_owned(previous) || md_owned(next))) {
        ++md.events;
        campaign->report("move.owner", i, previous * 16u + next, reason);
    }
}

/* Run on the serialized engine tick, never a transport or AI thread.
   Non-active observations are cheap to retry and keep their own cause.
   A new driver still has to pass every ordinary native seat check. */
static WorldMotion md_probe(const Campaign *campaign, unsigned i, bool force) {
    WTrack *track = w_track(i);
    WMovement *movement = &track->movement;
    const WRef *actor_ref = &track->ref;
    if (!atomic_load(&od.ready) || !campaign->engine || !actor_ref->actor || !actor_ref->control
        || track->seen != ws.sweep || !wl_at(i))
        return MOVE_UNKNOWN;
    unsigned rev = atomic_load(&w_revision);
    if (movement->revision != rev) {
        bool resume = movement->checked != 0;
        *movement = (WMovement){.revision = rev, .transitioning = resume};
    }
    if (movement->checked == campaign->now
        || (!force
            && w_recent(campaign->now, movement->checked,
                        movement->kind == MOVE_DRIVE ? MD_RECHECK : MD_REST)))
        return (WorldMotion)movement->kind;
    movement->checked = campaign->now;
    movement->service = 0;
    uint8_t flags, support;
    uintptr_t override;
    uint32_t interval;
    TandemRead read = campaign->read;
    WorldMotion kind;
    if (track->inert || w_staged_member(campaign->staged, i))
        kind = MOVE_STAGED;
    else if (!GET(actor_ref->control, 0x118, flags) || !GET(actor_ref->actor, 0x4174, support)
             || !GET(actor_ref->control, 0x6b8, override)
             || !GET(actor_ref->actor, 0x4278, interval))
        kind = MOVE_UNKNOWN;
    else {
        /* A role-specific attachment is checked by the same native
           function as final admission, only after its first refusal. */
        bool attached = false;
        if (movement->kind == MOVE_ATTACHMENT) {
            uintptr_t a;
            if (!GET(actor_ref->modules, 0xf8, a) || !valid(a) || !w_keep(actor_ref, read))
                attached = true;
#ifndef WORLD_TEST
            else
                attached = ((ODAttached)(w_image + 0x8e52a0))(a) != 0;
#endif
        }
        /* Some AC pilots can report a carrier through the native
           export before the generic support flag catches up. Retain
           that classification until the pilot's part actually clears. */
        if (!support && actor_ref->ac && movement->kind == MOVE_SUPPORT
            && (movement->reason == DRIVE_SOURCE_CARRIED
                || movement->reason == DRIVE_LOCAL_CARRIED)) {
            int32_t part;
            if (!GET(actor_ref->actor, 0x4ac8, part) || part != -1)
                support = 1;
        }
        kind = md_kind(flags, support, interval, override != 0, attached);
        movement->service = interval > 1 ? 3 : (uint8_t)(1 + interval);
    }
    md_change(campaign, i, kind, 0);
    if (kind == MOVE_DRIVE) {
        if (movement->seen < UINT32_MAX)
            ++movement->seen;
        movement->active = campaign->now;
    }
    return kind;
}

static void md_refused(const Campaign *campaign, unsigned i, int reason) {
    WorldMotion owner = drive_motion_owner(reason);
    if (owner == MOVE_UNKNOWN)
        return;
    w_track(i)->movement.checked = campaign->now;
    w_track(i)->movement.service = 0;
    md_change(campaign, i, owner, (unsigned)reason);
}

static bool md_expected(const Campaign *campaign, unsigned i) {
    const WTrack *track = w_track(i);
    if (!wl_at(i) || !atomic_load(&od.ready))
        return true;
    unsigned source = campaign->host ? track->movement.sent : w_remote(i)->mover;
    return source == MOVE_DRIVE && track->movement.kind == MOVE_DRIVE
           && track->movement.revision == atomic_load(&w_revision)
           && !track->movement.transitioning;
}

static bool md_candidate(const Campaign *campaign, unsigned i) {
    if (!wl_at(i) || !atomic_load(&od.ready))
        return true;
    WTrack *track = w_track(i);
    WMovement *movement = &track->movement;
    unsigned source = campaign->host ? movement->sent : w_remote(i)->mover;
    /* Don't spend an actor read on an explicitly parked host decision. */
    if (source != MOVE_DRIVE) {
        ++md.skip[source];
        return false;
    }
    WorldMotion here = md_probe(campaign, i, false);
    if (here != MOVE_DRIVE) {
        ++md.skip[here];
        return false;
    }
    if (movement->transitioning) {
        if (movement->seen < 2 || movement->ready >= campaign->now)
            return false;
        if (!campaign->host) {
            const WRemote *remote = w_remote(i);
            if (!remote->prior_frame || remote->prior_frame <= movement->after
                || remote->frame <= remote->prior_frame
                || remote->prior_frame < remote->mover_frame)
                return false;
        }
        ++md.renewed;
        movement->transitioning = false;
    }
    return md_expected(campaign, i);
}

static void md_received(const Campaign *campaign, unsigned i, WRemote *remote, const WFrame *frame,
                        unsigned kind, uint32_t serial) {
    if (remote->latest.lifetime == frame->lifetime && remote->latest.placement == frame->placement
        && remote->mover == kind)
        return;
    bool changed = remote->frame != 0;
    remote->mover = (uint8_t)kind;
    remote->mover_frame = serial;
    remote->changed = campaign->now;
    /* Kinematic interpolation is not continuous through a physical
       handoff. Do not blend through the cabin, a cut, or a script warp. */
    if (changed) {
        md_yield(i);
        remote->glide = (WGlide){0};
        WTrack *track = w_track(i);
        track->last_target = track->checked_focus = track->diverged = track->guided =
            track->guide_seen = 0;
        steer_retire(i);
        w_bias_drop(i);
        track->attention = (WAttention){0};
        if (kind == MOVE_DRIVE) {
            track->movement.transitioning = true;
            track->movement.ready = campaign->now;
            track->movement.checked = 0;
            track->movement.seen = 0;
            track->movement.after = serial - 1;
            ++md.returns;
        }
    }
}

/* Do not fight a native attachment with a second absolute transform.
   Scripted bodies keep receiving host actions and AP, but small local
   variations in an authored path do not need a teleport each frame.
   If the other end has moved clear, use the ordinary position path,
   NOT a new AI handoff. */
static bool md_local_motion(const Campaign *campaign, unsigned i, const WLive *live,
                            const WRemote *remote) {
    WTrack *track = w_track(i);
    unsigned here = track->movement.kind, other = remote->mover;
    if (!md_owned(here) && !md_owned(other))
        return false;
    if (here == MOVE_ATTACHMENT || here == MOVE_STAGED || other == MOVE_STAGED)
        return true;
    if (!w_recent(campaign->now, w_motion_at(remote), W_POSE_MS))
        return true;
    double gap = 0;
    for (unsigned j = 0; j < 3; j++) {
        double d = live->pos[j] - (campaign->center[j] + remote->latest.point[j] * .001);
        gap += d * d;
    }
    if (here == MOVE_SUPPORT) {
        ++md.clipped;
        return true;
    }
    if (other == MOVE_ATTACHMENT
        || (other == MOVE_SCRIPT && here == MOVE_SCRIPT && gap < .8 * .8)) {
        ++md.clipped;
        return true;
    }
    return false;
}

static void md_report(const Campaign *campaign) {
    if (!campaign->report || w_recent(campaign->now, md.report, 4000))
        return;
    md.report = campaign->now;
    md.events = 0;
    for (unsigned j = 0; j <= MOVE_STAGED; j++)
        if (md.enter[j] || md.skip[j]) {
            campaign->report("move.work", j, md.enter[j], md.skip[j]);
            md.skip[j] = md.enter[j] = 0;
        }
    if (md.renewed || md.returns || md.clipped)
        campaign->report("move.handoff", md.renewed, md.returns, md.clipped);
    md.renewed = md.returns = md.clipped = 0;
}

/* Freeze movement work only for a real menu/reader pause. Mission
   ballots and contact processing continue outside the simulation.
   There is no timer extension and no stale drive across the boundary. */
static bool md_intermission(const Campaign *campaign) {
    if (campaign->motion_hold) {
        if (!md.paused) {
            md.paused = campaign->now;
            od_revoke();
            w_bias_clear();
            atomic_store(&steering.until, 0);
            for (unsigned j = 0; j < ws.units; j++)
                steer_retire(ws.active[j]);
        }
        return true;
    }
    if (!md.paused)
        return false;
    for (unsigned j = 0; j < ws.units; j++) {
        unsigned i = ws.active[j];
        WTrack *track = w_track(i);
        track->movement = (WMovement){.transitioning = true,
                                      .revision = atomic_load(&w_revision),
                                      .sent = track->movement.sent};
        track->play.rolling = false;
        track->attention = (WAttention){0};
        track->checked_focus = track->diverged = track->last_target = 0;
        w_remote(i)->glide = (WGlide){0};
    }
    if (campaign->report)
        campaign->report("move.pause", ws.units, campaign->now - md.paused, campaign->host);
    md.paused = 0;
    return false;
}
#endif
