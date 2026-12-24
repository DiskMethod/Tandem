#ifndef TANDEM_WORLD_CREDITS_H
#define TANDEM_WORLD_CREDITS_H

/* All values here come from host-side, already resolved game collisions.
   The pilot's displayed damage is observed AP actually lost, not a sum
   of weapon stats, contact requests, damage before armor, or peer claims. */
enum { W_BOSS = 1, W_DURABLE = 2 };

typedef struct {
    uintptr_t actor;
    uint64_t handle, threshold_at, zero_at;
    unsigned touched, finisher, pressure;
    bool terminal, scaled, overloaded;
} WCredit;

typedef struct {
    uintptr_t actor, slot, data, modules;
    uint64_t handle;
    int32_t standard, extra, capacity;
    unsigned ac;
} WAugment;

typedef struct {
    uint64_t epoch;
    int32_t mission;
    bool host;
    unsigned difficulty;
    WTotals reports;
    WCredit credit[W_MAX];
    unsigned changed;
} WRun;

static WRun w_run;

/* Local provenance only, outside short-lived party state. It may be
   consulted after an epoch change; full re-binding remains mandatory. */
typedef struct {
    WRef body;
    int32_t base, maximum;
} WScaling;

static WScaling w_scaled[W_COUNT(w_roster)];
static uint16_t w_rating[W_MAX];
static WAugment w_augments[W_COUNT(w_roster)];
static unsigned w_count;
static atomic_bool w_adjusted;
static bool w_bound_bonus[2];

/* Never adopt a new party role or difficulty mid-flight. Rebuilding the
   area, a dropped link or a changed room is not an authority transfer. */
static bool w_contract(const Campaign *campaign) {
    return campaign->epoch == w_run.epoch && campaign->mission == w_run.mission
           && campaign->host == w_run.host && campaign->difficulty == w_run.difficulty;
}

static bool w_assume(const Campaign *campaign) {
    if (campaign->difficulty > 2)
        return false;
    if (campaign->epoch == w_run.epoch)
        return w_contract(campaign);
    w_cancel();
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return false;
    memset(&w_run, 0, sizeof(w_run));
    w_run.epoch = campaign->epoch;
    w_run.mission = campaign->mission;
    w_run.host = campaign->host;
    w_run.difficulty = w_run.reports.difficulty = campaign->difficulty;
    w_count = 0;
    atomic_store_explicit(&w_adjusted, false, memory_order_release);
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    return true;
}

static int32_t w_adjust(unsigned ac, uintptr_t actor) {
    /* Use the native additive ACS bonus for the confirmed hit. Collision level and the displayed
     * threshold are distinct measurements. */
    int32_t stock = w_path.bonus[ac](actor);
    if (!atomic_load_explicit(&w_adjusted, memory_order_acquire)
        || !atomic_load_explicit(&w_live_lease, memory_order_acquire)
        || atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return stock;
    unsigned rev = atomic_load_explicit(&w_revision, memory_order_acquire);
    WAugment selected = {0};
    for (unsigned j = 0; j < w_count; j++)
        if (w_augments[j].actor == actor && w_augments[j].ac == ac) {
            selected = w_augments[j];
            break;
        }
    uint64_t expiry = w_lease.expires;
    TandemRead read = w_lease.read;
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    if (!selected.actor || !read || stock != selected.standard || expiry <= w_clock())
        return stock;
    uintptr_t p;
    WHead h;
    int32_t capacity;
    if (!GET(actor, 0, h) || h.table != w_image + (ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)
        || h.slot != selected.slot || h.id != selected.handle || !GET(h.slot, 0, p) || p != actor
        || !GET(actor, 0x320, p) || p != selected.modules || !GET(selected.data, 8, p) || p != actor
        || !GET(selected.data, 0x27c, capacity) || capacity != selected.capacity
        || !atomic_load_explicit(&w_live_lease, memory_order_acquire)
        || atomic_load_explicit(&w_revision, memory_order_acquire) != rev)
        return stock;
    return stock + selected.extra;
}

static int32_t w_bonus_enemy(uintptr_t actor) {
    return w_adjust(0, actor);
}

static int32_t w_bonus_ac(uintptr_t actor) {
    return w_adjust(1, actor);
}

static void w_switch_bonus(bool install) {
    atomic_store_explicit(&w_adjusted, false, memory_order_release);
    for (unsigned i = 0; i < 2; i++)
        if (w_bound_bonus[i] != install) {
            if (campaign_slot(w_image, (i ? AC6_PLAYER_TYPE : ENEMY_TYPE) + 0x470,
                              i ? 0xb684d0 : 0x9481e0,
                              i ? (void *)w_bonus_ac : (void *)w_bonus_enemy, install))
                w_bound_bonus[i] = install;
        }
}

static int w_relation(TandemRead read, uintptr_t pilot, uintptr_t actor) {
    uint8_t from, to;
    /* Avoid the out-of-range fallback. Let the game resolve temporary allegiance and effective
     * team. */
    if (actor == pilot || !GET(pilot, 0xa0, from) || !GET(actor, 0xa0, to) || from >= 34
        || to >= 34)
        return -1;
    return w_path.opponents(pilot, actor) == 1;
}

static bool w_hostile(TandemRead read, uintptr_t pilot, uintptr_t actor) {
    return w_relation(read, pilot, actor) == 1;
}

static WCredit *w_credit(unsigned i, const WRef *actor_ref) {
    WCredit *v = w_run.credit + i;
    if (v->actor != actor_ref->actor || v->handle != actor_ref->handle)
        *v = (WCredit){.actor = actor_ref->actor, .handle = actor_ref->handle};
    return v;
}

static void w_terminal_credit(unsigned i, const WRef *actor_ref) {
    WCredit *v = w_run.credit + i;
    if (v->actor != actor_ref->actor || v->handle != actor_ref->handle || !v->touched
        || v->terminal)
        return;
    v->terminal = true;
    if (!v->finisher || !w_recent(w_clock(), v->zero_at, 3000))
        return; /* no script-only death */
    unsigned who = v->finisher - 1;
    w_run.reports.defeats[who]++;
    if (v->touched & (1u << (1u - who)))
        w_run.reports.assists[1u - who]++;
    ++w_run.changed;
}

typedef struct {
    int32_t pressure;
    uint8_t dirty, locked, pad[2];
    float delay;
} WStress;

static bool w_overload(TandemRead read, const WRef *actor_ref, WStress *v) {
    return GET(actor_ref->damage, 0x130, *v) && v->locked <= 1 && v->pressure >= 0
           && v->pressure <= 10000000 && isfinite(v->delay);
}

static int32_t w_threshold(TandemRead read, uintptr_t image, const WRef *actor_ref, uint32_t *key,
                           int32_t *standard) {
    WDefinition limits = {0};
    uintptr_t repo;
    int32_t base;
    if (!GET(image, 0x4e27300, repo) || !valid(repo) || !GET(actor_ref->param, 0x58c, *key)
        || *key >= 100000000 || w_path.limits(&limits, *key) != &limits || limits.definition != *key
        || !GET(limits.record, 0x20, base) || base <= 0 || base >= 100000
        || (actor_ref->ac && (!GET(actor_ref->actor, 0x47e0, repo) || !valid(repo))))
        return -1;
    *standard = w_path.bonus[actor_ref->ac](actor_ref->actor);
    if (*standard < -99999 || *standard > 99999)
        return -1;
    base += *standard;
    return base > 0 && base < 100000 ? base : -1;
}

static void w_overload_check(WCredit *v, WStress stress, uint64_t now) {
    if (stress.locked && !v->overloaded && v->pressure && w_recent(now, v->threshold_at, 650)) {
        w_run.reports.staggers[v->pressure - 1]++;
        ++w_run.changed;
        v->pressure = 0;
    }
    v->overloaded = !!stress.locked;
    if (!w_recent(now, v->threshold_at, 650))
        v->pressure = 0;
}

static void w_record_collision(const WContact *contact, const WLive *result, bool wing) {
    TandemRead read = contact->read;
    const WRef *actor_ref = &contact->ref;
    unsigned i = w_maps[actor_ref->map].first + actor_ref->index;
    uint8_t force;
    float amount;
    uint64_t now = w_clock();
    int32_t threshold = -1, standard;
    uint32_t key;
    WStress stress = {0};
    bool gauge = w_slots[i] && w_overload(read, actor_ref, &stress);
    if (gauge && GET(contact->hit, 0x2a8, force) && force == 1 && GET(contact->hit, 0x298, amount)
        && amount > 0 && amount < 10000000.f)
        threshold = w_threshold(read, w_image, actor_ref, &key, &standard);
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return;
    if (atomic_load_explicit(&w_live_lease, memory_order_acquire) && w_lease.host
        && w_lease.expires > now
        && contact->revision == atomic_load_explicit(&w_revision, memory_order_acquire)) {
        WCredit *credit = w_credit(i, actor_ref);
        int32_t loss = contact->before.ap.current - result->ap.current;
        if (loss > 0 && !credit->terminal) {
            w_run.reports.damage[wing] += (unsigned)loss;
            if (w_rating[i] && (w_roster[w_rating[i] - 1].rank & W_BOSS))
                w_run.reports.boss[wing] += (unsigned)loss;
            credit->touched |= 1u << wing;
            credit->finisher = result->ap.current ? 0u : 1u + wing;
            credit->zero_at = result->ap.current ? 0 : now;
            ++w_run.changed;
        }
        if (gauge) {
            if (threshold > 0) {
                for (unsigned j = 0; j < w_count; j++)
                    if (w_augments[j].actor == actor_ref->actor
                        && w_augments[j].handle == actor_ref->handle)
                        threshold += w_augments[j].extra;
                if (stress.pressure >= threshold && !credit->overloaded
                    && (!credit->pressure || !w_recent(now, credit->threshold_at, 650))) {
                    credit->threshold_at = now;
                    credit->pressure = 1u + wing;
                }
            }
            w_overload_check(credit, stress, now);
        }
        if (!result->ap.current && (result->ended & 7))
            w_terminal_credit(i, actor_ref);
    }
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
}
#endif
