#ifndef TANDEM_VISION_H
#define TANDEM_VISION_H

/* A scripted persistent sight registration can name just one pilot. Do not replace unrelated or
 * temporary detection rules. */

enum {
    WV_OWNER = 0x37af080,
    WV_TEST = 0x60aa70,
    WV_SLOT = WV_OWNER + 0xf8,
    WV_RETURN = 0x5fcd21,
    WV_BINS = 128,
    WV_WAYS = 4
};

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/vision.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/vision.inc"
#else
#include "content/tables/world/vision.inc"
#endif
_Static_assert(W_COUNT(w_normal_sites) == TD_COUNT_W_NORMAL_SITES, "normal vision site count");
static uint16_t w_vision_area[W_MAX];

static bool w_vision_index(void) {
    memset(w_vision_area, 0, sizeof(w_vision_area));
    for (unsigned j = 0; j < W_COUNT(w_normal_sites); j++) {
        unsigned i = w_normal_sites[j].index, m = w_normal_sites[j].area;
        int k = w_map(0x01000000u | ((m / 100) << 16) | ((m % 100) << 8));
        if (!m || k < 0 || i >= W_MAX || w_vision_area[i] || !w_slots[i] || i < w_maps[k].first
            || i >= w_maps[k].first + w_maps[k].count)
            return false;
        w_vision_area[i] = (uint16_t)m;
    }
    return true;
}

typedef struct {
    uintptr_t first, end, limit;
} WVSpan;

typedef struct {
    uint64_t id;
    uint32_t duration;
    uint8_t detection, pad[3];
} WVRow;

typedef struct {
    WBChoice pair;
    WVSpan span;
    uint64_t registered;
} WVScope;

typedef struct {
    atomic_uintptr_t owner;
    WVScope data;
} WVEntry;

typedef uint8_t (*WVNative)(uintptr_t, uint8_t, uint64_t);

static struct {
    WVEntry cells[WV_BINS][WV_WAYS];
    WVNative original;
    TandemRead read;
    atomic_uint_fast64_t expires;
    atomic_uint mirrored, scoped, seen, holder, normal;
    bool installed;
} w_vision;

static atomic_flag w_vision_guard = ATOMIC_FLAG_INIT;

static WVEntry *w_vision_bucket(uintptr_t owner) {
    return w_vision.cells[((owner >> 5) ^ (owner >> 13) ^ (owner >> 22)) & (WV_BINS - 1)];
}

static bool w_vision_alive(const WVScope *v, uint64_t now) {
    return v->pair.expires > now && v->pair.generation == atomic_load(&w_bias.generation)
           && v->pair.revision == atomic_load(&w_revision) && atomic_load(&w_live_lease);
}

/* Re-read after the payload: a real consume, elapsed duration,
   replacement, or new command immediately removes permission. */
static bool w_normal_row(TandemRead read, const WBChoice *choice, WVSpan *scope,
                         uint64_t *registered) {
    struct {
        uintptr_t table, agent;
    } owner, again;

    WVRow row;
    WVSpan range, last;
    uintptr_t system[2];
    if (!GET(choice->owner, 0, owner) || owner.table != w_image + WV_OWNER || !valid(owner.agent)
        || owner.agent + 0x2310 != choice->owner || !GET(choice->system, 0, system)
        || system[0] != w_image + WB_SYSTEM || system[1] != choice->owner
        || !GET(owner.agent, 0x3328, range) || !valid(range.first) || range.end < range.first
        || range.end - range.first != sizeof row || range.limit < range.end
        || (range.limit - range.first) % sizeof row || range.limit - range.first > sizeof row * 256
        || !GET(range.first, 0, row) || row.detection || row.duration != 0xbf800000
        || (row.id != choice->primary && row.id != choice->secondary)
        || !GET(owner.agent, 0x3328, last) || memcmp(&last, &range, sizeof range)
        || !GET(choice->owner, 0, again) || memcmp(&owner, &again, sizeof owner))
        return false;
    *scope = range;
    *registered = row.id;
    return true;
}

static bool w_matching_vision(TandemRead read, const WVScope *v) {
    WVSpan span;
    uint64_t enrolled;
    return w_normal_row(read, &v->pair, &span, &enrolled) && enrolled == v->registered
           && !memcmp(&span, &v->span, sizeof span);
}

/* AI callbacks do not read ws, resolve a new actor, or wait for the
   game thread. A table key only rejects misses; it never proves a hit. */
static __attribute__((noinline)) uint8_t w_vision_answer(uintptr_t owner, uint8_t kind,
                                                         uint64_t handle, uintptr_t caller) {
    uint8_t original = w_vision.original(owner, kind, handle);
    if (kind || caller != w_image + WV_RETURN || !atomic_load(&w_vision.expires)
        || !atomic_load(&w_live_lease))
        return original;
    WVEntry *group = w_vision_bucket(owner);
    for (unsigned j = 0; j < WV_WAYS; j++) {
        if (atomic_load_explicit(&group[j].owner, memory_order_acquire) != owner)
            continue;
        if (atomic_flag_test_and_set_explicit(&w_vision_guard, memory_order_acquire))
            return original;
        WVScope v = group[j].data;
        atomic_flag_clear_explicit(&w_vision_guard, memory_order_release);
        const WBChoice *choice = &v.pair;
        if (choice->owner != owner || !w_vision_alive(&v, w_clock()))
            return original;
        if (v.registered == handle) {
            atomic_fetch_add_explicit(&w_vision.holder, 1, memory_order_relaxed);
            return original;
        }
        if (choice->chosen != handle)
            return original;
        if (original) {
            atomic_fetch_add_explicit(&w_vision.normal, 1, memory_order_relaxed);
            return original;
        }
        TandemRead read = w_vision.read;
        atomic_fetch_add(&w_vision.seen, 1);
        if (!w_matching_vision(read, &v) || !w_bias_current(read, choice)
            || !w_vision_alive(&v, w_clock()))
            return original;
        atomic_fetch_add(&w_vision.mirrored, 1);
        return 1;
    }
    return original;
}

static __attribute__((noinline)) uint8_t w_vision_entry(uintptr_t owner, uint8_t kind,
                                                        uint64_t handle) {
    return w_vision_answer(owner, kind, handle, (uintptr_t)__builtin_return_address(0));
}

/* A dormant, absent, unrelated or scripted target isn't a reason to
   create awareness. Require a real pilot already in ordinary focus. */
static uint64_t w_vision_offer(const Campaign *campaign, unsigned index, const WRef *actor_ref,
                               uintptr_t system, uint64_t focus, unsigned area) {
    if (!w_vision.installed || index >= W_MAX || !area || w_vision_area[index] != area
        || !campaign->engine || !campaign->world || !campaign->synced || !campaign->linked
        || campaign->down || campaign->peer_down || campaign->scene != campaign->peer_scene
        || !atomic_load(&w_live_lease))
        return 0;
    TandemRead read = campaign->read;
    uint64_t now = w_clock(), pilot;
    if (now >= w_lease.expires || !GET(campaign->self->actor, 8, pilot) || !pilot
        || (focus != pilot && focus != campaign->guest->handle))
        return 0;
    WVScope v = {.pair = {.actor = actor_ref->actor,
                          .slot = actor_ref->slot,
                          .command = actor_ref->command,
                          .data = actor_ref->data,
                          .handle = actor_ref->handle,
                          .ac = actor_ref->ac,
                          .index = index,
                          .system = system,
                          .pilot = campaign->self->actor,
                          .partner = campaign->guest->actor,
                          .primary = pilot,
                          .secondary = campaign->guest->handle,
                          .generation = atomic_load(&w_bias.generation),
                          .revision = atomic_load(&w_revision),
                          .expires = now + 245}};
    WBChoice *choice = &v.pair;
    if (w_lease.expires < choice->expires)
        choice->expires = w_lease.expires;
    if (!GET(system, 8, choice->owner) || !valid(choice->owner)
        || !w_normal_row(read, choice, &v.span, &v.registered)
        || !GET(choice->pilot, 0xa0, choice->team) || !GET(choice->actor, 0xa0, choice->enemy)
        || !w_bias_current(read, choice) || !w_hostile(read, choice->pilot, choice->actor)
        || !w_anchors(campaign))
        return 0;
    choice->chosen = v.registered == pilot ? campaign->guest->handle : pilot;
    if (!choice->chosen || choice->chosen == v.registered
        || atomic_flag_test_and_set_explicit(&w_vision_guard, memory_order_acquire))
        return 0;
    WVEntry *bucket = w_vision_bucket(choice->owner), *slot = NULL;
    for (unsigned j = 0; j < WV_WAYS; j++) {
        if (atomic_load(&bucket[j].owner) == choice->owner) {
            slot = bucket + j;
            break;
        }
        if (!slot && !w_vision_alive(&bucket[j].data, now))
            slot = bucket + j;
    }
    if (slot) {
        slot->data = v;
        atomic_store_explicit(&slot->owner, choice->owner, memory_order_release);
        atomic_fetch_add(&w_vision.scoped, 1);
        if (choice->expires > atomic_load(&w_vision.expires))
            atomic_store(&w_vision.expires, choice->expires);
    }
    atomic_flag_clear_explicit(&w_vision_guard, memory_order_release);
    return slot ? choice->chosen : 0;
}

static const struct {
    uint32_t rva;
    uint64_t a, b;
} w_vision_slices[] = {{0x60aa70, 0x8498b4828ec8348ULL, 0xc48348fff13263e8ULL},
                       {0x51dce0, 0x4400003328818b48ULL, 0x3330898b48cab60fULL},
                       {0x5fcd10, 0x8498b4828ec8348ULL, 0xf890ff018b48ULL},
                       {0x5e8c86, 0x48d98b4868418b4cULL, 0x4078e8d23360498bULL},
                       {0x5e8de3, 0x74c08400013f28e8ULL, 0x58245c8b4801b012ULL},
                       {0x51dd00, 0x8b4119750c483844ULL, 0x108b0775d23b49d0ULL},
                       {0x51dd18, 0x480c75d284c2940fULL, 0xd875c13b4810c083ULL},
                       {0x53218a, 0x4875740c4838444eULL, 0xdb75c03b4910c083ULL},
                       {0x53219a, 0x2024448948028b48ULL, 0x110ff32024448d48ULL},
                       {0x60a01b, 0x48031a505e058d48ULL, 0xc748085189480189ULL},
                       {0x510fd7, 0x48000023108b8d48ULL, 0x90000f901ae8d38bULL}};

static void w_vision_stop(void) {
    atomic_store(&w_vision.expires, 0);
    if (w_vision.installed
        && campaign_slot(w_image, WV_SLOT, WV_TEST, (void *)w_vision_entry, false))
        w_vision.installed = false;
}

static void w_vision_install(uintptr_t image, TandemRead read) {
    if (w_vision.installed)
        return;
    uintptr_t p;
    if (!GET(image, WV_SLOT, p) || p != image + WV_TEST)
        return;
    for (unsigned j = 0; j < W_COUNT(w_vision_slices); j++) {
        uint64_t words[2];
        if (!GET(image, w_vision_slices[j].rva, words) || words[0] != w_vision_slices[j].a
            || words[1] != w_vision_slices[j].b)
            return;
    }
    w_vision.read = read;
    w_vision.original = (WVNative)(image + WV_TEST);
    w_vision.installed = campaign_slot(image, WV_SLOT, WV_TEST, (void *)w_vision_entry, true);
}
#endif
