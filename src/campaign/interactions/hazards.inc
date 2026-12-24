#ifndef TANDEM_HAZARD_TICK_H
#define TANDEM_HAZARD_TICK_H

/* A guest reports an observed contact. Only the host publishes the
   union and only for a contact which this attempt has registered.
   Acknowledgement is an actual condition visit, not an AI activation. */
typedef struct {
    uint64_t room, from, to;
    uint32_t seq, trips, taken, scene;
    uint16_t mission, table;
    uint8_t role, reserved[3];
} TripReceipt;

_Static_assert(sizeof(TripReceipt) == 48 && TRIP_SITES < 32, "contact receipt");

static bool trip_live(const Campaign *campaign, const Area *area) {
    const Inputs *v = &story.input;
    return campaign && campaign->room && campaign->world && campaign->linked && campaign->synced
           && campaign->guest && v->token && bridge_area(v->token) == area && trip_count(area)
           && atomic_load(&bridge.active) == v->token && campaign->scene
           && campaign->scene == campaign->peer_scene && campaign->mission == v->mission
           && campaign->peer_mission == campaign->mission && v->local == campaign->epoch
           && v->peer == campaign->peer_epoch && story.me.room == campaign->room
           && story.peer.room == campaign->room && recent(campaign->now, story.rx, 550)
           && story_simulation(campaign);
}

static bool trip_receive(const Campaign *campaign, const void *data, size_t n) {
    if (!campaign || !data || n != sizeof(TripReceipt))
        return false;
    TripReceipt v;
    memcpy(&v, data, sizeof v);
    const Area *area = story_map(v.mission);
    uint32_t mask = (1u << trip_count(area)) - 1u;
    if (!mask || !v.seq || v.table != 1 || v.role != !campaign->host || v.reserved[0]
        || v.reserved[1] || v.reserved[2] || ((v.trips | v.taken) & ~mask))
        return false;
    if (v.room != campaign->room || v.from != campaign->peer_epoch || v.to != campaign->epoch
        || v.scene != campaign->scene || v.mission != campaign->mission
        || !trip_live(campaign, area))
        return true;
    TripWork *t = &story.input.traps;
    if (v.seq <= t->rx)
        return true;
    t->rx = v.seq;
    t->remote |= v.trips;
    t->ack |= v.taken & t->offered;
    return true;
}

static void trip_tick(const Campaign *campaign, const Area *area) {
    unsigned n = trip_count(area);
    if (!n || !campaign->engine || !trip_live(campaign, area))
        return;
    TripWork *t = &story.input.traps;
    uint64_t token = story.input.token;
    uint32_t before = t->returned, allowed = t->accepted, local = t->local;
    unsigned first = trip_spans[trip_span(area)].start;
    bool observer = campaign->down || story.me.down;
    bool two_down = observer && (campaign->peer_down || story.peer.down);
    bool hear =
        (!observer && !campaign->peer_down && !story.peer.down) || story_watch_live(campaign);
    for (unsigned j = 0; j < n; j++) {
        TripWatch *watch = bridge.trips + j;
        if (atomic_load(&watch->seen) != token)
            continue;
        uint32_t bit = 1u << j;
        if (atomic_load(&watch->local) == token && !(t->returned & bit) && !observer)
            t->local |= bit;
        if (!two_down && ((hear ? t->remote : 0u) | (campaign->host ? t->local : 0u)) & bit) {
            t->accepted |= bit;
            atomic_store(&watch->permit, token);
        } else
            atomic_store(&watch->permit, 0);
        if (atomic_load(&watch->returned) == token && !(t->returned & bit)) {
            t->returned |= bit;
            uint16_t group = trip_sites[first + j].alert;
            if (group && campaign->attention && ((t->local | t->accepted) & bit))
                campaign->attention(campaign, group, UINT16_MAX);
        }
    }
    if (campaign->report && (before != t->returned || local != t->local || allowed != t->accepted))
        campaign->report("story.contact", t->local, t->accepted, t->returned);
    uint32_t out = campaign->host ? t->accepted : t->local;
    uint32_t ack = t->returned & t->remote;
    bool changed = t->offered != out || t->answered != ack;
    if (!campaign->send || t->seq == UINT32_MAX
        || (!changed && (!(out & ~t->ack) || recent(campaign->now, t->tx, 480))))
        return;
    TripReceipt v = {.room = campaign->room,
                     .from = campaign->epoch,
                     .to = campaign->peer_epoch,
                     .seq = t->seq + 1,
                     .trips = out,
                     .taken = ack,
                     .scene = campaign->scene,
                     .mission = (uint16_t)campaign->mission,
                     .table = 1,
                     .role = campaign->host};
    if (campaign->send(TRIP_PACKET, &v, sizeof v, true)) {
        t->tx = campaign->now;
        t->seq = v.seq;
        t->offered = out;
        t->answered = ack;
    }
}
#endif
