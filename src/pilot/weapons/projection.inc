/* Resolve the local target and spatial origin before reconstructing a release. */
static uint64_t participant(const Campaign *campaign, uint64_t id) {
    if (id == campaign->pin->local_handle)
        return CS_PILOT;
    if (id == campaign->guest->handle)
        return CS_PARTNER;
    uint64_t key = world_key(campaign, id);
    return key >= CS_NPC ? key : 0;
}

static bool location(const Campaign *campaign, uint64_t key, bool remote, int32_t mm[3]) {
    if (key >= CS_NPC)
        return world_position(campaign, key, mm);
    if (!key)
        return false;
    bool guest = (key == CS_PARTNER) != remote;
    memcpy(mm, guest ? campaign->state->candidate_xyz : campaign->state->xyz1000,
           sizeof(int32_t) * 3);
    return true;
}

/* Labels are relative to the sender. Opaque world/objective keys are
   already canonical and include the target's actual incarnation. */
static uint64_t other_seat(uint64_t key) {
    return key == CS_PILOT ? CS_PARTNER : key == CS_PARTNER ? CS_PILOT : key;
}

static bool down_target(const Campaign *campaign, uint64_t local) {
    return (local == CS_PILOT && campaign->down) || (local == CS_PARTNER && campaign->peer_down);
}

static uint64_t target_handle(const Campaign *campaign, uint64_t key) {
    uint64_t local = other_seat(key);
    if (down_target(campaign, local))
        return UINT64_MAX;
    if (local == CS_PARTNER)
        return campaign->guest->handle;
    if (local == CS_PILOT)
        return campaign->pin->local_handle;
    if (key < CS_NPC)
        return UINT64_MAX;
    uint64_t actor = world_handle(campaign, key);
    return actor == UINT64_MAX ? world_endpoint_handle(campaign, key) : actor;
}

static bool point(const Campaign *campaign, const LaunchView *view, CShot *shot) {
    TandemRead read = campaign->read;
    uintptr_t t = view->group + 0x5a0;
    uint8_t k;
    shot->bone = -1;
    if (!GET(t, 0, k) || k > 5)
        return false;
    if (!k)
        return true;
    shot->flags |= CS_AIM;
    shot->target_kind = k;
    uint64_t id;
    if (k < 4) {
        float joint[3];
        uintptr_t component;
        int32_t mm[3], bone;
        if (!GET(t, 8, id) || !GET(t, 0x10, component) || !GET(t, 0x20, joint)
            || !GET(t, 0x60, bone))
            return false;
        uint64_t key = participant(campaign, id);
        bool endpoint = !key;
        if (endpoint)
            key = world_aim_endpoint(campaign, id, mm);
        /* A fresh release must not give a disabled AC a new homing lock.
           Preserve the muzzle ray. Do not redirect an existing projectile
           towards the survivor or interfere with either game's collision. */
        if (down_target(campaign, key)) {
            key = 0;
            ++state.unlocked;
        }
        if (key && key != shot->actor && (endpoint || location(campaign, key, false, mm))) {
            shot->target = key;
            if (component)
                shot->flags |= CS_OFFSET;
            if (bone >= -1 && bone < 1000000)
                shot->bone = bone;
            if (!component && !cs_xyz(shot->joint, joint, NULL, 2000000.))
                return false;
            for (unsigned i = 0; i < 3; i++) {
                double pos = mm[i] - (double)campaign->center[i] * 1000.;
                if (!isfinite(pos) || fabs(pos) > 150000000)
                    return false;
                shot->aim[i] = (int32_t)llround(pos) + (i == 1 && !endpoint ? 4000 : 0);
            }
            return true;
        }
    } else {
        float free_point[3];
        uint32_t cell;
        if (GET(t, 0x64, free_point) && GET(t, 0x70, cell) && cell == campaign->scene
            && cs_xyz(shot->aim, free_point, NULL, 150000000.))
            return true;
    }
    /* An object that disappeared before observation cannot produce a
       live lock. Keep the verified muzzle direction instead of inventing
       a lock on an unrelated unit with the same local index. */
    for (unsigned j = 0; j < 3; j++) {
        double pos =
            shot->origin[j] + (double)shot->muzzle[j] + shot->front[j] * (600000. / 32767.);
        if (fabs(pos) > 150000000.)
            return false;
        shot->aim[j] = (int32_t)llround(pos);
    }
    shot->target_kind = CS_FREE;
    return true;
}

static bool shape(const Campaign *campaign, const LaunchView *view, uint64_t key, uint32_t series,
                  CShot *shot) {
    int32_t owner[3];
    if (!series || !location(campaign, key, false, owner) || !cs_axes(shot, view->pose)
        || view->node < 0 || view->node >= 100 || view->units < -1 || view->units > 255
        || view->lock < -6 || view->lock > 31 || view->which || view->attack != -1
        || view->alternate != -1)
        return false;
    shot->serial = state.tx + 1;
    shot->series = series;
    shot->actor = key;
    shot->behavior = view->behavior;
    shot->dummy = view->dummy;
    shot->match = cs_tag(view->behavior, view->bullet);
    shot->slot = view->hand;
    shot->hand = (int16_t)view->lock;
    shot->node = (int16_t)view->node;
    shot->port = (int16_t)view->units;
    shot->flags = (view->bits[0] ? CS_WEAPON : 0) | (view->bits[3] ? CS_EXTRA : 0);
    for (unsigned i = 0; i < 3; i++) {
        double base = owner[i] - 1000. * campaign->center[i];
        double offset = view->pose[4 * i + 3] * 1000. - owner[i];
        if (!isfinite(base) || fabs(base) > 200000000 || fabs(offset) > 4000000
            || fabsf(view->velocity[i]) > 3276.f)
            return false;
        shot->origin[i] = (int32_t)llround(base);
        shot->muzzle[i] = (int32_t)llround(offset);
        shot->inherit[i] = (int16_t)lround(view->velocity[i] * 10.);
        if (i < 2) {
            float value;
            memcpy(&value, view->part + i, 4);
            if (!isfinite(value) || fabsf(value) > 32.766f)
                return false;
            shot->part[i] = (int16_t)lround(value * 1000.);
        }
    }
    if (!point(campaign, view, shot) || !cs_valid(shot))
        return false;
    if (key == CS_PILOT && !cs_loadout(campaign, false, shot))
        return false;
    LaunchPermit permit;
    uintptr_t actor;
    uint64_t local;
    return cs_permit(campaign, shot, key >= CS_NPC && !campaign->host, &permit, &actor, &local)
           && permit.projectile == view->bullet && view->owner == local;
}

/* Match the whole instance key including lifetime bits. A recycled index
   is a new release. A shrinking group, repeated poll or an ordinary pellet
   in the same shotgun packet is not. */
static int additions(TandemRead read, uintptr_t group, uint32_t serial, uint64_t owner,
                     LaunchMembers *observed) {
    uint32_t count, again;
    uint64_t *keys = observed->ids, copy[CR_MEMBERS], key, who;
    if (!cr_keys(read, group, observed))
        return -1;
    if (!(count = observed->count))
        return 0;
    int fresh = 0;
    for (unsigned j = 0; j < count; j++) {
        unsigned ix = (unsigned)(keys[j] & CS_KEY_BITS);
        if (ix >= CAP_GROUPS || !GET(state.pool, SHOT_BYTES * ix + 8, key) || key != keys[j])
            return -1;
        const Witness *mark = &state.witnessed[ix];
        if (!mark->seen || mark->key != key || mark->who != owner || mark->group != serial)
            ++fresh;
    }
    if (!fresh)
        return 0;
    if (!GET(group, 0x418, again) || again != serial || !GET(group, 0x420, again) || again != count
        || !field(read, group, 0x18, copy, count * 8) || memcmp(keys, copy, count * 8)
        || !GET(group, 0x490, who) || who != owner)
        return -1;
    for (unsigned j = 0; j < count; j++) {
        Witness *mark = &state.witnessed[keys[j] & CS_KEY_BITS];
        *mark = (Witness){keys[j], owner, serial, true};
    }
    return fresh;
}

/* During a new survey, a group may temporarily have unreadable members.
   Withhold that specific lifetime until a complete list can establish
   its baseline. A different rack or replacement can proceed normally. */
static bool new_group(TandemRead read, uintptr_t group, uint32_t code, uint64_t who,
                      LaunchMembers *seen, bool first, bool *whole) {
    unsigned slot = code & CS_KEY_BITS;
    if (slot == 0x3ffe)
        slot = CAP_GROUPS;
    else if (slot >= CAP_GROUPS)
        return false;
    int added = group_identity(read, state.manager, group, code)
                    ? additions(read, group, code, who, seen)
                    : -1;
    if (added < 0) {
        if (first)
            state.uncertain[slot] = code + 1;
        return false;
    }
    bool survey = first || state.uncertain[slot] == code + 1;
    state.uncertain[slot] = 0;
    *whole = added > 0 && (unsigned)added == seen->count;
    return added > 0 && !survey;
}
