/* Re-resolve the receiving actor before reconciling state or AP. */
/* ----- Locally owned, freshly resolved replica side. ----- */
static bool w_keep(const WRef *actor_ref, TandemRead read) {
    uintptr_t p;
    uint64_t h;
    return GET(actor_ref->slot, 0, p) && p == actor_ref->actor && GET(actor_ref->actor, 8, h)
           && h == actor_ref->handle && GET(actor_ref->actor, 0x10, p) && p == actor_ref->slot
           && GET(actor_ref->actor, 0x320, p) && p == actor_ref->modules
           && GET(actor_ref->modules, 0, p) && p == actor_ref->data && GET(actor_ref->data, 8, p)
           && p == actor_ref->actor;
}

/* The active to hidden edge sets the normal engine bit. For the reverse
   edge the native path requires a stock map block and a local group anchor.
   Do not create an actor from a peer descriptor or move an unbound body. */
static bool w_can_wake(const Campaign *campaign, const WArea *area, const WRef *actor_ref,
                       uint16_t target) {
    TandemRead read = campaign->read;
    uint32_t map, count;
    uintptr_t groups, item, rows[2];
    unsigned selector = (target >> 1) & 255, sub = (target >> 9) & 15;
    if (target & 1 || selector == 255 || !GET(actor_ref->data, 0x84, map) || map != area->area.map
        || !GET(area->area.bucket - 0x78, 0xd0, count) || count > 4096 || selector >= count
        || !GET(area->area.bucket - 0x78, 0xd8, groups) || !GET(groups, selector * 8, item)
        || !GET(item, 0xb0, rows) || !valid(rows[0]) || rows[1] <= rows[0]
        || (rows[1] - rows[0]) % 0xa0 || (rows[1] - rows[0]) / 0xa0 > 256)
        return false;
    unsigned n = 0;
    for (uintptr_t p = rows[0]; p < rows[1]; p += 0xa0) {
        uint32_t value;
        if (!GET(p, 0x84, value))
            return false;
        if (value == sub)
            n++;
    }
    return n == 1;
}

static bool w_placement(const Campaign *campaign, unsigned i, const WRemote *remote,
                        const WLive *live) {
    const WFrame *frame = &remote->latest;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    if (!((live->spawn ^ frame->placement) & 1))
        return true;
    const WArea *area = &ws.areas[track->role_area];
    if (!live->ap.current || !frame->health || (live->ended & 0x27) || live->blocked & 1
        || remote->series < 2 || remote->previous.placement != frame->placement
        || !w_recent(campaign->now, w_prior_at(remote), W_VITAL_MS)
        || w_prior_at(remote) < track->bound || w_motion_at(remote) < w_prior_at(remote)
        || (!(frame->placement & 1) && !w_can_wake(campaign, area, actor_ref, frame->placement)))
        return false;

    /* Only AP and the 13-bit placement tag are relevant. Never use these observations to select a
     * map, actor or behavior. */
    struct {
        uint32_t ignore;
        uint16_t bits, pad;
    } status = {0x7f987, frame->placement, 0};

    if (w_keep(actor_ref, campaign->read)) {
        w_path.placement(actor_ref->actor, &status);
        ++ws.place;
    }
    /* Even on success: re-census before using the resulting incarnation. */
    return false;
}

/* Never notify death for a locally observed zero alone. The stock death
   notification follows one proven positive-to-zero request from this
   receiver, or the independent local death path wins and no call is made.
   A script floor, a missing controller or unknown placement is not proof. */
static void w_final(const Campaign *campaign, unsigned i, const WFrame *frame, const WLive *live) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    if (track->set_zero != frame->lifetime || track->dead_handled == frame->lifetime
        || live->ap.current || (live->blocked & 1) || (live->ended & 0x27) || (live->seat.flags & 3)
        || live->seat.want != 4 || live->spawn != frame->placement
        || !w_keep(actor_ref, campaign->read))
        return;
    track->dead_handled = frame->lifetime;
    ++ws.kill;
    w_path.death(actor_ref->actor);
}

static bool w_health(const Campaign *campaign, unsigned i, const WRemote *remote, WLive *live) {
    WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    const WFrame *frame = &remote->latest;
    if (!live->ap.current || live->ended & 0x27) {
        if (frame->flags & W_DEFEAT)
            w_final(campaign, i, frame, live);
        return false;
    }
    if ((uint32_t)live->ap.current == frame->health)
        return true;
    if ((live->blocked & 1) || live->seat.flags & 3 || live->seat.want != 4
        || track->dead_handled == frame->lifetime)
        return false;
    const bool depletion = frame->flags == W_DRAINED;
    const bool defeat = frame->health == 0;
    if (depletion) {
        if (!w_drain_ready(campaign, i, remote, live))
            return false;
    } else if (defeat) {
        TandemRead read = campaign->read;
        uint8_t policy;
        if (!(frame->flags & W_DEFEAT) || frame->placement != live->spawn
            || !GET(actor_ref->data, 0x384, policy) || (policy & 1))
            return false;
    }
    if (!defeat && !(frame->flags & W_ACTIVE))
        return false;
    /* One host observation determines final AP, not an additive hit.
       The local stock setter respects immortality and phase floors. */
    if (!w_keep(actor_ref, campaign->read))
        return false;
    WRow before = {0};
    if (defeat && campaign->report)
        before = w_end_row(campaign, track);
    w_path.ap(actor_ref->data, (int32_t)frame->health, 0);
    WLive end;
    if (!w_current(campaign, i, &end) || (uint32_t)end.ap.current != frame->health
        || end.ap.maximum != live->ap.maximum || end.ap.base != live->ap.base)
        return false;
    ++ws.ap;
    if (defeat) {
        track->set_zero = frame->lifetime;
        w_end_trace(campaign, i, frame->lifetime, &end, before);
        if (depletion) {
            if (campaign->report)
                campaign->report("npc.depleted-ap", i, live->ap.current, frame->lifetime);
        } else
            w_final(campaign, i, frame, &end);
        return false;
    }
    *live = end;
    return true;
}
