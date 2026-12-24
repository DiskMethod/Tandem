#ifndef TANDEM_WORLD_CLOSURE_H
#define TANDEM_WORLD_CLOSURE_H

/* Normal W_EDGE runs promptly, then twice more while a mission may still
   be loading. This is a separate, requested delivery of a previously
   published terminal, not a new defeat. The guest has a living projection
   that missed the original window. No archived transformation, graph
   action or script output gets a fresh lease. */
static void wl_closure(const Campaign *campaign) {
    if (!campaign->host || !ws.finals || !wl_can_talk(campaign)
        || w_recent(campaign->now, wl.closed, 170))
        return;
    for (unsigned j = 0; j < wl.map.count; j++) {
        unsigned n = (wl.closure + j) % wl.map.count, i = wl.map.first + n;
        WLEntity *entity = wl.entry + n;
        if (!entity->end_requested || !w_recent(campaign->now, entity->end_requested, WL_QUESTION))
            continue;
        entity->end_requested = 0;
        if (entity->end_replies >= 2 || !entity->end_life || entity->truth.state != WORLD_ENDED
            || entity->truth.life != entity->end_life || entity->retired != entity->end_life
            || entity->known != entity->truth.frame || !entity->observed
            || w_recent(campaign->now, entity->observed, 1800)
            || w_staged_member(campaign->staged, i) || !al_ordinary(wl.map, i))
            continue;
        wl.closure = (n + 1) % wl.map.count;
        wl.closed = campaign->now;
        unsigned rev = atomic_load(&w_revision);
        for (unsigned k = 0; k < W_CUES; k++) {
            const WTerminal *p = ws.terminal + k;
            const WFrame *frame = &p->frame;
            if (p->index != i || frame->lifetime != entity->end_life || !p->deliveries
                || frame->key != w_slots[i] || !(frame->flags & W_DEFEAT) || frame->health
                || (frame->flags & (W_HIDDEN | W_WITHDRAWN))
                || frame->placement != entity->truth.placement || frame->base != entity->truth.base
                || frame->maximum != entity->truth.maximum)
                continue;
            if (!w_same_ending(campaign, p, rev) || !w_anchors(campaign)
                || rev != atomic_load(&w_revision))
                return;
            WPacket packet = {.header = {.count = 1}};
            WFrame *end = &packet.row[0];
            *end = (WFrame){.key = frame->key,
                            .lifetime = frame->lifetime,
                            .flags = W_DEFEAT,
                            .placement = frame->placement,
                            .maximum = frame->maximum,
                            .base = frame->base};
            memcpy(end->point, frame->point, sizeof end->point);
            memcpy(end->rotation, frame->rotation, sizeof end->rotation);
            if (w_frame_ok(end) && w_send(campaign, W_EDGE, &packet.header, sizeof *end)) {
                wl_record(campaign, i, end, packet.header.serial, entity->observed);
                entity->end_replies++;
                if (campaign->report)
                    campaign->report("world.closing", i, end->lifetime, entity->end_replies);
            }
            return;
        }
        return;
    }
}
#endif
