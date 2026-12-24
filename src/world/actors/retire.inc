/* Finish retiring a track after terminal facts have been observed. */
static void w_retire(const Campaign *campaign) {
    if (!ws.finals)
        return;
    unsigned rev = atomic_load_explicit(&w_revision, memory_order_acquire);
    WPacket packet = {0};
    WTerminal *pending[W_BURST];
    for (unsigned j = 0; j < W_CUES && packet.header.count < W_BURST; j++) {
        WTerminal *p = ws.terminal + j;
        /* The local queue refused a real post-AP observation. Retry on
           a later tick only, with the original sampling time, before
           observing this actor again. Never replay an accepted sample. */
        if (p->pending_at) {
            WTrack *track = w_track(p->index);
            if (!p->recorded || p->pending_at <= track->armor_at
                || !w_recent(campaign->now, p->pending_at, 210) || !w_retained(campaign, p, rev))
                p->pending_at = 0;
            else if (p->deliveries && p->pending_phase.frame && p->pending_at < campaign->now
                     && w_anchors(campaign)) {
                WArmors due = {0};
                due.header.count = 1;
                due.row[0] = p->pending_phase;
                if (w_send(campaign, W_PHASE, &due.header, sizeof(WArmor))) {
                    w_armor_sent(campaign, track, &due.row[0], p->pending_at);
                    ++ws.phase_retries;
                    p->pending_at = 0;
                }
            }
        }
        /* Exhausting the resend budget does not erase the same-area
           receipt needed by a late script observation. */
        if (!p->recorded || p->deliveries >= 3 || p->retry > campaign->now)
            continue;
        if (!w_retained(campaign, p, rev)) {
            p->recorded = 0;
            continue;
        }
        pending[packet.header.count] = p;
        packet.row[packet.header.count++] = p->frame;
    }
    if (!packet.header.count || !w_anchors(campaign)
        || !w_send(campaign, W_EDGE, &packet.header, sizeof(WFrame)))
        return;
    for (unsigned j = 0; j < packet.header.count; j++) {
        WTerminal *p = pending[j];
        WTrack *s = w_track(p->index);
        wl_record(campaign, p->index, &p->frame, packet.header.serial, p->recorded);
        if (p->pending_at && !p->pending_phase.frame)
            p->pending_phase.frame = packet.header.serial;
        s->sent = true;
        s->applied_hp = 0;
        s->phase = W_DEFEAT;
        /* Resending archived AP is NOT sampling the current status. */
        if (!w_recent(campaign->now, s->post_ap, 4200))
            s->sampled = campaign->now;
        s->anchor = campaign->now;
        p->retry = campaign->now + w_repeat_after(&p->frame, p->deliveries);
        ++p->deliveries;
        ++ws.retired;
    }
}
