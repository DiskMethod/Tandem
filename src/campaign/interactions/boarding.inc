/* Unlike a shared switch, a lift or pad must run a local script in both
   games. Only living pilots have to stand on the device. A spectator's
   copy has to acknowledge the actual trip, not merely the request. */
/* Timings refer to the local monotonic clock. A permit is deliberately
   shorter than the stale-peer window; a missed callback must poll again. */
enum {
    LIFT_PEER_MS = 300,
    PAD_PEER_MS = 500,
    LIFT_POLL_MS = 350,
    PAD_POLL_MS = 650,
    LIFT_DWELL_MS = 150,
    LIFT_PERMIT_MS = 175,
    PAD_PERMIT_MS = 275,
    PAD_HANDOFF_MS = 950,
    BOARD_WAIT_MS = 1250,
    BOARD_ADVICE_MS = 10000
};

enum { CAR_UNKNOWN = 1, CAR_BELOW, CAR_ABOVE, CAR_OUTSIDE, CAR_INSIDE, CAR_WAIT_EVENT };

/* Tighten the spectator's streaming range only while the living pilot
   actually has the device and our local script has not come into view.
   This is not a boarding grant. */
bool story_waiting_for_passenger(const Campaign *campaign) {
    const Inputs *in = &story.input;
    unsigned site = in->active_ride;
    return site && site <= MAX_INPUTS && campaign && campaign->down && !campaign->peer_down
           && in->local == campaign->epoch && in->peer == campaign->peer_epoch
           && in->mission == campaign->mission && !in->released[site - 1]
           && story.peer.boarding_site == site && story.peer.boarding_stage == BOARDING_PRESENT
           && !story.me.boarding_stage && recent(campaign->now, story.rx, LIFT_PEER_MS)
           && in->passenger_since && campaign->now >= in->passenger_since
           && campaign->now - in->passenger_since >= BOARD_WAIT_MS && story_watch_live(campaign);
}

static unsigned cabin_position_check(const Campaign *campaign, const Area *area,
                                     const AssetCabin *cabin) {
    /* Local pilot coordinates only. A peer's rendered body, the fact
       the button is polling, and the pilot who pressed it are NOT
       interchangeable with independently being inside the car. */
    if (!campaign->engine || !campaign->world || !campaign->state || !campaign->state->positioned
        || campaign->state->gate != GATE_INACTIVE || campaign->scene != cabin->cell
        || area->mst != cabin->mst)
        return CAR_UNKNOWN;
    const int32_t *position = campaign->state->xyz1000;
    double x = (double)position[0] - 1000. * campaign->center[0] - cabin->x;
    double y = (double)position[1] - 1000. * campaign->center[1] - cabin->y;
    double z = (double)position[2] - 1000. * campaign->center[2] - cabin->z;
    if (!isfinite(x) || !isfinite(y) || !isfinite(z))
        return CAR_UNKNOWN;
    if (y < -3500.)
        return CAR_BELOW;
    if (y > 9500.)
        return CAR_ABOVE;
    return x * x + z * z <= (double)cabin->inside * cabin->inside ? CAR_INSIDE : CAR_OUTSIDE;
}

static void boarding_receipt(const Campaign *campaign, const InputRule *rule, unsigned i) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me;
    if (inputs->released[i] || inputs->active_ride != boarding_site_id(i))
        return;
    inputs->released[i] = true;
    local->boarding_stage = BOARDING_DEPARTED;
    local->boarding_site = inputs->active_ride;
    atomic_store(&bridge.permit[i], 0);
    atomic_store(&bridge.cross_before[i], 0);
    trace(campaign, "story.depart", local->live, rule->event, local->down);
    story.urgent = true;
}

static void boarding_tick(const Campaign *campaign, const Area *area, const InputRule *rule,
                          unsigned input_index, bool used) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t now = campaign->now, token = inputs->token;
    const LiftGate *door = story_lift(rule);
    const AssetCabin *car = story_cabin(rule);
    bool lift = door || rule->kind == MAP_RIDE || car;
    const unsigned site = boarding_site_id(input_index);
    if (door && !inputs->lock_seen && atomic_load(&bridge.lock_held) == token) {
        inputs->lock_seen = true;
        trace(campaign, "story.lift", local->live, door->lock, 1);
    }
    if (door && !inputs->lock_used && atomic_load(&bridge.lock_passed) == token) {
        inputs->lock_used = true;
        trace(campaign, "story.lift", local->live, door->lock, 2);
    }
    if (used)
        boarding_receipt(campaign, rule, input_index);
    if (inputs->released[input_index])
        return; /* keep the receipt for a slower copy, never repeat */
    if (!local->hit[input_index] && !peer->hit[input_index])
        return;
    if (inputs->active_ride != site) {
        /* A previous arrival receipt isn't occupancy or a lease for
           a later journey. Keep it until the new site has a real press. */
        if (inputs->active_ride && !inputs->released[inputs->active_ride - 1])
            return;
        inputs->active_ride = (uint16_t)(site);
        inputs->board_since = now;
        inputs->aboard = inputs->board_ack = inputs->board_grant = 0;
        inputs->passenger_since = 0;
        inputs->cabin_at = inputs->cabin_note = inputs->boarding_note = 0;
    }
    bool partner_update_recent = recent(now, story.rx, lift ? LIFT_PEER_MS : PAD_PEER_MS);
    bool partner_at_site = peer->boarding_site == site && peer->boarding_stage != BOARDING_ABSENT
                           && partner_update_recent;
    bool confirmed_last_tick =
        local->boarding_site == site && local->boarding_stage == BOARDING_BOTH_PRESENT;
    bool passenger = local->down && campaign->down && !peer->down;
    bool alive = !local->down && !campaign->down;
    bool peer_out = peer->down || campaign->peer_down;
    bool can_pair = (alive || (passenger && !peer_out)) && !local->pause && !peer->pause;
    bool partner_ready = partner_at_site && boarding_partner_ready(peer->boarding_stage, peer_out);
    unsigned window = lift ? LIFT_POLL_MS : PAD_POLL_MS;
    /* The callback and worker can run on opposite sides of a pause.
       Check both its attempt token (via gauge) and the actual poll time. */
    bool polling = recent(now, inputs->gauge.seen[input_index], window)
                   && recent(callback_now(), atomic_load(&bridge.inside_at[input_index]), window);
    /* The game may start the film (and stop publishing flight poses)
       on the first side between our ready ACK and consuming it here.
       Hold only an already bilateral grant, never a one-sided request. */
    if (!lift && can_pair && partner_ready && confirmed_last_tick && (!passenger || polling)
        && (recent(now, inputs->board_grant, PAD_HANDOFF_MS)
            || (peer->boarding_stage == BOARDING_DEPARTED
                && recent(now, inputs->board_ack, PAD_HANDOFF_MS)))) {
        if (!inputs->board_grant)
            inputs->board_grant = now;
        atomic_store(&bridge.cross_before[input_index], callback_now() + PAD_PERMIT_MS);
        atomic_store(&bridge.permit[input_index], token);
        return;
    }
    /* A lift callback may take the passenger out of normal control.
       A receipt cannot replace the survivor's own local cabin test. */
    bool received = peer_out && partner_at_site && peer->boarding_stage == BOARDING_DEPARTED;
    bool present = false;
    if (can_pair && !local->film && local->focus
        && ((!peer->film && peer->focus) || (lift && received))) {
        if (passenger)
            present = partner_at_site && polling;
        else if (car) {
            unsigned check = cabin_position_check(campaign, area, car);
            present = check == CAR_INSIDE;
            if (present && !polling)
                check = CAR_WAIT_EVENT;
            /* Record why a switch is waiting, never a raw pilot location.
               Neither the diagnostic nor a previous positive is a ticket. */
            if (check != inputs->cabin_note && !recent(now, inputs->cabin_at, LIFT_POLL_MS)) {
                inputs->cabin_at = now;
                inputs->cabin_note = (uint8_t)check;
                trace(campaign, "story.cabin", local->live, rule->event, check);
            }
        } else if (rule->kind == MAP_RIDE) {
            present = polling && cabin_reach(campaign, rule);
        } else if (polling && access_scene(campaign)) {
            Target target;
            present =
                read_target(campaign, area, rule, &target) && boarding_area(campaign, &target);
        }
    }
    if (lift) {
        /* A cabin is not a film. Never cache eligibility through an
           absence, short fly-through, stale pose, or a turn away from
           the switch. A watching KO needn't stream the living pilot's
           cell. Both sides must still have the real event in flight. */
        bool ready = present && polling && partner_update_recent
                     && (passenger || peer->down
                         || (campaign->synced && campaign->scene == campaign->peer_scene));
        if (!ready)
            inputs->aboard = 0;
        else if (!inputs->aboard)
            inputs->aboard = now;
        present = ready && !recent(now, inputs->aboard, LIFT_DWELL_MS);
    }
    /* Re-check occupancy on every tick. A late partner cannot use the
       early pilot's stale position after they have stepped out. */
    unsigned next = boarding_observe(present, partner_at_site);
    if (local->boarding_stage != next) {
        local->boarding_site = next ? (uint16_t)(site) : 0;
        local->boarding_stage = (uint8_t)next;
        trace(campaign, "story.pad", local->live, rule->event, next);
        story.urgent = true;
    }
    if (next == BOARDING_BOTH_PRESENT)
        inputs->board_ack = now;
    else
        inputs->board_ack = 0;
    bool depart =
        partner_ready && boarding_can_depart(next, peer->boarding_stage, lift, confirmed_last_tick);
    atomic_store(&bridge.cross_before[input_index],
                 depart ? callback_now() + (lift ? LIFT_PERMIT_MS : PAD_PERMIT_MS) : 0);
    /* State changes only. Distinguish an unloaded script from a grant
       that is waiting to be consumed, including on a spectator. */
    unsigned evidence = 1u | (unsigned)polling << 1 | (unsigned)partner_at_site << 2
                        | (unsigned)passenger << 3 | (unsigned)peer_out << 4
                        | (unsigned)depart << 5;
    if (evidence != inputs->boarding_note) {
        inputs->boarding_note = (uint8_t)evidence;
        trace(campaign, "story.board", local->live, rule->event, evidence);
    }
    bool waiting = can_pair && !local->film && !peer->film && !depart
                   && ((passenger && partner_at_site) || (peer_out && present));
    if (!waiting)
        inputs->passenger_since = 0;
    else if (!inputs->passenger_since)
        inputs->passenger_since = now;
    if (depart) {
        inputs->board_grant = now;
        atomic_store(&bridge.permit[input_index], token);
        return;
    }
    atomic_store(&bridge.permit[input_index], 0);
    inputs->board_grant = 0;
    if (!can_pair)
        return;
    if (waiting) {
        if (!recent(now, inputs->passenger_since, BOARD_WAIT_MS)) {
            bool stalled = !recent(now, inputs->passenger_since, BOARD_ADVICE_MS);
            story.cue = stalled ? CUE_STALLED_TRANSFER : CUE_WAIT_TRANSFER;
            say(stalled ? "Transfer stalled. Restart the mission together."
                        : "Waiting for both games to start the transfer.");
        }
        return;
    }
    if (!passenger && !peer->down && !local->down)
        story.cue = lift ? (present ? CUE_WAIT_LIFT : CUE_BOARD_LIFT)
                         : (present ? CUE_WAIT_PAD : CUE_BOARD_PAD);
    if (lift) {
        if (present)
            say("Lift on hold. Waiting for your wingmate to board.");
        else if (!passenger)
            say("Lift on hold. Move to the center of the platform.");
        return;
    }
    if (passenger)
        return;
    if (!recent(now, inputs->board_since, BOARD_ADVICE_MS)) {
        say("Board the pad together. If it stalls, choose the same restart in Mission.");
        return;
    }
    if (present)
        say("Waiting for your wingmate. Both pilots must be on the launch pad.");
    else
        inputs->waiting_gate = true;
}
