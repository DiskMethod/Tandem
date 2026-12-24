/* Active weapon-bay state is a selector on the actor's separate runtime
   equipment, not a change to its initial assembly. Publish desired state,
   never a button or a toggle count. Late/repeated samples are idempotent. */
enum {
    LIVE_EQUIPMENT = 0x37d6070,
    WEAPON_TYPE = 0x3829510,
    ACT_TYPE = 0x37ff2d8,
    TUNE_TYPE = 0x38167d0,
    BAY_SCHEMA = 3,
    BAY_UNKNOWN = 255,
    BAY_REFRESH = 220,
    BAY_EXPIRE = 650,
    BAY_OS_LIVE = 1,
    BAY_OS_INACTIVE = 2,
    BAY_OS_FRESH = 1800
};

typedef struct {
    uint64_t from, to, tag;
    uint32_t sequence;
    uint16_t format;
    uint8_t active[2];
    uint32_t scene;
    uint8_t valid, fists, primary_os, reserved;
} BayFrame;

_Static_assert(sizeof(BayFrame) == 40 && offsetof(BayFrame, active) == 30, "bay framing");

typedef struct {
    uintptr_t actor, profile, gear, weapon, act;
    uint32_t choice[2];
    uint8_t deployed[4];
} Live;

static bool has_bay(const Build *build, unsigned side) {
    if (side > 1)
        return false;
    const Weapon *rack = weapon(build->part[10 + side]);
    return rack && (rack->mounts & (1u << side)) != 0;
}

static bool has_switch(const Build *build) {
    return has_bay(build, 0) || has_bay(build, 1);
}

static bool live(const Campaign *campaign, bool remote, Live *v) {
    if (!same_sortie(campaign) || !campaign->engine || !campaign->world || !campaign->synced
        || !campaign->state || campaign->state->gate != GATE_INACTIVE || !campaign->self
        || !campaign->read)
        return false;
    TandemRead read = campaign->read;
    uintptr_t modules;
    uint8_t retiring;
    if (remote) {
        const CandidateIdentity *guest = campaign->guest;
        const GuestSeat *seat = campaign->pin;
        uint32_t role;
        uint8_t local;
        if (!guest || !seat || guest->actor == campaign->self->actor || guest->data != seat->slot
            || guest->data_id != 1 || seat->slot == seat->primary
            || seat->actor != campaign->self->actor || guest->controller.shape != CONTROL_NUMBERED
            || guest->binding.kind != BIND_NUMBERED
            || !points_to(read, guest->actor, 8, guest->handle) || !GET(guest->actor, 0x90, role)
            || role != 1 || !GET(seat->slot, LOCAL, local) || local
            || !GET(seat->slot, EQ_LOCAL, local) || local)
            return false;
        v->actor = guest->actor;
        v->profile = seat->slot;
    } else {
        if (!primary(campaign, &v->profile))
            return false;
        v->actor = campaign->self->actor;
    }
    return points_to(read, v->actor, 0, campaign->image + AC6_PLAYER_TYPE)
           && points_to(read, v->actor, 0x4700, v->profile) && GET(v->actor, 0x365, retiring)
           && !(retiring & 0x40) && pointer(read, v->actor, 0x320, &modules)
           && pointer(read, modules, 0x138, &v->weapon)
           && points_to(read, v->weapon, 0, campaign->image + WEAPON_TYPE)
           && points_to(read, v->weapon, 8, v->actor) && pointer(read, modules, 0x28, &v->act)
           && points_to(read, v->act, 0, campaign->image + ACT_TYPE)
           && points_to(read, v->act, 8, v->actor) && pointer(read, v->actor, 0x47e0, &v->gear)
           && v->gear != v->profile + 0x400
           && points_to(read, v->gear, 0, campaign->image + LIVE_EQUIPMENT)
           && GET(v->gear, 0xc, v->choice) && GET(v->weapon, 0x9010, v->deployed);
}

static bool arm_row(TandemRead read, uintptr_t active, int32_t expected, int32_t category) {
    uintptr_t row, action;
    uint8_t loaded, arm;
    int32_t id, variation, index, action_id;
    /* Check the active entry first. Its equipment ID and row are not a projectile. */
    return GET(active, 0, loaded) && loaded && GET(active, 12, id) && id == expected &&
           /* EquipParamWeapon has a 1556-byte stride, not a multiple of eight. */
           GET(active, 16, row) && valid(row) && !(row & 3) && GET(row, 4, variation)
           && variation == category && GET(row, 0x1b7, arm) && arm == 1 &&
           /* Resolve the weapon's attack action only if that action is loaded. */
           GET(row, 0x398, index) && index > 0 && GET(active, 0x3c, action_id) && action_id == index
           && GET(active, 0x40, action) && valid(action) && !(action & 3);
}

static bool arm_part(const Build *build, unsigned mount) {
    if (mount >= MOUNTS)
        return false;
    /* Variants can share a parameter row without sharing a mission identity. Both live mission IDs
     * must match. */
#if TD_GAMEPLAY == 1
    if (mount < 2 && build->part[8] == 60415500 && build->part[9] == 60415000)
        return true;
#endif
    const Weapon *w = weapon(part_reference(build->part[8 + mount]));
    return w && (w->mounts & (1u << (mount & 1))) != 0;
}

/* An arm's runtime bank is distinct from the bay selector. Even with a
   gun in bank zero, AC6 keeps the stock bare fist in bank one. Empty
   arms start on that bank. Never manufacture or equip a fist profile. */
static bool chamber_bank(TandemRead read, const Live *v, const Build *build, unsigned mount,
                         uint32_t *bank) {
    if (mount >= MOUNTS)
        return false;
    uintptr_t slot = v->weapon + 0x10 + 0x480 * mount;
    uint8_t which;
    uint32_t banks, again;
    int32_t physical;
    const Weapon *item = weapon(build->part[8 + mount]);
    if (!points_to(read, slot, 0, v->actor) || !GET(slot, 0x28, which) || which != mount
        || !GET(v->gear, 0xf4 + 4 * mount, physical) || physical != build->part[8 + mount]
        || !GET(slot, 0x260, banks) || banks < 1 || banks > 2 || !GET(slot, 0x264, *bank)
        || *bank >= banks || (*bank && !arm_row(read, slot + 0x158, UNARMED, UNARMED_VARIATION)))
        return false;
    if (physical < 0) {
        if (mount > 1 || *bank != 1)
            return false;
    } else if (!item || !arm_part(build, mount)
               || !arm_row(read, slot + 0x48, item->id, item->variation))
        return false;
    return GET(slot, 0x264, again) && again == *bank;
}

static bool chamber(TandemRead read, const Live *v, const Build *build, unsigned mount) {
    uint32_t bank;
    return chamber_bank(read, v, build, mount, &bank);
}

static bool deployed(const Campaign *campaign, const Live *v, const Build *build, unsigned side,
                     uint32_t *mount) {
    TandemRead read = campaign->read;
    if (side > 1 || v->choice[side] > 1)
        return false;
    unsigned index = side + 2 * v->choice[side];
    if (index >= MOUNTS || v->deployed[side] != index || !chamber(read, v, build, index))
        return false;
    if (has_bay(build, side)
        && (v->deployed[side + 2] != (index ^ 2u) || !chamber(read, v, build, index ^ 2u)))
        return false;
    uint32_t choice;
    uint8_t current;
    if (!GET(v->gear, 0xc + 4 * side, choice) || choice != v->choice[side]
        || !GET(v->weapon, 0x9010 + side, current) || current != index
        || !points_to(read, v->actor, 0x47e0, v->gear))
        return false;
    *mount = index;
    return true;
}

bool assembly_active(const Campaign *campaign, bool remote, unsigned side, uint32_t *mount) {
    const Build *build = selected(campaign, remote);
    Live view;
    return build && mount && side <= 1 && live(campaign, remote, &view)
           && deployed(campaign, &view, build, side, mount);
}

bool assembly_behavior(const Campaign *campaign, bool remote, unsigned mount, int32_t behavior) {
    const Build *build = selected(campaign, remote);
    if (!build || mount >= MOUNTS)
        return false;
    if (has_bay(build, mount & 1u)) {
        uint32_t active;
        if (!assembly_active(campaign, remote, mount & 1u, &active))
            return false;
        if (mount >= 2 && active != mount)
            return false;
        mount = active;
    }
    if (campaign->guest && arm_part(build, mount)) {
        Live actor;
        uint32_t bank;
        if (!live(campaign, remote, &actor)
            || !chamber_bank(campaign->read, &actor, build, mount, &bank) || bank)
            return false;
    }
    return matches(build->part[8 + mount], behavior);
}

static int32_t compare_levels(const Campaign *campaign, const Live *v, const Build *build);

static bool has_attack_ranks(const Build *build) {
    return build->os[0] || build->os[1] || build->os[2] || build->os[3] || build->os[4];
}

/* A special story profile may have no live tuning component on the
   owner's machine even if the surrogate has a copied, complete OS table.
   An earned rank is not authority to override that local restriction.
   Report eligibility only. No amount, hit or modifier is received. */
static uint8_t pilot_os(const Campaign *campaign, const Live *v) {
    if (campaign->host || !has_attack_ranks(&pair.local))
        return 0;
    Bay *b = &pair.bay;
    if (!b->checked_os || b->last_scene != campaign->scene || campaign->now < b->checked_os
        || campaign->now - b->checked_os >= BAY_REFRESH) {
        TandemRead read = campaign->read;
        uintptr_t special, flow;
        uint8_t enabled;
        bool active = GET(v->profile, 0x1410, special) && !special
                      && GET(campaign->image, AC6_FLOW_RVA, flow) && GET(flow, 0xceb, enabled)
                      && enabled && compare_levels(campaign, v, &pair.local) == 0;
        b->local_os = active ? BAY_OS_LIVE : BAY_OS_INACTIVE;
        b->checked_os = campaign->now;
    }
    return b->local_os;
}

static bool receive_bay(const Campaign *campaign, const void *data, size_t n) {
    if (!data || n != sizeof(BayFrame) || !same_sortie(campaign) || !pair.remote)
        return false;
    BayFrame f;
    memcpy(&f, data, sizeof(f));
    if (f.format != BAY_SCHEMA || f.from != pair.peer_epoch || f.to != pair.epoch || f.reserved
        || f.scene != campaign->scene || f.scene != campaign->peer_scene || (f.valid & 0xf0)
        || (f.fists & ~f.valid) || (!f.valid && !has_switch(&pair.peer) && !f.primary_os)
        || (f.primary_os
            && (!campaign->host || !has_attack_ranks(&pair.peer) || f.primary_os > BAY_OS_INACTIVE))
        || f.tag != pair.rx.tag || !f.sequence || f.sequence <= pair.bay.incoming)
        return false;
    for (unsigned i = 0; i < MOUNTS; ++i)
        if ((f.valid & (1u << i)) && !arm_part(&pair.peer, i))
            return false;
    for (unsigned side = 0; side < 2; ++side) {
        unsigned mount = f.active[side];
        if (mount == BAY_UNKNOWN)
            continue;
        if (!has_bay(&pair.peer, side) || (mount != side && mount != side + 2))
            return false;
    }
    pair.bay.incoming = f.sequence;
    pair.bay.primary_os = f.primary_os;
    pair.bay.valid = f.valid;
    pair.bay.fists = f.fists;
    pair.bay.scene = f.scene;
    memcpy(pair.bay.active, f.active, 2);
    pair.bay.received = campaign->now;
    return true;
}

static void send_bay(const Campaign *campaign, const Live *self) {
    Bay *b = &pair.bay;
    if (!campaign->send || b->serial == UINT32_MAX)
        return;
    BayFrame f = {pair.epoch,
                  pair.peer_epoch,
                  pair.tx.tag,
                  b->serial + 1,
                  BAY_SCHEMA,
                  {BAY_UNKNOWN, BAY_UNKNOWN},
                  campaign->scene,
                  0,
                  0,
                  pilot_os(campaign, self),
                  0};
    for (unsigned i = 0; i < MOUNTS; ++i) {
        uint32_t bank;
        if (arm_part(&pair.local, i) && chamber_bank(campaign->read, self, &pair.local, i, &bank)) {
            f.valid |= (uint8_t)(1u << i);
            f.fists |= (uint8_t)(bank << i);
        }
    }
    if (!f.primary_os && !has_switch(&pair.local) && (!f.valid || (!b->serial && !f.fists)))
        return;
    for (unsigned side = 0; side < 2; ++side) {
        uint32_t mount;
        if (has_bay(&pair.local, side) && deployed(campaign, self, &pair.local, side, &mount))
            f.active[side] = (uint8_t)mount;
    }
    if (b->sent && b->last_scene == f.scene && campaign->now - b->sent < BAY_REFRESH
        && b->last_valid == f.valid && b->last_fists == f.fists && b->last_os == f.primary_os
        && !memcmp(b->last, f.active, 2))
        return;
    if (campaign->send(BUILD_BAY, &f, sizeof(f), false)) {
        b->serial = f.sequence;
        b->sent = campaign->now;
        b->last_scene = f.scene;
        b->last_valid = f.valid;
        b->last_fists = f.fists;
        b->last_os = f.primary_os;
        memcpy(b->last, f.active, 2);
    }
}

static void switch_bay(const Campaign *campaign, unsigned side) {
    Bay *b = &pair.bay;
    unsigned requested = b->active[side];
    if (requested == BAY_UNKNOWN || !has_bay(&pair.peer, side)
        || (b->attempt[side] && campaign->now - b->attempt[side] < 160))
        return;
    Live other, self, confirm;
    uint32_t actual, again;
    if (!live(campaign, true, &other) || !deployed(campaign, &other, &pair.peer, side, &actual)
        || actual == requested || (actual ^ 2u) != requested)
        return;
    if (!live(campaign, false, &self) || self.gear == other.gear || self.weapon == other.weapon
        || self.act == other.act || other.gear == self.profile + 0x400)
        return;
    TandemRead read = campaign->read;
    uint8_t pending;
    Native api;
    /* Let AC6 handle the slot change, display and part animation together. Do not override a local
     * swap already in progress. */
    if (!GET(other.weapon, 0x9030 + actual, pending) || pending
        || !guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)
        || !bind_native(campaign, &api) || api.next(other.weapon, (uint8_t)actual) != requested
        || !live(campaign, true, &confirm) || confirm.actor != other.actor
        || confirm.weapon != other.weapon || confirm.gear != other.gear
        || !deployed(campaign, &confirm, &pair.peer, side, &again) || again != actual)
        return;
    b->attempt[side] = campaign->now;
    api.change(other.weapon, (uint8_t)actual);
    bool ok = guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)
              && assembly_active(campaign, true, side, &again) && again == requested;
    if (campaign->report)
        campaign->report(ok ? "assembly-swap" : "assembly-swap-wait", side, actual, requested);
}

/* A remote arm changes banks through a pending transition, not a local purge. Repeated messages
 * must never toggle it twice. */
static bool sync_banks(const Campaign *campaign, const Live *other) {
    Bay *b = &pair.bay;
    TandemRead read = campaign->read;
    bool waiting = false;
    for (unsigned i = 0; i < MOUNTS; ++i) {
        if (!(b->valid & (1u << i)) || !arm_part(&pair.peer, i))
            continue;
        uint32_t bank, count, again;
        uintptr_t slot = other->weapon + 0x10 + i * 0x480;
        uint8_t pending;
        if (!chamber_bank(read, other, &pair.peer, i, &bank) || !GET(slot, 0x26f, pending))
            continue;
        if (pending) {
            waiting = true;
            continue;
        }
        uint32_t desired = (b->fists >> i) & 1u;
        if (bank == desired || (b->bank_attempt[i] && campaign->now - b->bank_attempt[i] < 180))
            continue;
        Live check;
        Native api;
        if (!GET(slot, 0x260, count) || count != 2
            || !arm_row(read, slot + 0x158, UNARMED, UNARMED_VARIATION)
            || !guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)
            || !bind_native(campaign, &api) || !live(campaign, true, &check)
            || check.actor != other->actor || check.weapon != other->weapon
            || check.gear != other->gear || !chamber_bank(read, &check, &pair.peer, i, &again)
            || again != bank || !GET(slot, 0x26f, pending) || pending)
            continue;
        b->bank_attempt[i] = campaign->now;
        api.bank(slot);
        waiting = true;
        if (campaign->report)
            campaign->report("assembly-fist", campaign->mission, i, desired);
    }
    return waiting;
}

static int64_t compare_deployment(TandemRead read, const Live *v, const Build *build) {
    int32_t ids[27];
    if (!GET(v->gear, 0xf4, ids))
        return -1;
    int64_t mismatch = 0;
    for (unsigned i = 0; i < PARTS; ++i)
        if (ids[slots[i]] != build->part[i])
            mismatch |= INT64_C(1) << i;
    return mismatch;
}

/* Only an active tuning module bound to this profile's own OS storage is valid. The game still
 * applies its own role checks. */
static int32_t compare_levels(const Campaign *campaign, const Live *v, const Build *build) {
    TandemRead read = campaign->read;
    uintptr_t special, levels, modules, module;
    uint8_t current[LEVELS];
    if (!GET(v->profile, 0x1410, special) || !GET(v->profile, TUNING, levels)
        || !pointer(read, v->actor, 0x320, &modules) || !GET(modules, 0x228, module))
        return -1;
    if (!module)
        return special ? -2 : -3;
    if (!points_to(read, module, 0, campaign->image + TUNE_TYPE)
        || !points_to(read, module, 8, v->actor) || !points_to(read, module, 0x10, levels))
        return -4;
    if (!get_levels(read, levels, current) || !points_to(read, v->actor, 0x4700, v->profile)
        || !points_to(read, modules, 0x228, module) || !points_to(read, v->profile, TUNING, levels))
        return -1;
    int32_t mismatch = 0;
    for (unsigned i = 0; i < LEVELS; ++i)
        if (current[i] != build->os[i])
            mismatch |= 1 << i;
    return mismatch;
}

static void sync_bay(const Campaign *campaign, const Live *self, const Live *other) {
    Bay *bay = &pair.bay;
    if (!bay->inspected) {
        int64_t own = compare_deployment(campaign->read, self, &pair.local);
        int64_t guest = compare_deployment(campaign->read, other, &pair.peer);
        if (own >= 0 && guest >= 0) {
            if (campaign->report)
                campaign->report("assembly-runtime", campaign->mission, own, guest);
            bay->inspected = true;
        }
    }
    if (campaign->report && (!bay->tune_at || campaign->now - bay->tune_at >= 1000)) {
        int32_t values[] = {compare_levels(campaign, self, &pair.local),
                            compare_levels(campaign, other, &pair.peer)};
        if (!bay->tune_at || memcmp(values, bay->levels, sizeof(values)))
            campaign->report("assembly-levels", campaign->mission, values[0], values[1]);
        memcpy(bay->levels, values, sizeof(values));
        bay->tune_at = campaign->now;
    }
    send_bay(campaign, self);
    if (!bay->incoming || bay->scene != campaign->scene
        || campaign->now - bay->received > BAY_EXPIRE || sync_banks(campaign, other))
        return;
    for (unsigned side = 0; side < 2; ++side)
        switch_bay(campaign, side);
}
