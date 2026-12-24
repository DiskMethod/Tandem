#ifndef TANDEM_WORLD_FOCUS_H
#define TANDEM_WORLD_FOCUS_H

/* Ordinary target ranking only. Being registered as a candidate does not mean that the game has
 * selected a target. */
enum {
    WB_ACTOR = 0x37aa458,
    WB_SCORE = 0x5e1730,
    WB_SLOT = WB_ACTOR + 0x1f0,
    WB_RETURN = 0x5f5b39,
    WB_PRIMARY = 0x37b0338,
    WB_SYSTEM = 0x37accc0,
    WB_CELLS = 256,
    WB_WAYS = 4,
    WB_POLL = 90,
    WB_MAX = 8
};

typedef struct {
    uintptr_t system, pad[2], self;
    uint64_t focus;
} WFocusAgent;

/* Command overrides and temporary selectors precede the normal list. A stale cached primary does
 * not prove a current preference. */
static bool w_ordinary_command(TandemRead read, uintptr_t image, uintptr_t cmd, uintptr_t agent) {
    uintptr_t direct[2];
    uint8_t scripted;
    return GET(cmd, 0x1d0, direct) && direct[0] == image + WB_ACTOR
           && (uint32_t)direct[1] == UINT32_MAX && GET(agent, 0x3461, scripted) && !scripted;
}

static bool w_focus(TandemRead read, const WRef *actor_ref, uintptr_t image, uintptr_t *target,
                    uint64_t *id) {
    uintptr_t cmd, agent, again, v[2];
    WFocusAgent a, b;
    if (!GET(actor_ref->actor, 0x3d0, cmd) || cmd != actor_ref->command || !GET(cmd, 0x1a0, agent)
        || !GET(agent, 0x2328, a) || a.self != agent || !GET(a.system, 0, v)
        || v[0] != image + WB_SYSTEM || v[1] != agent + 0x2310
        || !w_ordinary_command(read, image, cmd, agent) || !GET(agent, 0x2328, b)
        || b.system != a.system || b.self != agent || b.focus != a.focus || !GET(cmd, 0x1a0, again)
        || again != agent)
        return false;
    *target = a.system;
    *id = a.focus;
    return true;
}

/* A short, local-only decision: fully identified enemy, two specific
   local pilot handles, one eligible recipient. Never an incoming pointer.
   Worker callbacks cannot inspect the game thread's mutable ws. */
typedef struct {
    uintptr_t owner, system, actor, slot, command, data, pilot, partner;
    uint64_t handle, primary, secondary, chosen, expires;
    unsigned index, ticket, revision, generation;
    uint8_t team, enemy;
    bool ac;
} WBChoice;

/* Address is only a negative filter, never proof. A worker may see a
   recycled address; every positive must still validate the whole claim. */
typedef struct {
    atomic_uintptr_t object;
    WBChoice choice;
} WBEntry;

static struct {
    WBEntry rows[WB_CELLS][WB_WAYS];
    atomic_uint ticket[W_MAX], answered[W_MAX], generation, seen, applied;
    atomic_uint_fast64_t expires;
    TandemRead read;
    float (*stock)(uintptr_t);
    void (*react)(uintptr_t, uintptr_t);
    bool installed;
} w_bias;

static atomic_flag w_bias_guard = ATOMIC_FLAG_INIT;

static void w_bias_clear(void) {
    atomic_store(&w_bias.expires, 0);
    atomic_fetch_add(&w_bias.generation, 1);
}

static void w_bias_prune(void) {
    /* Only the game thread publishes. Once all windows have elapsed,
       even a previously listed candidate uses the disarmed fast path. */
    uint64_t end = atomic_load(&w_bias.expires);
    if (end && w_clock() >= end)
        atomic_store(&w_bias.expires, 0);
}

static void w_bias_drop(unsigned i) {
    atomic_fetch_add(&w_bias.ticket[i], 1);
}

static bool w_bias_active(const WBChoice *choice, uint64_t now) {
    return choice->expires > now && choice->generation == atomic_load(&w_bias.generation)
           && choice->ticket == atomic_load(&w_bias.ticket[choice->index])
           && choice->revision == atomic_load(&w_revision) && atomic_load(&w_live_lease);
}

static WBEntry *w_bias_bucket(uintptr_t object) {
    return w_bias.rows[((object >> 4) * UINT64_C(11400714819323198485)) >> 56];
}

static uintptr_t w_bias_target(TandemRead read, const WBChoice *choice);

/* The game thread approves hostility, binding, recipient and age. Nothing
   in an AI callback can extend the lease, resolve a new target or wait on
   another thread. In-flight decisions also fail closed on revocation. */
static uintptr_t w_recipient(const Campaign *campaign, unsigned index, uintptr_t system,
                             uint64_t primary, uint64_t chosen, uint64_t age, WBChoice *out) {
    if (!w_bias.installed || age >= W_POSE_MS || !atomic_load(&w_live_lease)
        || (chosen != primary && chosen != campaign->guest->handle)
        || (chosen == primary ? campaign->down : campaign->peer_down))
        return 0;
    TandemRead read = campaign->read;
    const WRef *actor_ref = &w_track(index)->ref;
    uint64_t now = w_clock();
    WBChoice choice = {.actor = actor_ref->actor,
                       .slot = actor_ref->slot,
                       .command = actor_ref->command,
                       .data = actor_ref->data,
                       .ac = actor_ref->ac,
                       .handle = actor_ref->handle,
                       .pilot = campaign->self->actor,
                       .partner = campaign->guest->actor,
                       .system = system,
                       .primary = primary,
                       .secondary = campaign->guest->handle,
                       .chosen = chosen,
                       .index = index,
                       .revision = atomic_load(&w_revision),
                       .generation = atomic_load(&w_bias.generation),
                       /* Only an in-pose-window decision can begin or renew this.
                          A known intent may survive an ordinary full-map rotation, but
                          not a new target, actor or the end of its authority window. */
                       .expires = now + W_AUTH_MS - age};
    /* w_publish and all offers are serialized on the game thread. A
       missed publication must not grant a longer window than the actual
       pilot/area proof. Callbacks never read w_lease without its guard. */
    if (w_lease.expires < choice.expires)
        choice.expires = w_lease.expires;
    if (choice.expires <= now || !GET(system, 8, choice.owner) || !valid(choice.owner))
        return 0;
    uintptr_t object = w_bias_target(read, &choice);
    if (!object || !GET(choice.pilot, 0xa0, choice.team) || !GET(choice.actor, 0xa0, choice.enemy)
        || !w_hostile(read, choice.pilot, choice.actor) || !w_anchors(campaign))
        return 0;
    *out = choice;
    return object;
}

static void w_bias_offer(const Campaign *campaign, unsigned index, uintptr_t system,
                         uint64_t primary, uint64_t chosen, uint64_t age, uint64_t until) {
    if (until <= campaign->now)
        return;
    WBChoice choice;
    uintptr_t object = w_recipient(campaign, index, system, primary, chosen, age, &choice);
    if (!object || atomic_flag_test_and_set_explicit(&w_bias_guard, memory_order_acquire))
        return;
    if (until < choice.expires)
        choice.expires = until;
    uint64_t now = w_clock();
    WBEntry *b = w_bias_bucket(object), *slot = NULL;
    for (unsigned j = 0; j < WB_WAYS; j++) {
        if (atomic_load_explicit(&b[j].object, memory_order_relaxed) == object) {
            slot = b + j;
            break;
        }
        if (!slot && !w_bias_active(&b[j].choice, now))
            slot = b + j;
    }
    if (slot && choice.expires > now) {
        choice.ticket = atomic_fetch_add(&w_bias.ticket[index], 1) + 1;
        slot->choice = choice;
        atomic_store_explicit(&slot->object, object, memory_order_release);
        if (choice.expires > atomic_load(&w_bias.expires))
            atomic_store(&w_bias.expires, choice.expires);
        ws.focus_offers++;
    }
    atomic_flag_clear_explicit(&w_bias_guard, memory_order_release);
}

/* Restrict this case to exactly two ordinary character targets. Leave extra contenders,
 * script-owned lists and substitute targets alone. */
typedef struct {
    uintptr_t table;
    uint16_t lane;
    uint8_t active, pad[5];
    uintptr_t next, previous;
    uint32_t states[2], type;
    uint8_t gap[12];
    float rank;
    uint8_t ignored[0x30];
    uint8_t recognized, unused[3], alternate, blocked, rest[14];
    uintptr_t target;
    uint64_t id;
} WBCandidate;

_Static_assert(offsetof(WBCandidate, rank) == 0x38 && offsetof(WBCandidate, recognized) == 0x6c
                   && offsetof(WBCandidate, blocked) == 0x71
                   && offsetof(WBCandidate, target) == 0x80 && offsetof(WBCandidate, id) == 0x88,
               "ordinary target layout");

static uintptr_t w_bias_target(TandemRead read, const WBChoice *choice) {
    uintptr_t sys[7], node, prev = 0, owner, object = 0;
    unsigned present = 0;
    if (!GET(choice->system, 0, sys) || sys[0] != w_image + WB_SYSTEM || sys[1] != choice->owner
        || sys[6] || !sys[4])
        return 0;
    node = sys[4];
    for (unsigned j = 0; j < 2; j++) {
        WBCandidate n;
        if (!GET(node, 0, n) || n.table != w_image + WB_PRIMARY || n.previous != prev
            || n.active != 1 || n.type != 1 || n.target != w_image + WB_ACTOR
            || !(n.rank >= 0.f && n.rank <= WB_MAX) || !GET(node, 0x210, owner)
            || owner != choice->owner)
            return 0;
        if (n.id == choice->chosen) {
            if (n.recognized != 1 || n.blocked || n.alternate > 1)
                return 0;
            object = node + 0x80;
            present |= 1u;
        } else if (n.id == choice->primary || n.id == choice->secondary)
            present |= 2u;
        else
            return 0;
        prev = node;
        node = n.next;
    }
    return present == 3 && !node ? object : 0;
}

static bool w_bias_current(TandemRead read, const WBChoice *choice) {
    WHead h, primary, partner;
    WSlot seat;
    WState state;
    WFocusAgent ai;
    uintptr_t p;
    uint8_t team;
    int32_t hp;
    return GET(choice->slot, 0, seat) && seat.actor == choice->actor && seat.status == 4
           && seat.want == 4 && !(seat.flags & 3) && GET(choice->actor, 0, h)
           && h.id == choice->handle && h.slot == choice->slot
           && h.table == w_image + (choice->ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)
           && GET(choice->actor, 0x320, state) && !(state.retiring & 0x40) && !(state.ended & 0x27)
           && GET(state.modules, 0, p) && p == choice->data && GET(choice->actor, 0xa0, team)
           && team == choice->enemy && GET(choice->data, 8, p) && p == choice->actor
           && GET(choice->data, 0x278, hp) && hp > 0 && GET(choice->actor, 0x3d0, p)
           && p == choice->command && GET(choice->command, 0x170, p) && p == choice->actor
           && GET(choice->command, 0x1a0, p) && p + 0x2310 == choice->owner
           && w_ordinary_command(read, w_image, choice->command, p) && GET(p, 0x2328, ai)
           && ai.system == choice->system && ai.self == p
           && (ai.focus == choice->primary || ai.focus == choice->secondary)
           && GET(choice->pilot, 0xa0, team) && team == choice->team
           && GET(choice->pilot, 0, primary) && primary.table == w_image + AC6_PLAYER_TYPE
           && primary.id == choice->primary && GET(choice->partner, 0, partner)
           && partner.table == primary.table && partner.id == choice->secondary
           && GET(partner.slot, 0, p) && p == choice->partner && GET(w_image, AC6_CHARS_RVA, p)
           && GET(p, 0xa5a0, p) && p == choice->pilot;
}

static __attribute__((noinline)) float w_bias_adjust(uintptr_t object, float base,
                                                     uintptr_t context, WBEntry *slot) {
    float stock = w_bias.stock(object);
    if (stock != 0.f)
        return stock;
    uint64_t now = w_clock();
    if (now >= atomic_load(&w_bias.expires)
        || atomic_flag_test_and_set_explicit(&w_bias_guard, memory_order_acquire))
        return stock;
    WBChoice choice = slot->choice;
    bool same = atomic_load_explicit(&slot->object, memory_order_relaxed) == object;
    atomic_flag_clear_explicit(&w_bias_guard, memory_order_release);
    if (!same || !w_bias_active(&choice, now))
        return stock;
    atomic_fetch_add_explicit(&w_bias.seen, 1, memory_order_relaxed);
    TandemRead read = w_bias.read;
    uintptr_t owner;
    if (!GET(context, 0x40, owner) || owner != choice.owner
        || w_bias_target(read, &choice) != object || !w_bias_current(read, &choice)
        || !w_bias_active(&choice, w_clock()))
        return stock;
    /* AC6 adds the base after the ranking callback. Cap the sum, not just the additional weight.
     * Values over 100 are reserved. */
    /* Publication is not evaluation. This actor's counter advances only
       when the ordinary scorer really consumes a still valid preference. */
    atomic_fetch_add_explicit(&w_bias.answered[choice.index], 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&w_bias.applied, 1, memory_order_relaxed);
    return WB_MAX - base;
}

/* Keep the common case a leaf/tail call. No extra game reads, clock or
   lock for unarmed evaluations or unrelated candidate addresses. */
static __attribute__((used, noinline)) float w_bias_call(uintptr_t object, float base,
                                                         uintptr_t caller, uintptr_t context) {
    if (caller == w_image + WB_RETURN && atomic_load(&w_bias.expires) && atomic_load(&w_live_lease)
        && base >= 0.f && base < WB_MAX) {
        WBEntry *b = w_bias_bucket(object);
        for (unsigned j = 0; j < WB_WAYS; j++)
            if (atomic_load_explicit(&b[j].object, memory_order_relaxed) == object)
                return w_bias_adjust(object, base, context, b + j);
    }
    return w_bias.stock(object);
}

#ifdef _WIN32
/* Preserve the original calling convention and leave all unrelated callers unchanged. */
static __attribute__((naked, noinline)) float w_bias_entry(uintptr_t object
                                                           __attribute__((unused))) {
    __asm__("movss %xmm6, %xmm1\n"
            "movq (%rsp), %r8\n"
            "movq %rbx, %r9\n"
            "jmp w_bias_call");
}
#else
/* The portable C fixture calls w_bias_call directly. */
static float w_bias_entry(uintptr_t object) {
    return w_bias_call(object, 0, 0, 0);
}
#endif

static void w_bias_stop(void) {
    w_bias_clear();
    w_bias.react = NULL;
    if (w_bias.installed && campaign_slot(w_image, WB_SLOT, WB_SCORE, (void *)w_bias_entry, false))
        w_bias.installed = false;
}

static const struct {
    unsigned rva;
    uint64_t a, b;
} w_bias_slices[] = {{0x5e1730, 0xff018b4828ec8348ULL, 0xc08548000002e090ULL},
                     {0x5f59bc, 0x8b48da8b48008b49ULL, 0x8b492024548d48f1ULL},
                     {0x5f5b24, 0x0ff3cf8b48078b48ULL, 0xff5476580ff3f059ULL},
                     {0x5f5b33, 0x0ff3000001f090ffULL, 0x4830244c8b48c658ULL},
                     {0x5f55e3, 0x2f0f411843100ff3ULL, 0x48404f8b493377c5ULL},
                     {0x5f5612, 0x4808eb1843110ff3ULL, 0x8b0000025fe8cb8bULL},
                     {0x6011e5, 0xf310408b48c88b48ULL, 0x76c12f0f3841100fULL},
                     {0x610444, 0x4800000210918b48ULL, 0x0f20244c8d48f98bULL}};

/* Separate anchors: not recognizing the native reaction path must not
   disable ordinary target observation, scoring or combat. */
static const struct {
    unsigned rva;
    uint64_t a, b;
} w_react_slices[] = {{0x5fdd80, 0x1374d28548c98b4cULL, 0x10c1834808498b4dULL},
                      {0x5fdd8c, 0x0002b84110c18348ULL, 0xc300004fe5e90000ULL},
                      {0x602e4b, 0x000000b0248c8b44ULL, 0x4820568d4901b041ULL},
                      {0x605999, 0xff018b48084f8b49ULL, 0xb70f08488b485050ULL},
                      {0x6059cb, 0xd08b487974ff8440ULL, 0xfffed645e8cb8b48ULL},
                      {0x5f32d0, 0x4c89481024548948ULL, 0x4840ec8348530824ULL},
                      {0x60a9a0, 0x30c0834808418b48ULL, 0x00d31c1ee95957c3ULL}};

static void w_react_install(uintptr_t image, TandemRead read) {
    w_bias.react = NULL;
    uintptr_t method;
    if (!w_bias.installed || !GET(image, 0x37af080 + 0x50, method) || method != image + 0x60a9a0)
        return;
    for (unsigned j = 0; j < W_COUNT(w_react_slices); j++) {
        uint64_t v[2];
        if (!GET(image, w_react_slices[j].rva, v) || v[0] != w_react_slices[j].a
            || v[1] != w_react_slices[j].b)
            return;
    }
    w_bias.react = (void (*)(uintptr_t, uintptr_t))(image + 0x5fdd80);
}

static void w_bias_install(uintptr_t image, TandemRead read) {
    if (w_bias.installed)
        return;
    uintptr_t p;
    if (!GET(image, WB_SLOT, p) || p != image + WB_SCORE || !GET(image, WB_PRIMARY + 8, p)
        || p != image + 0x610420)
        return;
    for (unsigned j = 0; j < W_COUNT(w_bias_slices); j++) {
        uint64_t v[2];
        if (!GET(image, w_bias_slices[j].rva, v) || v[0] != w_bias_slices[j].a
            || v[1] != w_bias_slices[j].b)
            return;
    }
    w_bias.read = read;
    w_bias.stock = (float (*)(uintptr_t))(image + WB_SCORE);
    w_bias.installed = campaign_slot(image, WB_SLOT, WB_SCORE, (void *)w_bias_entry, true);
    w_react_install(image, read);
}

#endif
