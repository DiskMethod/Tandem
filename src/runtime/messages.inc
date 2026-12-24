/* Route validated messages and coalesce deferred outbound frames. */
static bool post(uint16_t kind, const void *data, size_t len, bool reliable) {
    const Campaign *campaign = &flight.c;
    bool ok = tc_push(&flight.outgoing, campaign, kind, data, len, reliable);
    if (!ok && campaign->linked)
        ++flight.loss;
    return ok;
}

static bool transmit_frame(const TcScope *s, const uint8_t *data, uint64_t now) {
    link.epoch = s->epoch;
    link.scene = s->scene;
    link.mission = s->mission;
    link.now = now;
    return wing_send_at(&link, s->kind, data, s->len, s->reliable, s->at);
}

static void flush(void) {
    TcOutbox *q = &flight.outgoing;
    /* Movement and spectator frames are never queued behind a refused
       reliable send. No button, attack or objective can take this path. */
    TcLatest samples[2 * TQ_LATEST];
    AcquireSRWLockExclusive(&guard);
    uint64_t batch_time = campaign_millis();
    unsigned used = 0;
    for (unsigned i = 0; i < TQ_LATEST; i++)
        used += tc_newest(q, i, batch_time, samples + used);
    for (unsigned j = 0; j < used; j++) {
        const TcLatest *sample = &samples[j];
        uint64_t now = j ? campaign_millis() : batch_time;
        bool use = tc_usable(&flight.c, &sample->scope, now);
        if (!use) {
            q->load.stale++;
            ++flight.loss;
            continue;
        }
        if (now - sample->scope.at > q->load.max_age)
            q->load.max_age = (unsigned)(now - sample->scope.at);
        ReleaseSRWLockExclusive(&guard);
        bool ok = transmit_frame(&sample->scope, sample->data, now);
        AcquireSRWLockExclusive(&guard);
        if (!ok)
            ++flight.loss;
    }
    /* Do not let an unsent reliable item block a current enemy
       decision. Snapshot the budget before releasing the guard, so
       producers cannot keep refilling this turn and starve edges. */
    unsigned live = q->head - q->tail;
    TcSprint sprint;
    while (tc_sprint(q, &flight.c, &sprint, campaign_millis(), &live)) {
        ReleaseSRWLockExclusive(&guard);
        bool sent = transmit_frame(&sprint.scope, sprint.data, campaign_millis());
        AcquireSRWLockExclusive(&guard);
        if (!sent)
            ++flight.loss;
    }
    ReleaseSRWLockExclusive(&guard);
    for (unsigned j = 0; j < 160; j++) {
        AcquireSRWLockExclusive(&guard);
        const uint8_t *data;
        const TcScope *e = tc_front(q, &data);
        if (!e) {
            ReleaseSRWLockExclusive(&guard);
            return;
        }
        uint64_t now = campaign_millis();
        bool use = tc_usable(&flight.c, e, now);
        ReleaseSRWLockExclusive(&guard);
        bool ok = use && transmit_frame(e, data, now);
        AcquireSRWLockExclusive(&guard);
        if (!tc_finish(q, e, now, use, ok)) {
            ReleaseSRWLockExclusive(&guard);
            break;
        }
        if (!ok)
            ++flight.loss;
        ReleaseSRWLockExclusive(&guard);
    }
}

static bool locked_out(void) {
    return flight.s.gate > GATE_INACTIVE;
}

static void synchronize(uint64_t now) {
    Campaign *campaign = &flight.c;
    campaign->now = now;
    const TcFlow *flow = &link.flow;
    bool was = campaign->linked;
    const TlFlight *admission = &link.library.flight;
    bool admitted = !link.library.enabled
                    || (!link.library.cancel && admission->mate == link.peer.id
                        && tl_agreed(admission, flow->room));
    campaign->crew_present = admitted && tl_crew_present(admission, flow->room);
    campaign->campaign_id = admitted && admission->verified ? admission->card.id : (PointID){0};
    campaign->linked = admitted && link.online && tc_alive(flow, now) && !locked_out();
    campaign->host = flow->host;
    campaign->showtime =
        campaign->linked ? tc_clock(&link.clock, flow->room, now, campaign->host) : (TcMoment){0};
    campaign->peer_epoch = flow->generation;
    campaign->peer_mission = flow->mission;
    campaign->peer_scene = flow->scene;
    uint64_t admitted_room = admitted ? flow->room : 0;
    if (campaign->room != admitted_room) {
        if (campaign->room)
            flight.exit_requested = true;
        campaign->room = admitted_room;
        flight.action = 0;
        flight.paired = false;
        if (campaign->room)
            report("link.room", campaign->mission, campaign->peer_mission, campaign->epoch);
    }
    if (was != campaign->linked)
        report("link.state", campaign->linked, campaign->mission, campaign->peer_mission);
    if (campaign->linked)
        flight.last_online = now;
    else if (flow->ended || !link.peer.id
             || (flight.last_online && now - flight.last_online > 14000))
        flight.exit_requested = true;
    player_room(campaign);
    player_target(campaign);
    if (!story_simulation(campaign))
        campaign->synced = false;
}

static void incident(const Campaign *campaign, uint32_t marker) {
    /* Prefer normal evidence during a burst. No allocation, disk or
       messaging in a snapshot. Retain the ordinary mark/ack regardless. */
    if (flight.written - flight.logged <= FLIGHT_POSTS - 2 * STORY_MARK_LIMIT) {
        story_mark(campaign, marker);
        if (flight.written - flight.logged
            <= FLIGHT_POSTS - STORY_MARK_LIMIT - 2 * (WORLD_MARK_LIMIT + 1)) {
            world_mark(campaign, marker);
            player_mark(campaign, marker);
        }
    }
}

static void incoming(const TcHead *header, const void *data) {
    AcquireSRWLockExclusive(&guard);
    synchronize(campaign_millis());
    Campaign *campaign = &flight.c;
    if (campaign->linked && campaign->room && campaign->peer_epoch == header->epoch
        && !header->term) {
        bool ok;
        /* Pose packets warm the interpolator during the departure handshake.
           No actions or world edits may cross the attempt barrier. */
        if (header->kind >= 96)
            ok = (header->kind != CP_POSE && !story_simulation(campaign))
                 || player_receive(campaign, header, data);
        else if (header->kind == POINT_KIND)
            ok = points_receive(campaign, data, header->bytes);
        else if (header->kind >= 64)
            ok = story_receive(campaign, header->kind, data, header->bytes);
        else if (header->kind >= 32)
            ok = !campaign->synced || !campaign->guest || campaign->mission != header->mission
                 || campaign->scene != header->scene
                 || world_receive_aged(campaign, header->kind, data, header->bytes,
                                       tc_age(&link.flow, header->sample_ms, campaign->now),
                                       header->sample_ms);
        else if (header->kind >= 16)
            ok = !story_simulation(campaign)
                 || assembly_receive(campaign, header->kind, data, header->bytes);
        else if (header->kind == TC_MARK || header->kind == TC_MARK_ACK) {
            ok = mark_receive(&marks, campaign, header, data);
            if (ok && header->kind == TC_MARK) {
                uint32_t id;
                memcpy(&id, data, sizeof id);
                incident(campaign, id);
            }
        } else if (header->kind == TC_FIELD)
            ok = !story_simulation(campaign) || field_receive(campaign, header, data);
        else
            ok = false;
        if (!ok && ((++flight.invalid & 63u) == 1))
            report("link.reject", header->kind, header->bytes, flight.invalid);
    }
    ReleaseSRWLockExclusive(&guard);
}
