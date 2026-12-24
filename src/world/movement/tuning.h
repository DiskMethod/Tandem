#ifndef TANDEM_WORLD_TUNING_H
#define TANDEM_WORLD_TUNING_H
#include "world/combat/strength.h"
#include "assembly/assembly.h"

/* The victim's six values are neither raw attack nor defense. Apply only a missing post-armor
 * factor on an actual local hit. Never change who is the primary pilot. */
enum { W_FACTOR_RETURN = 0x875d0d, W_TUNE_TYPE = 0x38167d0 };

typedef void (*WFactors)(uintptr_t, float *, uint8_t, uintptr_t, uintptr_t);

typedef struct {
    WFactors factor[2];
    int32_t (*profile)(uintptr_t, uint8_t);
    int32_t (*stock)(uintptr_t, uint8_t);
    int32_t (*enabled)(uintptr_t, uint8_t);
    void (*weapon)(void *, uint8_t, int32_t);
    uint8_t (*staggered)(uintptr_t);
    uint8_t (*effect)(uintptr_t, uint16_t);
} WTuningApi;

typedef struct {
    uint8_t mode, pad[3];
    int32_t key;
    uintptr_t row;
    int32_t base, reserved, component, zero;
    uintptr_t extra;
    int32_t entry, version;
} WWeaponRow;

_Static_assert(sizeof(WWeaponRow) == 0x30 && offsetof(WWeaponRow, row) == 8, "local weapon lookup");

typedef struct {
    const WContact *collision;
    uintptr_t source;
    bool visited, changed;
    float original, scaled;
} WTunedHit;

static WTuningApi w_tuning;
static bool w_factors[2];
static _Thread_local WTunedHit *w_attack_scope;
static atomic_uint w_ranged, w_blade, w_direct_hit, w_ineligible, w_no_factor, w_drift;
#ifdef WORLD_TEST
static bool w_test_exchange(uintptr_t addr, float before, float after);
#endif

static const struct {
    uint32_t rva;
    uint64_t a, b;
} w_tune_checks[] = {{0x947190, 0x6c894808245c8948ULL, 0x5718247489481024ULL},
                     {0xb65710, 0x5641554154415540ULL, 0x000120ec81485741ULL},
                     {0x875d06, 0x0f0000046092ff41ULL, 0x110f039cc5ac0528ULL},
                     {0x876281, 0x458b480032839ae8ULL, 0x0000014898b60f58ULL},
                     {0x87684d, 0x64c08300012a4ee8ULL, 0xf3c05b0fc06e0f66ULL},
                     {0x48aa20, 0x443b4c05bb0195e9ULL, 0xffeef460850f5824ULL},
                     {0x8892a0, 0x74894808245c8948ULL, 0x0f30ec8348571024ULL},
                     {0x889600, 0x83485708245c8948ULL, 0xc38b44dab60f20ecULL},
                     {0x15d3370, 0x5541544157c48b48ULL, 0x40ec834857415641ULL},
                     {0x86e540, 0xb98020ec83485340ULL, 0xd98b4800000001d8ULL},
                     {0x967d20, 0x8889b848d2b70f44ULL, 0x8545888888888888ULL},
                     {0x741000, 0x8d158b4818ec8348ULL, 0x240489c033046ce5ULL},
                     {0xb9e620, 0x551840894cc48b48ULL, 0x8d48574156415753ULL},
                     {0xb9e2b0, 0x4c20588948c48b48ULL, 0x4810508948184089ULL}};

static bool w_load_tuning(uintptr_t image, TandemRead read) {
    for (unsigned i = 0; i < W_COUNT(w_tune_checks); i++) {
        uint64_t actual[2];
        if (!GET(image, w_tune_checks[i].rva, actual) || actual[0] != w_tune_checks[i].a
            || actual[1] != w_tune_checks[i].b)
            return false;
    }
    if (!w_tuning.factor[0])
        w_tuning =
            (WTuningApi){.factor = {(WFactors)(image + 0x947190), (WFactors)(image + 0xb65710)},
                         .profile = (void *)(image + 0x48aa20),
                         .stock = (void *)(image + 0x8892a0),
                         .enabled = (void *)(image + 0x889600),
                         .weapon = (void *)(image + 0x15d3370),
                         .staggered = (void *)(image + 0x86e540),
                         .effect = (void *)(image + 0x967d20)};
    return true;
}

/* The result object is a writable in/out parameter of this synchronous
   collision. Its +220 post-sum factor is independent of the two channel
   side outputs (+25C/+260). Borrow only that scalar for the direct-hit
   stage, not the blanket vector; never restore over a newer engine value. */
static bool w_multiplier(uintptr_t addr, float before, float after) {
    if (addr & 3)
        return false;
#ifdef WORLD_TEST
    return w_test_exchange(addr, before, after);
#else
    uint32_t a, b;
    memcpy(&a, &before, sizeof(a));
    memcpy(&b, &after, sizeof(b));
    return __atomic_compare_exchange_n((uint32_t *)addr, &a, b, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
#endif
}

static bool w_still_tuned(const WContact *contact) {
    return atomic_load_explicit(&w_live_lease, memory_order_acquire)
           && contact->revision == atomic_load_explicit(&w_revision, memory_order_acquire)
           && w_clock() < contact->expiry;
}

static bool w_origin(const WTunedHit *scope, uintptr_t parent) {
    const WContact *contact = scope->collision;
    if (parent == scope->source)
        return true;
    /* Require the same resident projectile and its verified owner; an arbitrary source handle is
     * insufficient. */
    TandemRead read = contact->read;
    uint64_t id;
    uintptr_t manager, pool, settings, row;
    uint32_t serial;
    uint8_t special;
    if (!GET(w_image, AC6_BULLET_RVA, manager) || !GET(manager, 0, pool) || !GET(parent, 8, id)
        || !GET(parent, 0x170, serial) || parent != pool + (id & 0x3fff) * W_INST
        || !w_round(read, w_image, pool, id, serial, contact->shooter)
        || !GET(scope->source, 0x4788, settings))
        return false;
    if (settings
        && (!GET(settings, 8, row) || (row && (!GET(row, 0x15d, special) || (special & 2)))))
        return false;
    return true;
}

static bool w_same_hit(const WTunedHit *s) {
    const WContact *contact = s->collision;
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    uintptr_t x, manager, parent;
    WHead source, target;
    uint8_t flag;
    uint32_t role;
    return w_still_tuned(contact) && GET(w_image, AC6_CHARS_RVA, manager) && GET(manager, 0xa5a0, x)
           && x == contact->primary && x != s->source && GET(s->source, 0, source)
           && source.table == w_image + AC6_PLAYER_TYPE && source.id == contact->shooter
           && GET(source.slot, 0, x) && x == s->source && GET(s->source, 0x90, role) && role == 1
           && GET(s->source, 0x3b2, flag) && flag == 1 && GET(s->source, 0x4700, x)
           && x == contact->profile && GET(actor_ref->actor, 0, target)
           && target.table == w_image + (actor_ref->ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)
           && target.id == actor_ref->handle && target.slot == actor_ref->slot
           && GET(target.slot, 0, x) && x == actor_ref->actor && GET(actor_ref->damage, 8, x)
           && x == actor_ref->actor && GET(actor_ref->actor, 0x320, x) && x == actor_ref->modules
           && GET(actor_ref->modules, 0xa0, x) && x == actor_ref->damage
           && GET(contact->hit, 0x1f0, x) && x == actor_ref->actor
           && GET(contact->hit, 0x1e8, parent) && GET(contact->hit, 0x17d, flag) && !(flag & 8)
           && GET(contact->hit, 0x276, flag) && flag < 3 && w_origin(s, parent);
}

static bool w_perks(const WTunedHit *s, int32_t bonus[5], bool *melee) {
    const WContact *contact = s->collision;
    TandemRead read = contact->read;
    uintptr_t modules, tune, os, x;
    int32_t key;
    uint32_t rank[5], again[5], id;
    uint8_t style;
    if (!w_same_hit(s) || !GET(s->source, 0x320, modules) || !GET(modules, 0x228, tune)
        || !w_owned(w_image, read, tune, W_TUNE_TYPE, s->source) || !GET(tune, 0x10, os)
        || !valid(os) || !GET(contact->profile, 8, id) || id != 1
        || !GET(contact->profile, 0x1410, x) || x || !GET(contact->profile, 0x1368, x) || x != os
        || !GET(os, 0, rank) || !GET(w_image, AC6_FLOW_RVA, x) || !valid(x) || !GET(x, 0xceb, style)
        || style != 1 || !GET(w_image, 0x4e27300, x) || !valid(x) || !GET(contact->hit, 0x74, key)
        || key < 0)
        return false;
    /* Read positive bonuses locally, never from a packet. Confirm that the current mode enables the
     * equipped level. */
    for (unsigned i = 0; i < 5; i++) {
        if (rank[i] != contact->ranks[i]
            || rank[i] > (i < 3 || TD_GAMEPLAY == TD_ARMOURY ? 5u : 3u))
            return false;
        bonus[i] = 0;
        if (!rank[i])
            continue;
        if (w_tuning.enabled(tune, (uint8_t)i) != (int32_t)rank[i]
            || w_tuning.stock(tune, (uint8_t)i) != 0)
            return false;
        bonus[i] = w_tuning.profile(os, (uint8_t)i);
        /* On an overhaul the local game owns the rank curve. Require
           the same active rank, then use its bounded percentage rather
           than rejecting a valid value against the retail formula. */
        if (bonus[i] < 0 || bonus[i] > TD_ATTACK_LIMIT
            || (TD_GAMEPLAY == TD_ORIGINAL && bonus[i] != (int32_t)rank[i] * (i < 3 ? 3 : 5)))
            return false;
    }
    /* Resolve the weapon and its local variant independently of the currently selected arm or bay.
     */
    WWeaponRow weapon = {.key = -1, .base = -1, .component = -1, .entry = -1};
    w_tuning.weapon(&weapon, 0, key);
    if (weapon.mode || weapon.key != key || weapon.base != key - key % 100
        || !GET(weapon.row, 0x403, style))
        return false;
    *melee = (style & 1) != 0;
    return GET(tune, 8, x) && x == s->source && GET(tune, 0x10, x) && x == os && GET(os, 0, again)
           && !memcmp(again, rank, sizeof(again)) && w_same_hit(s);
}

static bool w_direct_status(const WContact *contact) {
    TandemRead read = contact->read;
    uintptr_t effects, x;
    if (!GET(contact->ref.actor, 0x308, effects) || !valid(effects) || !GET(effects, 0, x)
        || x != w_image + 0x3839eb8 || !GET(effects, 0x10, x) || x != contact->ref.actor
        || !GET(w_image, 0x4e0f740, x) || !valid(x))
        return false;
    return w_tuning.staggered(contact->ref.damage) || w_tuning.effect(effects, 0x3ef);
}

static void w_calibrate(WTunedHit *s, float channels[6]) {
    const WContact *contact = s->collision;
    TandemRead read = contact->read;
    int32_t bonus[5];
    bool melee = false;
    if (!w_perks(s, bonus, &melee)) {
        atomic_fetch_add_explicit(&w_ineligible, 1, memory_order_relaxed);
        return;
    }
    bool direct = bonus[4] && w_direct_status(contact);
    if (!w_still_tuned(contact))
        return;
    if (w_weapon_factor(channels, bonus, melee))
        atomic_fetch_add_explicit(melee ? &w_blade : &w_ranged, 1, memory_order_relaxed);
    if (!direct || !GET(contact->hit, 0x220, s->original)
        || !(s->original > 0.f && s->original <= 256.f))
        return;
    s->scaled = s->original * ((float)(100 + bonus[4]) * .01f);
    s->changed = w_multiplier(contact->hit + 0x220, s->original, s->scaled);
    if (s->changed)
        atomic_fetch_add_explicit(&w_direct_hit, 1, memory_order_relaxed);
}

static void w_factor(unsigned ac, uintptr_t caller, uintptr_t actor, float *out, uint8_t channel,
                     uintptr_t attack, uintptr_t hit) {
    WTunedHit *s = w_attack_scope;
    bool apply = s && !s->visited && s->collision->hit == hit && s->collision->ref.actor == actor
                 && s->collision->ref.ac == ac && caller == w_image + W_FACTOR_RETURN;
    if (apply)
        s->visited = true;
    w_tuning.factor[ac](actor, out, channel, attack, hit);
    if (apply && out)
        w_calibrate(s, out);
}

static void w_mitigation(uintptr_t actor, float *out, uint8_t channel, uintptr_t attack,
                         uintptr_t hit) {
    w_factor(0, (uintptr_t)__builtin_return_address(0), actor, out, channel, attack, hit);
}

static void w_ac_mitigation(uintptr_t actor, float *out, uint8_t channel, uintptr_t attack,
                            uintptr_t hit) {
    w_factor(1, (uintptr_t)__builtin_return_address(0), actor, out, channel, attack, hit);
}

static bool w_switch_factors(bool install) {
    for (unsigned i = 0; i < 2; i++)
        if (w_factors[i] != install) {
            if (campaign_slot(w_image, (i ? AC6_PLAYER_TYPE : ENEMY_TYPE) + 0x460,
                              i ? 0xb65710 : 0x947190,
                              i ? (void *)w_ac_mitigation : (void *)w_mitigation, install))
                w_factors[i] = install;
        }
    return w_factors[0] == install && w_factors[1] == install;
}

static void w_resolve_wing_hit(const WContact *contact, uintptr_t source) {
    WTunedHit scope = {.collision = contact, .source = source};
    WTunedHit *outer = w_attack_scope;
    w_attack_scope = contact->profile && contact->shooter ? &scope : NULL;
    w_path.resolve(contact->ref.damage, source, contact->hit, 0, 0);
    w_attack_scope = outer;
    if (scope.changed) {
        TandemRead read = contact->read;
        uint8_t applied;
        if (!w_multiplier(contact->hit + 0x220, scope.scaled, scope.original)
            || !GET(contact->hit, 0x2a9, applied) || applied != 1)
            atomic_fetch_add_explicit(&w_drift, 1, memory_order_relaxed);
    } else if (contact->profile && !scope.visited)
        atomic_fetch_add_explicit(&w_no_factor, 1, memory_order_relaxed);
}

static void w_tuning_report(const Campaign *campaign) {
    if (campaign->host && campaign->report) {
        campaign->report("npc.tuning", atomic_load(&w_ranged), atomic_load(&w_blade),
                         atomic_load(&w_direct_hit));
        campaign->report("npc.tune-gaps", atomic_load(&w_ineligible), atomic_load(&w_no_factor),
                         atomic_load(&w_drift));
    }
}
#endif
