/* Seed a mission visit and record local interest from active story events. */
/* Mission code already observed an alert, crossing or successful
   reinforcement order. Promote the actors the local chart names, never
   a sender's chosen map slot. This function cannot create an actor or
   change a claim. One short urgency window per actual observation. */
void world_attention(const Campaign *campaign, uint16_t entity, uint16_t placement) {
    if (!entity || !campaign || !campaign->engine || !w_session(campaign) || !campaign->scene
        || campaign->scene != campaign->peer_scene || campaign->duel
        || (campaign->down && campaign->peer_down))
        return;
    const WRoute *route = w_route(campaign->mission);
    if (!route)
        return;
    const WSubject *subject = w_subject(route, entity);
    if (!subject || !subject->count || subject->first + subject->count > W_COUNT(w_members))
        return;
    ORMap map = or_map(campaign->mission);
    unsigned visible = 0;
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        if ((placement != UINT16_MAX && i != placement) || or_seat(map, i) < 0 || w_proxy(i))
            continue;
        ws.alert[i] = campaign->now;
        WLEntity *e = wl_at(i);
        if (e) {
            e->interest = campaign->now;
            e->cue = WORLD_ACTIVATION;
        }
        ++visible;
    }
    if (visible) {
        /* Only expedite an already due discovery round. Never abandon
           an existing queue or walk the map from a script callback. */
        if (ws.visit == ws.queued && !w_recent(campaign->now, ws.scan, 80)
            && !w_recent(campaign->now, ws.alert_scan, W_SCAN)) {
            ws.alert_scan = campaign->now;
            ws.rescan = true;
        }
        if (campaign->report)
            campaign->report("npc.alert", entity, visible,
                             placement == UINT16_MAX ? -1 : (int)placement);
    }
}

static bool w_alerted(const Campaign *campaign, unsigned i) {
    return i < W_MAX && (w_recent(campaign->now, ws.alert[i], 950) || wl_attention(campaign, i));
}

static void w_begin(const Campaign *campaign) {
    w_disarm();
    w_bias_clear();
    w_cancel();
    od_enter(campaign);
    wl_begin(campaign);
    memset(&md, 0, sizeof md);
    /* The game may rebuild its local seat without changing the other
       peer's generation. Never reuse a host lifetime or packet sequence. */
    uint32_t serial = ws.serial, spawn = ws.spawn;
    w_clear_service();
    memset(w_choices, 0, sizeof(w_choices));
    ws.serial = serial;
    ws.spawn = spawn;
    ws.room = campaign->room;
    ws.epoch = campaign->epoch;
    ws.peer_epoch = campaign->peer_epoch;
    ws.mission = campaign->mission;
    ws.host = campaign->host;
    const WRoute *route = w_route(campaign->mission);
    WCleanup *g = &ws.cleanup;
    if (route && (g->finish = finish_wait(route->mst))) {
        const WSubject *team = w_subject(route, g->finish->group);
        if (team && !team->named && team->count == g->finish->count
            && team->count <= W_COUNT(g->life))
            g->team = team;
    }
    ws.scene = campaign->scene;
    ws.peer_scene = campaign->peer_scene;
    ws.primary = campaign->self->actor;
    ws.guest = campaign->guest->actor;
    ws.seated = campaign->now;
    ws.report_at = campaign->now;
}
