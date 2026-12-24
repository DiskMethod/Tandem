#ifndef TANDEM_WORLD_LOOKOUT_H
#define TANDEM_WORLD_LOOKOUT_H

/* A pulse on an independently identified observer. The mission
   predicate is never copied. This observer must still exist in the
   active lifetime; a remote report cannot select the presentation ID. */
static int w_observer(const TDDetector *d, unsigned i) {
    if (!d || i >= W_MAX)
        return -1;
    for (unsigned j = 0; j < d->count; j++) {
        const TDObserver *o = d->observers + j;
        if (o->index == i && w_slots[i] == o->key)
            return (int)j;
    }
    return -1;
}

static bool w_receive_lookout(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                              size_t n, uint32_t lag) {
    const TDDetector *d = td_detector(campaign->mission);
    if (!d || !header->count || header->count > W_BURST || n != sizeof(WLook) * header->count)
        return false;
    WLook v[W_BURST];
    memcpy(v, src, n);
    unsigned count = header->count;
    uint64_t mask = 0;
    for (unsigned j = 0; j < header->count; j++) {
        if (v[j].unused)
            return false;
        if (!v[j].key && !v[j].life && header->count == 1) {
            count = 0;
            break;
        }
        int i = w_find(v[j].key);
        int k = i < 0 ? -1 : w_observer(d, (unsigned)i);
        if (k < 0 || !v[j].life || ((mask >> k) & 1u))
            return false;
        mask |= UINT64_C(1) << k;
    }
    WLookout *p = &ws.lookout;
    if (header->serial <= p->serial)
        return true;
    p->serial = header->serial;
    uint64_t at = w_sample_at(campaign->now, lag);
    p->count = w_recent(campaign->now, at, WL_LEASE) ? count : 0;
    p->arrival = at;
    memcpy(p->received, v, n);
    return true;
}

static bool w_scanning(const Campaign *campaign) {
    /* A positive observer condition is not proof that the local scanning indicator is visible.
     * Check the active mission HUD effect separately. */
    const TDDetector *d = td_detector(campaign->mission);
    if (!d)
        return false;
    const WRef pilot = {.actor = campaign->self->actor};
    uint64_t flags = 0;
    return w_membership(campaign, &pilot, (WRegistry){.list = &d->warning, .count = 1}, &flags)
           && flags == 1;
}

static bool w_observer_bound(const Campaign *campaign, unsigned j, WLook *out,
                             const WRef **subject) {
    const TDDetector *d = td_detector(campaign->mission);
    if (!d || j >= d->count || !w_path.entity)
        return false;
    const TDObserver *o = d->observers + j;
    unsigned i = o->index;
    if (i >= W_MAX || w_slots[i] != o->key)
        return false;
    const WRef *actor_ref = &w_track(i)->ref;
    uint32_t life = world_aligned_life(campaign, o->entity);
    uint32_t key[3] = {2100000000u + 10000u * d->area + o->entity, 0, UINT16_MAX};
    if (!life || !w_slots[i] || actor_ref->ac || w_track(i)->inert || w_proxy(i) || w_driven[i]
        || !w_hostile(campaign->read, campaign->self->actor, actor_ref->actor)
        || !wr_direct(campaign, actor_ref, key) || !w_keep(actor_ref, campaign->read))
        return false;
    *out = (WLook){w_slots[i], life, 0};
    *subject = actor_ref;
    return true;
}

static void w_share_lookout(const Campaign *campaign, const TDDetector *d) {
    WLookout *p = &ws.lookout;
    uint64_t mask = 0;
    WLookPacket pkt = {0};
    if (campaign->lookout && !campaign->down && w_scanning(campaign)) {
        for (unsigned j = 0; j < d->count && pkt.header.count < W_BURST; j++) {
            const WRef *actor_ref;
            if (!(campaign->lookout & (UINT64_C(1) << j))
                || !w_observer_bound(campaign, j, pkt.row + pkt.header.count, &actor_ref))
                continue;
            /* The native warning is global to the pilot. Each scan
               has its own range predicate; do not highlight
               a second scanner outside that window. Only the emitting
               side checks range: the helper can be much farther away. */
            float xyz[4];
            TandemRead read = campaign->read;
            if (!GET(actor_ref->body, 0x60, xyz)
                || !(w_distance(xyz, campaign->state->xyz1000) <= (double)d->radius * d->radius)
                || !w_keep(actor_ref, read))
                continue;
            pkt.header.count++;
            mask |= UINT64_C(1) << j;
        }
    }
    if (campaign->lookout && campaign->lookout != p->noticed && campaign->report)
        campaign->report("npc.scan", campaign->mission, __builtin_popcountll(campaign->lookout),
                         pkt.header.count);
    p->noticed = campaign->lookout;
    if (!mask && !p->sent)
        return;
    if (mask == p->sent && w_recent(campaign->now, p->post, 32))
        return;
    if (!mask)
        pkt.header.count = 1; /* canonical empty snapshot */
    if (w_send(campaign, W_LOOKOUT, &pkt.header, sizeof(WLook))) {
        p->post = campaign->now;
        p->sent = mask;
    }
}

static bool w_show_lookout(const Campaign *campaign, const WLook *seen, int *out) {
    int i = w_find(seen->key);
    if (i < 0 || !w_path.bestow)
        return false;
    const TDDetector *d = td_detector(campaign->mission);
    int j = w_observer(d, (unsigned)i);
    WLook here;
    const WRef *actor_ref;
    if (j < 0 || (campaign->lookout & (UINT64_C(1) << j))
        || !w_observer_bound(campaign, (unsigned)j, &here, &actor_ref) || seen->key != here.key
        || seen->life != here.life)
        return false;
    const int32_t ids[] = {d->predicate, d->icon};
    const WRegistry visual = {.list = ids, .count = 2};
    uint64_t flags = 0;
    if (!w_membership(campaign, actor_ref, visual, &flags) || (flags & 1))
        return false;
    TandemRead read = campaign->read;
    uintptr_t session, repo;
    uint32_t mode;
    if (!GET(campaign->image, AC6_SESSION_RVA, session) || !GET(session, 0x10, mode) || mode == 6
        || !GET(campaign->image, 0x4e27300, repo) || !valid(repo) || !w_keep(actor_ref, read))
        return false;
    if (!(flags & 2)) {
        if (!w_path.bestow(actor_ref->actor, d->icon))
            return false;
        ws.lookout.pulses++;
        if (w_keep(actor_ref, read) && w_membership(campaign, actor_ref, visual, &flags)
            && (flags & 2))
            ws.lookout.readback++;
    }
    *out = j;
    return true;
}

static void w_lookout_tick(const Campaign *campaign) {
    const TDDetector *d = td_detector(campaign->mission);
    if (!d)
        return;
    WLookout *p = &ws.lookout;
    if (campaign->down || campaign->peer_down || !campaign->scene
        || campaign->scene != campaign->peer_scene) {
        p->count = 0;
    } else
        w_share_lookout(campaign, d);
    uint64_t marked = 0;
    if (w_recent(campaign->now, p->arrival, WL_LEASE)) {
        for (unsigned n = 0; n < p->count; n++) {
            int j;
            if (w_show_lookout(campaign, p->received + n, &j))
                marked |= UINT64_C(1) << j;
        }
    } else
        p->count = 0;
    if (marked != p->marked && campaign->report)
        campaign->report("npc.lookout", __builtin_popcountll(marked), p->pulses, p->readback);
    if (!marked)
        p->readback = p->pulses = 0;
    p->marked = marked;
}
#endif
