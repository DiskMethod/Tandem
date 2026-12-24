/* Keep completed facts for delayed peers without allowing stale commands. */
static bool w_phase_subject(const Campaign *campaign, const WRoute *route, unsigned i,
                            uint32_t entity) {
    if (w_rule_index[i]) {
        const WPhaseRule *d = &w_phase_rules[w_rule_index[i] - 1];
        return d->mst == route->mst && d->entity == entity;
    }
    /* A specialized shield/phase profile deliberately isn't an entry in
       the generic rule table. Resolve its exact placement independently. */
    WRegistry reg = w_registry(campaign, w_slots[i]);
    return w_special(campaign, w_slots[i]) && reg.definition == w_track(i)->ref.definition
           && reg.local == (210000u + route->mst) * 10000u + entity;
}

/* A local terminal observation is NOT a send, shared victory or script
   advance. Pair it with the independently checked receiver by attempt,
   compact placement and sender lifetime; never log a pointer or pose. */
static void w_log_end(const Campaign *campaign, unsigned i, uint32_t life, bool named) {
    if (campaign->report && life
        && (named || w_bar(i) || w_driven[i] || w_rule_index[i] || w_special(campaign, w_slots[i])))
        campaign->report("npc.ending", i, life, named ? 2 : 1);
}

/* A joint hide/end needs an independently active local witness *within*
   W_VITAL_MS. The usual 700/1400 ms retransmits can never reach it.
   Move the same two chances inside that window, not the deadline out. */
static unsigned w_repeat_after(const WFrame *frame, unsigned sent) {
    return frame->flags & W_WITHDRAWN ? (sent ? 225 : 120) : (sent ? 1400 : 700);
}

static void w_archive(const Campaign *campaign, unsigned i, const WFrame *frame, bool delivered) {
    if (!(frame->flags & W_DEFEAT) || (frame->flags & W_HIDDEN) || frame->health
        || !w_frame_ok(frame))
        return;
    /* A terminal status can be authored AFTER the zero-AP transition.
       Open the sampling window once per lifetime, never on a replay. */
    if (!w_track(i)->terminal) {
        if (w_terminal_profile(campaign, frame->key))
            w_track(i)->post_ap = campaign->now;
        w_log_end(campaign, i, frame->lifetime, false);
    }
    w_track(i)->terminal = true;
    if (!atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire)) {
        w_terminal_credit(i, &w_track(i)->ref);
        atomic_flag_clear_explicit(&w_guard, memory_order_release);
    }
    unsigned revision = atomic_load_explicit(&w_revision, memory_order_acquire);
    for (unsigned j = 0; j < W_CUES; j++) {
        WTerminal *prior = ws.terminal + j;
        if (prior->index == i && prior->frame.lifetime == frame->lifetime
            && prior->revision == revision) {
            if (delivered && !prior->deliveries) {
                prior->deliveries = 1;
                prior->retry = campaign->now + w_repeat_after(&prior->frame, 0);
            }
            return;
        }
    }
    WTerminal *p = ws.terminal + (ws.finals++ % W_CUES);
    *p = (WTerminal){.frame = *frame,
                     .recorded = campaign->now,
                     .retry = delivered ? campaign->now + w_repeat_after(frame, 0) : 0,
                     .index = i,
                     .revision = revision,
                     .deliveries = delivered ? 1u : 0u};
    /* Archive the terminal, never a historical body transform as fresh.
       In particular, a late retry must not drag a wreck back to its hit. */
    p->frame.flags &= ~W_SETTLING;
    ws.archived++;
}

static void w_drain(const Campaign *campaign) {
    static WSignal cues[W_CUES];
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return;
    unsigned n = w_signals_in;
    w_signals_in = 0;
    memcpy(cues, w_signals, n * sizeof(*cues));
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    const unsigned rev = atomic_load_explicit(&w_revision, memory_order_acquire);
    uint64_t now = w_clock();
    for (unsigned j = 0; j < n; j++) {
        WSignal *p = cues + j;
        if (p->index >= W_MAX || p->revision != rev || !w_recent(now, p->at, W_AUTH_MS))
            continue;
        WTrack *track = w_track(p->index);
        if (!track->ref.actor || track->ref.actor != p->observed.seat.actor
            || track->ref.handle != p->handle)
            continue;
        track->rush = true;
        const WProxy *endpoint = w_proxy(p->index);
        if (endpoint) {
            if (p->observed.ap.current)
                w_shell_pressure(campaign, p->index, p->pilots);
            w_goal_end(campaign, endpoint, &p->observed);
            continue;
        }
        WFrame frame;
        if (!p->observed.ap.current && (p->observed.ended & 7)
            && w_frame(campaign, p->index, p->observed, &frame))
            w_archive(campaign, p->index, &frame, false);
        else if (p->observed.ap.current)
            w_contact_pressure(campaign, p->index, p->pilots);
    }
}

/* Two bounded repeats allow a wing that was still materializing the same
   stock placement to consume the reliable edge. An empty seat is not
   evidence of death: only a previously observed terminal result enters
   this list. Drop on changed actors, respawn, unload or revoked lease. */
static bool w_same_ending(const Campaign *campaign, const WTerminal *p, unsigned revision) {
    if (!p->frame.lifetime || p->revision != revision || p->index >= W_MAX)
        return false;
    const WTrack *track = w_track(p->index);
    if (!track->terminal || track->life != p->frame.lifetime)
        return false;
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    for (unsigned k = 0; k < ws.count; k++) {
        const WArea *area = &ws.areas[k];
        if (area->map != actor_ref->map || area->slots + actor_ref->index * 16u != actor_ref->slot)
            continue;
        uintptr_t occupant, owner;
        uint64_t id;
        uint32_t hp;
        uint8_t ended;
        if (!w_area_same(campaign->image, read, &ws.index, area)
            || !GET(actor_ref->slot, 0, occupant))
            return false;
        return !occupant
               || (occupant == actor_ref->actor && GET(occupant, 8, id) && id == actor_ref->handle
                   && GET(occupant, 0x366, ended) && (ended & 7) && GET(actor_ref->data, 8, owner)
                   && owner == occupant && GET(actor_ref->data, 0x278, hp) && hp == 0);
    }
    return false;
}

static bool w_retained(const Campaign *campaign, const WTerminal *p, unsigned revision) {
    return w_recent(campaign->now, p->recorded, 4200) && w_same_ending(campaign, p, revision);
}

static int w_end_index(const Campaign *campaign, uint32_t entity) {
    if (!campaign || !campaign->engine || !campaign->world || !campaign->synced || entity < 200
        || entity >= 5000)
        return -1;
    const WArea *area = w_event_area(campaign);
    const WSubject *subject = area ? w_subject(w_route(campaign->mission), entity) : NULL;
    if (!subject || !subject->named || subject->count != 1)
        return -1;
    unsigned i = w_members[subject->first];
    const WMap *map = w_maps + area->map;
    const WTrack *track = w_track(i);
    if (!track->ref.actor || track->ref.map != area->map || i < map->first
        || i - map->first >= map->count || track->ref.slot != area->slots + 16u * (i - map->first))
        return -1;
    return (int)i;
}
