#ifndef TANDEM_STORY_WING_ACCESS_H
#define TANDEM_STORY_WING_ACCESS_H

/* The game normally tests the primary pilot each frame. For an agreed partner activation, test the
 * locally seated second pilot against the same live Access object. Only the object's own update can
 * advance a requested hold. */
typedef struct {
    _Atomic(uint64_t) live, pilot, until, no_primary;
    _Atomic(uint64_t) active, target, guest, expires, grant, drive, through;
    _Atomic(uint32_t) script, id, entity;
    _Atomic(uint32_t) started, steps, ended, requested;
} AccessPartner;

static AccessPartner scan;

typedef struct {
    uintptr_t owner;
    int rate;
} AccessRate;

static _Thread_local AccessRate scoped_rate;

typedef struct {
    uintptr_t gauge;
    uint8_t previous, checked;
    AccessRate saved;
} BorrowedReach;

static const struct {
    uint32_t rva;
    uint64_t sig;
} access_code[] = {
    {0x1784870, UINT64_C(0x08518d48ff087983)}, /* command owner */
    {0x73fd30, UINT64_C(0x74d2854810518b48)},  /* active slot */
    {0xc12e24, UINT64_C(0xff018b4808498b48)},  /* f325 unavailable call */
    {0xc12e2e, UINT64_C(0x000001a0850fc084)},  /* return / skip registration */
    {0x8a80f0, UINT64_C(0x0fc9854808498b48)},  /* Access owner */
    {0x8a80f8, UINT64_C(0xc301b0ffe97c3385)},  /* null or active slot */
    {0x8a8100, UINT64_C(0x36aff7e920c18348)},  /* primary reach */
    {0x11aaf80, UINT64_C(0x83485718245c8948)}, /* actor shape */
    {0x158b690, UINT64_C(0x44280f043dca36e9)}, /* ActionButtonParam */
    {0x11ab810, UINT64_C(0xfc834104e9bc18e9)}, /* Access reach */
    {0x11acaa0, UINT64_C(0x4157565355c48b48)}, /* distance and orientation */
    {0x48aa20, UINT64_C(0x443b4c05bb0195e9)},  /* equipped profile value */
    {0x756ab3, UINT64_C(0x838b4800151688e8)}   /* reach callback */
};

static bool access_image(TandemRead read, uintptr_t image) {
    uint64_t value;
    for (unsigned i = 0; i < sizeof access_code / sizeof *access_code; i++)
        if (!GET(image, access_code[i].rva, value) || value != access_code[i].sig)
            return false;
    return true;
}

/* No retained actor addresses. The pinning owner supplies the handle
   only for a live seated partner. Reacquire it from AC6's player
   directory, including native bucket, slot and unlike primary handle. */
static uintptr_t live_wing(TandemRead read, uintptr_t image, uint64_t h) {
    uintptr_t manager, rows, dir, primary, actor, modules, physics;
    uint32_t key, count;
    uint8_t enabled;
    unsigned index = (unsigned)(h & 0xfffff);
    if (!index || index >= 9 || !GET(image, AC6_CHARS_RVA, manager))
        return 0;
    uintptr_t bucket = manager + 0x6538;
    if (!story_ptr(read, bucket, 0, image + AC6_PLAYER_BUCKET_TYPE) || !GET(bucket, 8, key)
        || key > 255 || !GET(bucket, 0x10, count) || count != 9 || !GET(bucket, 0x18, rows)
        || !valid(rows) || !GET(manager, 0xa588, dir) || !story_ptr(read, dir, key * 8u, bucket)
        || !GET(manager, 0xa5a0, primary) || !story_ptr(read, rows, 0, primary))
        return 0;
    uint64_t prefix = UINT64_C(0xffffffff10000000) | ((uint64_t)key << 20);
    if (h != (prefix | index) || !story_ptr(read, primary, 8, prefix)
        || !GET(rows, index * 16u, actor) || actor == primary
        || !story_ptr(read, actor, 0, image + AC6_PLAYER_TYPE) || !story_ptr(read, actor, 8, h)
        || !story_ptr(read, actor, 0x10, rows + index * 16u) || !GET(actor, 0x3b2, enabled)
        || !enabled || !GET(actor, 0x320, modules) || !GET(modules, 0x68, physics)
        || !story_ptr(read, physics, 0, image + AC6_PHYSICS_TYPE)
        || !story_ptr(read, physics, 8, actor) || !story_ptr(read, rows, index * 16u, actor)
        || !story_ptr(read, image, AC6_CHARS_RVA, manager))
        return 0;
    return actor;
}

/* Numbered pilots can report a zero tuning value. Use the local profile's OS entry 3010 with the
 * game's own level cap. */
static int scan_rate(TandemRead read, uintptr_t image, uintptr_t wing) {
    uintptr_t modules, tuning, profile, levels;
    uint32_t level;
    if (!GET(wing, 0x320, modules) || !GET(modules, 0x228, tuning)
        || !story_ptr(read, tuning, 0, image + 0x38167d0) || !story_ptr(read, tuning, 8, wing)
        || !GET(tuning, 0x10, levels) || !GET(wing, 0x4700, profile)
        || !story_ptr(read, profile, 0x1368, levels) || !GET(levels, 40, level) || !level
        || level > 2)
        return 0;
#ifdef STORY_TEST
    return (int)level * 50;
#else
    int amount = ((int (*)(uintptr_t, uint8_t))(image + 0x48aa20))(levels, 10);
    return amount == 50 || amount == 100 ? amount : 0;
#endif
}

#ifdef STORY_TEST
static bool wing_reach(TandemRead read, uintptr_t image, uintptr_t actor, uintptr_t wing,
                       uintptr_t gauge, uint32_t button_id);
#else
static bool wing_reach(TandemRead read, uintptr_t image, uintptr_t actor, uintptr_t wing,
                       uintptr_t gauge, uint32_t button_id) {
    uintptr_t owner, params;
    /* The physical-map 3:24 button uses an actor shape with zero
       offsets. Access interactions instead use their live gauge. */
    float offsets[3] = {0};
    if (!button_id || button_id > INT32_MAX || !GET(image, 0x4e179d8, owner) || !valid(owner)
        || !GET(image, 0x4e27300, params) || !valid(params)
        || ((uint8_t (*)(uintptr_t))(image + 0x73fd30))(actor)
        || (gauge && !GET(gauge, 0x50, offsets)))
        return false;
    for (unsigned i = 0; i < 3; i++)
        if (!isfinite(offsets[i]))
            return false;

    typedef struct {
        uintptr_t table;
        int32_t id, pad;
        uintptr_t data;
    } ButtonParam;

    ButtonParam row = {image + 0x386d3f0, -1, 0, 0};
    ((void (*)(ButtonParam *, uint32_t))(image + 0x158b690))(&row, button_id);
    if (!valid(row.data))
        return false;
    /* The active actor's shape also needs the owner's three spatial components. */
    _Alignas(16) uint8_t pilot[0x60] = {0}, other[0x60] = {0};
    typedef void (*Shape)(void *, uintptr_t);
    typedef uint8_t (*Reach)(const void *, const void *, const ButtonParam *, float, float, float);
    ((Shape)(image + 0x11aaf80))(pilot, wing);
    ((Shape)(image + 0x11aaf80))(other, actor);
    return ((Reach)(image + 0x11ab810))(pilot, other, &row, offsets[0], offsets[1], offsets[2])
           != 0;
}
#endif
static bool partner_eligible(TandemRead read, uintptr_t image, uint64_t token, uintptr_t actor,
                             uint64_t handle, uintptr_t gauge, uint32_t id, uint64_t now,
                             uint64_t *identity, int *rate) {
    if (!token || atomic_load(&scan.live) != token || atomic_load(&bridge.active) != token
        || now >= atomic_load(&scan.until))
        return false;
    uint64_t h = atomic_load(&scan.pilot);
    uintptr_t wing = live_wing(read, image, h);
    if (!wing || wing == actor || !story_ptr(read, actor, 8, handle)
        || !wing_reach(read, image, actor, wing, gauge, id))
        return false;
    int value = rate ? scan_rate(read, image, wing) : 0;
    if (atomic_load(&bridge.active) != token || atomic_load(&scan.live) != token
        || atomic_load(&scan.pilot) != h || !story_ptr(read, actor, 8, handle)
        || !story_ptr(read, wing, 8, h) || !story_ptr(read, gauge, 8, actor))
        return false;
    if (rate)
        *rate = value;
    if (identity)
        *identity = h;
    return true;
}

static void begin_scan(uint64_t token, const StoryTalkCall *call, uint64_t guest, uint64_t now) {
    atomic_store(&scan.active, 0);
    atomic_fetch_add(&scan.grant, 1);
    atomic_store(&scan.drive, 0);
    atomic_store(&scan.through, 0);
    atomic_store(&scan.guest, guest);
    atomic_store(&scan.script, call->script);
    atomic_store(&scan.id, call->button);
    atomic_store(&scan.entity, call->entity);
    atomic_store(&scan.target, call->handle);
    atomic_store(&scan.expires, now + 1500);
    atomic_store(&scan.active, token);
    atomic_fetch_add(&scan.started, 1);
}

/* A remote tap is not a sustained scan. The serialized gauge reader can
   arm this short extension only after it has actually seen a reduction on
   the same operator. No local meter value is copied from the network. */
static void request_access(uintptr_t image, uintptr_t component);
static bool access_bindings(TandemRead read, uintptr_t image);

static bool duty_scan(uint64_t token, uint64_t target, uint64_t now) {
    uint64_t grant = atomic_load(&scan.grant);
    return grant && grant == atomic_load(&scan.drive) && now < atomic_load(&scan.through)
           && atomic_load(&scan.live) == token && atomic_load(&scan.active) == token
           && atomic_load(&scan.target) == target && atomic_load(&scan.no_primary) != token;
}

static void track_scan(uint64_t token, const StoryTalkCall *call, uint64_t now) {
    if (atomic_load(&scan.active) != token || atomic_load(&scan.target) != call->handle
        || atomic_load(&scan.script) != call->script || atomic_load(&scan.entity) != call->entity)
        return;
    if ((call->query && call->positive && (call->code == 332 || call->code == 325))
        || (!call->query && call->code == 251)) {
        atomic_store(&scan.active, 0);
        atomic_fetch_add(&scan.ended, 1);
    } else if (!call->query && call->code == 249 && atomic_load(&scan.live) == token
               && now < atomic_load(&scan.expires))
        atomic_store(&scan.expires, now + 350);
}

static bool borrow_reach(TandemRead read, uintptr_t image, uintptr_t actor, uint64_t token,
                         uint64_t now, BorrowedReach *b) {
    uintptr_t modules, gauge;
    uint64_t target = atomic_load(&scan.target), guest = atomic_load(&scan.guest);
    uint32_t entity;
    uint8_t hold;
    int32_t left;
    if (!token || !guest || !target || token != atomic_load(&scan.live)
        || !story_ptr(read, actor, 0, image + ENEMY_TYPE) || !story_ptr(read, actor, 8, target)
        || now >= atomic_load(&scan.expires) || guest != atomic_load(&scan.pilot)
        || !GET(actor, 0x380, entity) || !entity || entity != atomic_load(&scan.entity)
        || !GET(actor, 0x320, modules) || !GET(modules, 0x1b0, gauge)
        || !story_ptr(read, gauge, 0, image + 0x381c2f8) || !story_ptr(read, gauge, 8, actor)
        || !story_ptr(read, gauge, 0x10, image + 0x381c2c8) || !story_ptr(read, gauge, 0x18, actor)
        || !story_ptr(read, gauge, 0x28, gauge + 0x10) || !GET(gauge, 0x30, left) || left <= 0
        || !GET(gauge, 0x3d, hold) || hold > 1 || (!hold && !duty_scan(token, target, now)))
        return false;
    int rate = 0;
    if (!partner_eligible(read, image, token, actor, target, gauge, atomic_load(&scan.id), now,
                          NULL, &rate)
        || !GET(gauge, 0x3e, b->previous) || b->previous > 1 || !GET(gauge, 0x3f, b->checked)
        || b->checked > 1 || !story_ptr(read, modules, 0x1b0, gauge)
        || token != atomic_load(&scan.active) || target != atomic_load(&scan.target)
        || guest != atomic_load(&scan.guest))
        return false;
    if (!hold) {
        /* A t510 loop can stop issuing 249 when the *primary* is away.
           Submit a stock single tick only with this wing's live button
           reach and a matching in-progress scan. The actor consumes it;
           a missing partner, stop or new owner always wins. */
        if (!access_bindings(read, image) || !duty_scan(token, target, now)
            || !GET(gauge, 0x3d, hold) || hold)
            return false;
        request_access(image, gauge);
        if (!GET(gauge, 0x3d, hold) || hold != 1)
            return false;
        atomic_fetch_add(&scan.requested, 1);
    }
    b->gauge = gauge;
    b->saved = scoped_rate;
    scoped_rate = (AccessRate){.owner = gauge + 0x10, .rate = rate};
    /* The result applies only to this call. AC6 owns the reduction, delay, speed and completion. */
    *(volatile uint8_t *)(gauge + 0x3e) = 1;
    *(volatile uint8_t *)(gauge + 0x3f) = 1;
    return true;
}

static void restore_reach(const BorrowedReach *b) {
    scoped_rate = b->saved;
    /* Unwind even on disconnect, pause or cancellation. Leave a consumed cache invalid; restore an
     * unused cache intact. */
    volatile uint8_t *cache = (volatile uint8_t *)(b->gauge + 0x3e);
    cache[0] = b->previous;
    if (cache[1])
        cache[1] = b->checked;
    atomic_fetch_add(&scan.steps, 1);
}

static void story_actor_step(uintptr_t actor, uintptr_t delta) {
    uintptr_t image = atomic_load(&bridge.image);
    uint64_t token = atomic_load(&scan.active);
    BorrowedReach b;
    bool scoped = false;
    if (token && token == atomic_load(&bridge.active) && actor) {
        uint64_t h;
        memcpy(&h, (const void *)(actor + 8), 8);
        /* Ordinary NPCs incur no lookups, checks or updates. */
        if (h == atomic_load(&scan.target))
            scoped =
                borrow_reach(atomic_load(&bridge.read), image, actor, token, callback_now(), &b);
    }
    ((void (*)(uintptr_t, uintptr_t))(image + 0x756930))(actor, delta);
    if (scoped)
        restore_reach(&b);
}

static int32_t story_actor_rate(uintptr_t owner) {
    if (owner && owner == scoped_rate.owner)
        return scoped_rate.rate;
    return ((int32_t (*)(uintptr_t))(atomic_load(&bridge.image) + 0x8a8030))(owner);
}

#endif
