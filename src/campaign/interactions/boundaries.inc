/* Distinguish a thin crossing from a broad zone that must stay occupied. */
/* A very thin upright gate is not the arena. The poll goes false on
   BOTH sides. Learn the direction on entry, then keep the first
   pilot ready after a traversal, not after a touch and retreat.
   Work relative to first local contact: no map translation, clock
   synchronization or client-supplied position is needed. No crossing
   from motion alone, extrapolation, a missing poll or a stale actor. */
static bool strip_tick(const Campaign *campaign, const Area *area, unsigned input_index,
                       bool polling, bool inside) {
    for (unsigned k = 0; k < N_PASSAGES; k++) {
        const GateStrip *strip = &gate_strips[k];
        if (strip->mst != area->mst || strip->slot != input_index
            || strip->region != sensors[area->input + input_index].object)
            continue;
        StripTrack *track = &story.input.passage[k];
        if (!polling || !campaign->world || !campaign->state || !campaign->state->positioned
            || !campaign->scene || campaign->scene == UINT32_MAX || campaign->down
            || story.me.down) {
            *track = (StripTrack){0};
            return false;
        }
        double x = campaign->state->xyz1000[0] - 1000. * campaign->center[0];
        double z = campaign->state->xyz1000[2] - 1000. * campaign->center[2];
        if (!(fabs(x) <= 100000000. && fabs(z) <= 100000000.)) {
            *track = (StripTrack){0};
            return false;
        }
        double distance = x * strip->nx + z * strip->nz;
        if (campaign->scene != track->scene || !recent(campaign->now, track->at, 300)
            || fabs(distance - track->last) > 8000. + 600. * (campaign->now - track->at))
            *track = (StripTrack){.scene = campaign->scene, .last = distance};
        bool was = track->across;
        if (inside && !track->touched) {
            track->entry = distance;
            track->touched = true;
            if (!track->approach && fabs(distance - track->last) >= 40.)
                track->approach = distance > track->last ? 1 : -1;
        }
        if (inside && !track->approach && fabs(distance - track->entry) >= 400.)
            track->approach = distance > track->entry ? 1 : -1;
        if (!inside && track->touched) {
            /* The first positive can be a frame inside the strip. The
               native exit plus substantial progress distinguishes the
               far face from backing out or skimming the near edge. */
            track->across = track->approach * (distance - track->entry) >= strip->depth * .55;
            if (!track->across) {
                if (!was)
                    trace(campaign, "story.passage", story.me.live,
                          sensors[area->input + input_index].event, -1);
                track->touched = false;
                track->approach = 0;
            }
        }
        track->last = distance;
        track->at = campaign->now;
        if (was != track->across)
            trace(campaign, "story.passage", story.me.live,
                  sensors[area->input + input_index].event, track->across);
        return !inside && track->across;
    }
    return false;
}

/* Occupancy is a current local positive or a measured traversal of a
   thin gate. A spectator need not cross. Never store a withdrawn approach
   as a pass, change collision or move an AC on the partner's behalf. */
enum { CROSSING_POLL_MS = 275, CROSSING_PEER_MS = 475, CROSSING_PERMIT_MS = 220 };

static void boundary_tick(const Campaign *campaign, const Area *area, unsigned input_index) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me, *peer = &story.peer;
    const InputRule *rule = &sensors[area->input + input_index];
    uint64_t token = inputs->token, clock = callback_now();
    unsigned role = field_crossing(area, rule);
    bool active = false, inside = false;
    for (unsigned j = input_index; j < area->n_input; j++) {
        const InputRule *member = &sensors[area->input + j];
        if (!story_boundary(member) || member->event != rule->event || member->slot != rule->slot)
            break;
        bool polling = atomic_load(&bridge.watching[j]) == token
                       && recent(clock, atomic_load(&bridge.inside_at[j]), CROSSING_POLL_MS);
        bool contact = polling && atomic_load(&bridge.raised[j]) == token;
        bool across = role != FIRST_CROSSING && strip_tick(campaign, area, j, polling, contact);
        atomic_store(&bridge.traversed[j], across ? token : 0);
        if (!polling)
            continue;
        active = true;
        if (contact || across)
            inside = true;
    }
    bool peer_present = peer->hit[input_index] && recent(campaign->now, story.rx, CROSSING_PEER_MS);
    bool passenger = local->down && !peer->down && peer_present;
    bool ready = active && !(local->down && peer->down)
                 && ((!local->down && !campaign->down && inside) || passenger
                     || (role == FIRST_CROSSING && peer_present));
    bool used = atomic_load(&bridge.used[input_index]) == token;
    uint8_t next = used           ? CROSSING_RELEASED
                   : !ready       ? CROSSING_ABSENT
                   : peer_present ? CROSSING_BOTH_PRESENT
                                  : CROSSING_PRESENT;
    bool release = next == CROSSING_BOTH_PRESENT && peer->hit[input_index] >= CROSSING_BOTH_PRESENT
                   && local->hit[input_index] && !local->pause && !peer->pause && !local->film
                   && (!peer->film || peer->hit[input_index] == CROSSING_RELEASED);
    if (next != local->hit[input_index]) {
        local->hit[input_index] = next;
        story.urgent = true;
        trace(campaign, "story.boundary", local->live, rule->event, next);
    }
    atomic_store(&bridge.passenger[input_index], release && passenger ? token : 0);
    atomic_store(&bridge.cross_before[input_index], release ? clock + CROSSING_PERMIT_MS : 0);
    atomic_store(&bridge.permit[input_index], release ? token : 0);
    /* No hold banner over an open battlefield: there is no action to
       take. The independent physical marker still belongs to both ACs. */
    if (role != JOINT_FIELD || used || release || (!inside && !peer_present)
        || (local->down && peer->down))
        return;
    if (!local->down && !peer->down)
        story.cue = story_occupancy(rule) ? (inside ? CUE_WAIT_AREA : CUE_AREA)
                                          : (inside ? CUE_WAIT_ENTRANCE : CUE_ENTRANCE);
    if (local->down)
        say("AC disabled. Your wingmate can enter the next area.");
    else if (story_occupancy(rule))
        say(inside ? "Area reached. Waiting for your wingmate."
                   : "Catch up to your wingmate to start the next objective.");
    else if (inside)
        say("Hold inside the entrance. Waiting for your wingmate.");
    else
        say("Your wingmate is at the entrance. Move inside together.");
}
