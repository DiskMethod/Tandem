/* Counters are interval samples. Flush only after processing this frame:
   several counters are exchanged or reset as part of reporting. */
static void w_report_tick(const Campaign *campaign) {
    if (!campaign->report || w_recent(campaign->now, ws.logs, 4000))
        return;
    ct_report(campaign);
    if (wl.asks || wl.answered || wl.joined) {
        campaign->report("world.repairs", wl.asks, wl.answered, wl.joined);
        wl.asks = wl.answered = wl.joined = 0;
    }
    campaign->report("npc.world", ws.count, ws.units, ws.edges);
    unsigned withheld = atomic_exchange(&w_before_scan, 0);
    if (withheld || ws.observed_idle)
        campaign->report("npc.staging", campaign->mission, ws.observed_idle, withheld);
    ws.observed_idle = 0;
    campaign->report("npc.records", ws.tx, ws.rx, ws.stale);
    campaign->report("npc.coverage", ws.bind_miss, ws.live_miss, ws.misses);
    campaign->report("npc.readback", ws.checks, ws.unequal, ws.verified_dead);
    campaign->report("npc.objectives", ws.goal_sent, ws.goal_ap, ws.goal_dead);
    campaign->report("npc.objective-gaps", ws.goal_missed, ws.goal_diff, ws.goal_expired);
    campaign->report("npc.targets", ws.redirects, campaign->down, campaign->peer_down);
    w_tuning_report(campaign);
    w_referral_report(campaign);
    if (atomic_load(&w_vision.holder) || atomic_load(&w_vision.normal)
        || atomic_load(&w_vision.seen))
        campaign->report("npc.vision-query", atomic_exchange(&w_vision.holder, 0),
                         atomic_exchange(&w_vision.normal, 0), atomic_load(&w_vision.seen));
    if (atomic_load(&w_vision.scoped) || atomic_load(&w_vision.seen) || !w_vision.installed)
        campaign->report(w_vision.installed ? "npc.vision" : "npc.vision-off",
                         atomic_exchange(&w_vision.scoped, 0), atomic_exchange(&w_vision.seen, 0),
                         atomic_exchange(&w_vision.mirrored, 0));
    if (!w_bias.installed || ws.focus_samples || ws.focus_offers || atomic_load(&w_bias.seen)) {
        campaign->report("npc.focus", ws.focus_samples, ws.focus_matches, ws.focus_stalls);
        campaign->report(w_bias.installed ? "npc.priority" : "npc.bias-off", ws.focus_offers,
                         atomic_exchange(&w_bias.seen, 0), atomic_exchange(&w_bias.applied, 0));
        ws.focus_samples = ws.focus_matches = ws.focus_stalls = ws.focus_offers = 0;
    }
    if (ws.sight_read) {
        campaign->report("npc.pursuit", ws.sight_read, ws.sight_down, ws.sight_stuck);
        ws.sight_read = ws.sight_down = ws.sight_stuck = 0;
    }
    campaign->report("npc.placed", ws.pose, ws.turn, ws.place);
    if (!campaign->host)
        campaign->report("npc.glide", ws.blends, ws.underflows, ws.reseeded);
    steer_report(campaign);
    wt_report(campaign);
    wp_report(campaign);
    if (ws.capture_ticks || ws.watch_ticks || ws.angle_conflicts) {
        campaign->report("npc.view-duty", ws.capture_ticks, ws.watch_ticks, ws.angle_conflicts);
        ws.capture_ticks = ws.watch_ticks = ws.angle_conflicts = 0;
    }
    campaign->report("npc.combat", ws.ap, ws.kill, ws.gauges);
    campaign->report("npc.actions", ws.actions, ws.aim, ws.refused);
    if (!campaign->host && (ws.script_seen || ws.script_cut || ws.script_retry))
        campaign->report("npc.choreography", ws.script_seen, ws.script_cut, ws.script_retry);
    campaign->report("npc.local", atomic_load(&w_collisions), atomic_load(&w_observed_loss),
                     atomic_load(&w_floor_events));
    if (!campaign->host
        && (atomic_load(&av_exact) || atomic_load(&av_ratio) || atomic_load(&av_changed)))
        campaign->report("av.borrow", atomic_load(&av_exact), atomic_load(&av_ratio),
                         atomic_load(&av_changed));
    campaign->report("npc.indirect", atomic_load(&w_indirect), atomic_load(&w_loss_seen),
                     atomic_load(&w_end_seen));
    campaign->report("npc.echo", atomic_load(&w_seen), atomic_load(&w_pairs),
                     atomic_load(&w_dropped));
    campaign->report("npc.airborne", atomic_load(&w_airborne), atomic_load(&w_landing),
                     atomic_load(&w_unproven));
    campaign->report("npc.defeats", ws.archived, ws.retired, ws.kill);
    campaign->report("npc.conclusions", ws.delayed, ws.recovered, ws.declined);
    campaign->report("npc.parts", ws.wire_parts, ws.played_parts, ws.lost_parts);
    campaign->report("npc.phase", ws.shields, ws.thresholds, ws.immunity);
    unsigned held = atomic_exchange(&charge_guarded, 0),
             refused = atomic_exchange(&charge_conflict, 0);
    if (held || refused)
        campaign->report("ag.prediction", held, refused, campaign->mission);
    if (ws.shield_held || ws.shield_edges || ws.shield_declined) {
        campaign->report("ag.delivery", ws.shield_held, ws.shield_recovered, ws.shield_lapsed);
        campaign->report("ag.edges", ws.shield_edges, ws.shield_declined, ws.shields);
    }
    campaign->report("npc.status", ws.effects, ws.phase_rejects, ws.effect_visible);
    campaign->report("npc.phase-pair", ws.phase_pairs, ws.phase_retries, ws.post_witness);
    campaign->report("npc.script-phase", ws.phase_checks, ws.phase_matches, ws.late_effects);
    campaign->report("npc.overload", ws.held, ws.freed, ws.reacted);
    campaign->report("npc.reaction", ws.late, ws.reaction_retry, ws.reaction_rejects);
    ws.logs = campaign->now;
}
