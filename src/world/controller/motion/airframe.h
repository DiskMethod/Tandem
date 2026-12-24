#ifndef TANDEM_STATION_AIRFRAME_H
#define TANDEM_STATION_AIRFRAME_H

/* AC is a body class, not an ownership decision. The 40 reserved AI profiles must not be identified
 * as human pilots. */
enum { OQ_ACTIVE = 1, OQ_SELECTOR = 0xb6c330, OQ_EARLY = 0xb73040, OQ_LATE = 0xb73090 };

static inline bool oq_reserved(TandemRead read, uintptr_t actor) {
    uintptr_t profile, again, table;
    uint32_t number;
    uint8_t ac;
    return actor && GET(actor, 0, table) && table == w_image + AC6_PLAYER_TYPE
           && GET(actor, 0x3b2, ac) && ac == 1 && GET(actor, 0x4700, profile) && valid(profile)
           && GET(profile, 8, number) && number >= 10000000 && number < 10000040
           && GET(actor, 0x4700, again) && again == profile;
}

static bool oq_map(TandemRead read, const WRef *actor_ref) {
    if (actor_ref->ac != 1 || !actor_ref->handle || !actor_ref->command || !actor_ref->slot
        || !actor_ref->data || !actor_ref->number || actor_ref->number >= 100000000
        || actor_ref->map >= W_MAPS || actor_ref->index >= w_maps[actor_ref->map].count
        || !oq_reserved(read, actor_ref->actor))
        return false;
    unsigned i = w_maps[actor_ref->map].first + actor_ref->index;
    WBindReport why = {0};
    WRef current = *actor_ref;
    uintptr_t planner, primary;
    /* Class comes from the resolved form, not the numeric stem of the
       authored label. Keep independent proof of the actual AI owner. */
    return i < W_MAX && w_slots[i] && or_ac(i) && w_model(i) == 0
           && w_origins[i].label == w_tag(8, w_maps[actor_ref->map].map, actor_ref->number, 0)
           && w_slots[i]
                  == w_key(w_maps[actor_ref->map].map, actor_ref->index, actor_ref->number,
                           actor_ref->kind)
           && GET(actor_ref->actor, 0x4710, planner) && planner == actor_ref->command
           && GET(actor_ref->actor, 0x3d0, primary) && primary == planner
           && w_ac_placement(read, &current, &why) && current.kind == actor_ref->kind
           && w_keep(actor_ref, read);
}

static bool oq_class(TandemRead read, const WRef *actor_ref) {
    if (actor_ref->ac)
        return oq_map(read, actor_ref);
    uintptr_t table;
    return GET(actor_ref->actor, 0, table) && table == w_image + ENEMY_TYPE;
}
#endif
