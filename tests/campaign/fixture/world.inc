bool world_encounter(const Campaign *c) {
    return c && encounter_ok;
}

bool world_event(const Campaign *c, uint32_t id) {
    return c && id && entity_ok;
}

void world_vital_watch(const Campaign *c, unsigned j, uint64_t occurrence, bool local, bool peer) {
    (void)c;
    (void)j;
    (void)occurrence;
    (void)local;
    (void)peer;
}

void world_component_watch(const Campaign *c, uint32_t id, uint16_t site) {
    (void)c;
    (void)id;
    (void)site;
}

static unsigned component_samples;

void world_component_sample(const Campaign *c, uint32_t id, uint16_t site, uint64_t observation) {
    assert(c && id && site && observation);
    component_samples++;
}

bool world_component_zero(const Campaign *c, uint32_t id) {
    (void)c;
    (void)id;
    return false;
}

static uint32_t test_controller[2];

uint32_t world_controller_life(const Campaign *c, uint32_t id) {
    return world_event(c, id) ? test_controller[!c->host] : 0;
}

static uint32_t test_ending[2];
static uint32_t test_dry[2];

bool world_zero_trail(const Campaign *c, uint32_t id, WorldTrail *trail) {
    uint32_t value = test_dry[!c->host];
    if (!value || !world_event(c, id) || (trail->sender && value != trail->sender))
        return false;
    trail->sender = value;
    return true;
}

uint32_t world_defeat_receipt(const Campaign *c, uint32_t id) {
    return world_event(c, id) ? test_ending[!c->host] : 0;
}

bool world_event_shield(const Campaign *c, uint32_t id) {
    return world_event(c, id) && shield_ok;
}

bool world_event_aligned(const Campaign *c, uint32_t id) {
    return world_event(c, id) && aligned_ok;
}

uint32_t world_aligned_life(const Campaign *c, uint32_t id) {
    return world_event_aligned(c, id) ? test_controller[!c->host] : 0;
}

bool world_alert(const Campaign *c, uint32_t id) {
    return id >= 5000 && world_event_aligned(c, id);
}

/* Local event interpreter and game-side adapter are separate CPU/world
   tests. This fixture feeds the production callback, wire and scheduler. */
#ifndef FORMATION_TEST
enum WOrderStatus world_order(const Campaign *c, const WOrder *o, WOrderOwner *owner,
                              const WOrderPermit *permit) {
    assert(c == &active->c && c->engine && owner && o->placement < TD_COUNT_W_SLOTS
           && o->subject >= 200);
    unsigned i = o->placement, state = active->wave_state[i];
    if (state != WO_DIFFERENT || !order_current(permit))
        return state ? (enum WOrderStatus)state : WO_MATCH;
    assert(active->wave_calls[i]++ == 0);
    if (!active->wave_ignore)
        active->wave_state[i] = WO_MATCH;
    return WO_SENT;
}
#endif
