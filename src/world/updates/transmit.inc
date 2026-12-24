/* Batch selected actors without sending local pointers or physical slot numbers. */
static bool w_pulse_batch(const Campaign *campaign, const unsigned *selected, unsigned n) {
    WPacket motion = {0}, edge = {0};
    WImpacts gauges = {0};
    WLimbs limbs = {0};
    WArmors updates = {0}, changes = {0};
    if (n > W_BURST)
        return false;
    for (unsigned j = 0; j < n; j++) {
        unsigned i = selected[j];
        WTrack *track = w_track(i);
        WFrame frame;
        WImpact g = {0};
        bool overdue = wp_anchor(track, campaign->now);
        track->sampled = campaign->now;
        track->rush = false;
        if (!w_capture(campaign, i, &frame, &g)) {
            ws.misses++;
            continue;
        }
        wx_capture(campaign, i, &frame);
        if (frame.flags & W_ACTIVE) {
            wt_activity(campaign, track, &frame);
            wt_sample(campaign, track);
        }
        if (frame.flags == W_DEFEAT && w_fall_window(campaign, i, track))
            frame.flags |= W_SETTLING;
        uint16_t phase = frame.flags & (W_ACTIVE | W_HIDDEN | W_DEFEAT | W_DRAINED);
        /* A controller can drive a moving level without owning a HUD
           bar. Preserve its graph changes as well as its AP edges. */
        bool driver_change = w_driven[i] && track->sent && (frame.flags & W_ACTIVE)
                             && frame.body.rows && frame.body_epoch > track->body_sent
                             && !w_recent(campaign->now, track->driver_edge, 90);
        bool change_of_lease =
            track->sent && (frame.flags & W_ACTIVE)
            && track->movement.sent != ((frame.flags & W_MOVER_MASK) >> W_MOVER_SHIFT);
        bool important =
            overdue || driver_change || change_of_lease || track->drains == 1
            || (!track->sent && ((phase & W_DEFEAT) || ((phase & W_ACTIVE) && ws.units > W_BURST)))
            || ((frame.flags & W_ACS_KNOWN) && track->reaction.held != !!(frame.flags & W_ACS_HELD))
            || (track->sent && (track->applied_hp != frame.health || phase != track->phase));
        unsigned before = changes.header.count;
        if (!track->inert)
            w_armor_observe(campaign, i, &frame, &updates, &changes);
        /* A discrete phase change and its full predecessor must both
           survive an unreliable position gap. Ordinary decay stays lossy. */
        if (changes.header.count > before)
            important = true;
        if ((phase & W_DEFEAT) && w_recent(campaign->now, track->post_ap, 4200) && !important) {
            /* Renew evidence for the other lane without streaming a dead
               pose at the much higher membership-observation cadence. */
            if (w_recent(campaign->now, track->anchor, W_VITAL_MS / 2))
                continue;
            important = true;
        }
        WPacket *next = important ? &edge : &motion;
        next->row[next->header.count++] = frame;
        if ((frame.flags & W_ACTIVE) && !track->inert)
            w_parts_observe(campaign, i, &frame, &limbs);
        if (g.key && gauges.header.count < W_COUNT(gauges.row))
            gauges.row[gauges.header.count++] = g;
    }
    if (!maps_same(campaign->image, campaign->read, &ws.index) || !w_anchors(campaign)) {
        ws.misses += n;
        return false;
    }
    for (unsigned k = 0; k < 2; k++) {
        WPacket *packet = k ? &edge : &motion;
        unsigned extra = steer_pack(campaign, packet);
        bool accepted =
            w_send(campaign, k ? W_EDGE : W_MOTION, &packet->header, sizeof(WFrame) + extra);
        for (unsigned j = 0; j < packet->header.count; j++) {
            WFrame *f = packet->row + j;
            int i = w_find(f->key);
            if (i < 0)
                continue;
            WTrack *s = w_track(i);
            if (f->flags & W_DEFEAT)
                w_archive(campaign, (unsigned)i, f, accepted);
            if (!accepted)
                continue;
            ct_post(campaign, (unsigned)i, f, packet->header.serial);
            wl_record(campaign, (unsigned)i, f, packet->header.serial, campaign->now);
            if (ws.cleanup.team)
                w_cleanup_sample((unsigned)i, f, f->health);
            if (!f->health)
                wm_departed(campaign, (unsigned)i, f);
            if (k)
                s->anchor = campaign->now;
            if (f->flags & W_ACTIVE) {
                s->authority = campaign->now;
                s->fall_at = 0;
            }
            if ((f->flags & W_DEFEAT) && !s->fall_at)
                s->fall_at = campaign->now;
            w_drain_sent(campaign, (unsigned)i, f);
            if (campaign->report && w_bar((unsigned)i)
                && (f->flags & (W_ACTIVE | W_DEFEAT | W_DRAINED))
                && (!w_recent(campaign->now, s->bar_at, 1700) || !s->sent
                    || (!f->health && s->applied_hp))) {
                campaign->report("npc.bar", i, f->health, f->maximum);
                s->bar_at = campaign->now;
            }
            if (w_driven[i] && f->body_epoch > s->body_sent && (k || !s->sent)) {
                s->body_sent = f->body_epoch;
                if (k)
                    s->driver_edge = campaign->now;
            }
            s->movement.sent = (uint8_t)((f->flags & W_MOVER_MASK) >> W_MOVER_SHIFT);
            s->sent = true;
            s->applied_hp = f->health;
            if (f->flags & W_ACS_KNOWN)
                s->reaction.held = !!(f->flags & W_ACS_HELD);
            s->phase = (uint8_t)(f->flags & (W_ACTIVE | W_HIDDEN | W_DEFEAT | W_DRAINED));
        }
    }
    unsigned ready = 0;
    for (unsigned j = 0; j < gauges.header.count; j++) {
        WImpact g = gauges.row[j];
        int i = w_find(g.key);
        if (i < 0 || !(g.frame = ct_frame((unsigned)i, g.lifetime, campaign->now)))
            continue;
        gauges.row[ready++] = g;
    }
    gauges.header.count = (uint16_t)ready;
    if (w_send(campaign, W_IMPACT, &gauges.header, sizeof(WImpact)))
        for (unsigned j = 0; j < gauges.header.count; j++) {
            int i = w_find(gauges.row[j].key);
            if (i < 0)
                continue;
            w_track(i)->impact = gauges.row[j];
            w_track(i)->impact_at = campaign->now;
        }
    w_parts_send(campaign, &limbs);
    w_armor_send(campaign, &updates, W_ARMOR);
    w_armor_send(campaign, &changes, W_PHASE);
    return true;
}

static void w_pulse(const Campaign *campaign, unsigned budget) {
    unsigned selected[W_POST_LIMIT];
    unsigned n = w_select_pulse(campaign, budget, selected);
    for (unsigned off = 0; off < n; off += W_BURST) {
        unsigned left = n - off;
        if (!w_pulse_batch(campaign, selected + off, left < W_BURST ? left : W_BURST))
            break;
    }
}
