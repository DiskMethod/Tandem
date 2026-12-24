/* Verify a physical release against its local chamber and equipped behavior. */
/* Resolve a banked local slot, not an inventory item. The 32 addressable local slots are not 32
 * permitted network inputs. */
static bool w_chamber(TandemRead read, const WRef *actor_ref, const LaunchPermit *p, unsigned lane,
                      bool exact_only) {
    if (!actor_ref->weapon || lane >= 32)
        return false;
    uintptr_t slot = actor_ref->weapon + 0x10 + 0x480u * lane, owner, live, row;
    uint32_t bank, again;
    int32_t behavior, projectile;
    uint8_t selector;
    if (!GET(slot, 0, owner) || owner != actor_ref->actor || !GET(slot, 0x28, selector)
        || selector != lane || !GET(slot, 0x264, bank) || bank > 1 || !GET(slot, 0x268, behavior)
        || !GET(slot, 0x14, projectile))
        return false;
    live = slot + 0x48 + 0x110 * bank;
    bool exact = behavior == p->behavior && projectile == p->projectile;
    if (!exact && (exact_only || !actor_ref->ac))
        return false;
    if (actor_ref->ac) {
        /* An AC action can select a behavior different from the mounted firearm's variation. */
        uint8_t loaded;
        uint32_t id, variation;
        if (!GET(live, 0, loaded) || loaded != 1 || !GET(live, 12, id) || !GET(live, 16, row)
            || !valid(row) || (row & 3) || !GET(row, 4, variation)
            || !w_template(5, id, variation, 0)
            || (!exact && !w_template(4, variation, (uint32_t)p->behavior, (uint32_t)p->projectile))
            || !GET(live, 16, owner) || owner != row)
            return false;
    } else if (!GET(live, 0x40, row) || !valid(row))
        return false; /* Selected behavior. */
    return GET(slot, 0x264, again) && again == bank && GET(slot, 0, owner)
           && owner == actor_ref->actor;
}

/* Active actor / behavior match or an exact in-process weapon credential.
   The player launch module separately resolves the local BehaviorParam,
   attack and bullet rows and owns geometry validation and native submission. */
static bool w_permit(TandemRead read, const WRef *actor_ref, const LaunchPermit *p) {
    if (p->behavior <= 0 || p->behavior >= 1000000000 || p->projectile <= 0
        || p->projectile >= 1000000000 || p->dummy < -1 || p->dummy > 999999 || p->node < -1
        || p->node > 255 || p->port < -1 || p->port > 255 || p->attack < -1
        || p->attack >= 1000000000 || p->which < 0 || p->which > 255 || p->alternate < -1
        || p->alternate >= 1000000000 || (p->hand >= 20 && p->hand != 255) || p->lock < -6
        || p->lock > 31 || p->reserved[0] || p->reserved[1] || p->reserved[2])
        return false;
    uint32_t variation;
    if (!actor_ref->ac && GET(actor_ref->param, 0x10, variation) && variation > 0
        && variation <= 99999
        && w_template(2, variation, (uint32_t)p->behavior, (uint32_t)p->projectile))
        return true;
    if (p->hand < 20 && w_chamber(read, actor_ref, p, p->hand, false))
        return true;
    if (p->lock >= 0 && (p->hand == 255 || p->lock != p->hand)
        && w_chamber(read, actor_ref, p, (unsigned)p->lock, p->hand != 255))
        return true;
    /* A release with no usable hand still needs an exact current chamber.
       A merely similar weapon from a roster or another actor cannot match. */
    if (p->hand == 255 && p->lock < 0)
        for (unsigned j = 0; j < 32; j++)
            if (w_chamber(read, actor_ref, p, j, true))
                return true;
    return false;
}

bool world_projectile(const Campaign *campaign, uint64_t key, const LaunchPermit *p,
                      uintptr_t *actor, uint64_t *handle) {
    if (!actor || !handle)
        return false;
    *actor = 0;
    *handle = UINT64_MAX;
    int i = w_participant(campaign, key, false);
    WLive live;
    if (!p || !w_lookup(campaign, i, &live))
        return false;
    const WRef *actor_ref = &w_track(i)->ref;
    if (!w_permit(campaign->read, actor_ref, p) || !w_current(campaign, (unsigned)i, &live)
        || !w_playing(&live))
        return false;
    *actor = actor_ref->actor;
    *handle = actor_ref->handle;
    return true;
}

/* The launch already passed w_permit. Is its local rack the reviewed
   multi-stage animation? Verify the same selected bank, part, variation
   and graph descriptor twice. Never request this row, guess a weapon
   from the target type or require its current frame to be a muzzle frame. */
static bool w_volley_rack(TandemRead read, const WRef *actor_ref, const LaunchPermit *p,
                          const TdVolley *volley, unsigned lane) {
    if (lane >= W_MOUNTS || !(volley->mounts & (1u << lane)) || !actor_ref->act
        || !actor_ref->weapon)
        return false;
    uintptr_t slot = actor_ref->weapon + 0x10 + lane * 0x480,
              part = actor_ref->act + 0x2700 + lane * 0x1340, row, again;
    uint32_t bank, check, id, family, authored, n, m;
    WGraph g, h;
    if (!GET(slot, 0x264, bank) || bank > 1)
        return false;
    uintptr_t selected = slot + 0x48 + 0x110 * bank;
    return GET(selected, 12, id) && id == volley->part && GET(selected, 16, row) && valid(row)
           && GET(row, 4, family) && family == volley->family &&
           /* An unlabelled search cannot borrow a compatible but
              unfired copy of this rack on the opposite side. Match
              w_permit's exactness for the lane actually selected. */
           w_chamber(read, actor_ref, p, lane, p->hand != lane && (p->hand != 255 || p->lock < 0))
           && w_graph(read, part, false, &g, &n) && n == volley->rows && volley->ordinal < n
           && GET(g.base, 96u + 160u * volley->ordinal, authored) && authored == volley->authored
           && w_graph(read, part, false, &h, &m) && m == n && h.base == g.base && h.head == g.head
           && GET(slot, 0x264, check) && check == bank && GET(selected, 16, again) && again == row
           && GET(selected, 12, id) && id == volley->part && w_keep(actor_ref, read);
}

enum WEmitter world_emitter(const Campaign *campaign, uint64_t key, uintptr_t actor, uint64_t owner,
                            const LaunchPermit *p) {
    int i = w_participant(campaign, key, false);
    if (i < 0 || !w_session(campaign))
        return WE_EXPIRED;
    const WRef *actor_ref = &w_track(i)->ref;
    if (!p || !actor || actor_ref->actor != actor || actor_ref->handle != owner
        || !w_keep(actor_ref, campaign->read))
        return WE_EXPIRED;
    if (!actor_ref->ac)
        return WE_ORDINARY;
    const TdVolley *volley = td_volley(p->behavior);
    if (!volley)
        return WE_AC;
    if (!w_owned(campaign->image, campaign->read, actor_ref->act, W_ACTION, actor_ref->actor))
        return WE_EXPIRED;
    for (unsigned lane = 0; lane < W_MOUNTS; lane++) {
        bool possible = p->hand == lane || p->lock == (int)lane || (p->hand == 255 && p->lock < 0);
        if (possible && w_volley_rack(campaign->read, actor_ref, p, volley, lane))
            return WE_VOLLEY;
    }
    return WE_AC;
}

uint64_t world_launch_revision(void) {
    if (!atomic_load_explicit(&w_live_lease, memory_order_acquire))
        return 0;
    return 1 + (uint64_t)atomic_load_explicit(&w_revision, memory_order_acquire);
}
