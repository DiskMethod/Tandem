#ifndef TANDEM_WORLD_RELEASE_H
#define TANDEM_WORLD_RELEASE_H

/* Evidence from the local projectile pools. Launch serials are
   observed in this process AFTER expansion; none come from a packet.
   A group may emit several times. Associate new per-round handles, not all
   present or future occupants of the same group. Fail open on ambiguity. */
enum {
    W_POOL = 1024,
    W_INST = 0x1920,
    W_GROUP = 0xba0,
    W_PROJECTILE = 0x37c2de8,
    W_ROUNDS = 128,
    W_ECHO = 192,
    W_PAIR_MS = 190,
    W_RESIDENCE_MS = 12000
};

typedef struct {
    uintptr_t manager, pool, group, actor;
    uint64_t key, owner, when, target, order;
    uint32_t serial, revision, tag, source, lifetime;
    int32_t behavior, bullet, dummy, node, port, lock;
    uint8_t hand, kind;
    bool component;
    int32_t bone;
    uint32_t cell;
    float point[3];
    float muzzle[3], forward[3];
    unsigned rounds;
} WRelease;

typedef struct {
    uint64_t id, owner, when, key;
    uintptr_t actor, manager;
    uint32_t serial, revision, tag, source;
    int32_t behavior, bullet, dummy;
    bool echo;
} WMark;

static WRelease w_offers[W_ECHO];
static WMark w_marks[W_POOL];
static unsigned w_next;
static atomic_uint w_pairs, w_dropped, w_seen, w_airborne, w_landing, w_unproven;

static inline bool w_round(TandemRead read, uintptr_t image, uintptr_t pool, uint64_t key,
                           uint32_t serial, uint64_t actor) {
    unsigned index = (unsigned)key & 0x3fff;
    if (!key || index >= W_POOL || !valid(pool))
        return false;
    uintptr_t bullet = pool + (uintptr_t)index * W_INST, vt;
    uint64_t local, source;
    uint32_t group;
    return GET(bullet, 0, vt) && vt == image + W_PROJECTILE && GET(bullet, 8, local) && local == key
           && GET(bullet, 0x170, group) && group == serial && GET(bullet, 0xce0, source)
           && source == actor;
}

static inline bool w_rounds(const Campaign *campaign, const WRef *actor_ref, uint64_t key,
                            uint32_t serial, bool native, WRelease *p, uint64_t ids[W_ROUNDS]) {
    TandemRead read = campaign->read;
    uintptr_t base, again, src;
    unsigned index = serial & 0x3fff;
    uint32_t nr, check;
    int32_t attack, which, alternate;
    uint8_t flags;
    uint64_t owner, copy[W_ROUNDS];
    float pose[12];
    if (index >= W_POOL || !GET(campaign->image, AC6_BULLET_RVA, p->manager)
        || !GET(p->manager, 0, p->pool) || !valid(p->pool) || !GET(p->manager, 0x20, base)
        || !valid(base))
        return false;
    p->key = key;
    p->actor = actor_ref->actor;
    p->owner = actor_ref->handle;
    p->serial = serial;
    p->group = base + W_GROUP * (uintptr_t)index;
    src = p->group + 0x480;
    if (!GET(p->group, 0x418, check) || check != serial || !GET(p->group, 0x41c, p->tag)
        || !GET(p->group, 0xac4, p->source)
        || (native ? (p->tag != serial || p->source != UINT32_MAX)
                   : (p->tag != p->source || p->tag == UINT32_MAX))
        || !GET(p->group, 0x434, flags) || !(flags & 1) || (native && (flags & 8))
        || !GET(p->group, 0x420, nr) || !nr || nr > W_ROUNDS
        || !field(read, p->group, 0x18, ids, nr * 8) || !GET(src, 0x10, owner) || owner != p->owner
        || !GET(src, 0, p->behavior) || p->behavior <= 0 || p->behavior >= 1000000000
        || !GET(src, 4, p->bullet) || p->bullet <= 0 || p->bullet >= 1000000000
        || !GET(src, 8, p->dummy) || !GET(src, 0x1c, attack) || attack != -1
        || !GET(src, 0x20, which) || which || !GET(src, 0x24, alternate) || alternate != -1
        || !GET(src, 0x2e0, p->node) || !GET(src, 0x628, p->hand) || !GET(src, 0x62c, p->lock)
        || !GET(src, 0x640, p->port) || !GET(src, 0x5f0, pose) || !GET(src, 0x120, p->kind)
        || p->kind > 5
        || (p->kind && p->kind < 4
            && (!GET(src, 0x128, p->target) || (uint32_t)p->target == UINT32_MAX)))
        return false;
    if (p->kind && p->kind < 4) {
        uintptr_t child;
        if (!GET(src, 0x130, child) || !GET(src, 0x180, p->bone) || !GET(src, 0x140, p->point))
            return false;
        p->component = !!child;
    } else if (p->kind >= 4) {
        if (!GET(src, 0x184, p->point) || !GET(src, 0x190, p->cell))
            return false;
    }
    double n = 0;
    for (unsigned j = 0; j < 3; j++) {
        float v = pose[4 * j + 2], t = pose[4 * j + 3];
        if (!isfinite(v) || !(fabs(t) < 1000000.))
            return false;
        n += v * (double)v;
        p->muzzle[j] = t;
        p->forward[j] = v;
    }
    if (!(n > .01 && n < 100.))
        return false;
    for (unsigned j = 0; j < 3; j++)
        p->forward[j] /= (float)sqrt(n);
    for (unsigned j = 0; j < nr; j++) {
        if (!w_round(read, campaign->image, p->pool, ids[j], serial, p->owner))
            return false;
        for (unsigned k = 0; k < j; k++)
            if ((ids[j] & 0x3fff) == (ids[k] & 0x3fff))
                return false;
    }
    p->rounds = nr;
    return GET(p->group, 0x418, check) && check == serial && GET(p->group, 0x41c, check)
           && check == p->tag && GET(p->group, 0xac4, check) && check == p->source
           && GET(p->group, 0x420, check) && check == nr
           && field(read, p->group, 0x18, copy, nr * 8) && !memcmp(ids, copy, nr * 8)
           && GET(src, 0x10, owner) && owner == p->owner && GET(p->manager, 0x20, again)
           && again == base && GET(p->manager, 0, again) && again == p->pool
           && GET(campaign->image, AC6_BULLET_RVA, again) && again == p->manager;
}

/* Projected rounds have no durable 'remote' flag. Replace that assumption
   with a positive origin: the exact accepted issue AND the unseen physical
   list obtained by pilot/weapons/receipt.h, independently reread in this lease.
   No packet, raw pool scan or serial by itself can register a projection. */
static inline bool w_arrived(const Campaign *campaign, const WRelease *p, const uint64_t *ids,
                             const LaunchClaim *claim, const LaunchMembers *members) {
    if (!claim || !members || !p->rounds || p->rounds > CR_MEMBERS || p->rounds != members->count
        || memcmp(ids, members->ids, p->rounds * 8) || !claim->room || claim->room != campaign->room
        || claim->epoch != campaign->epoch || claim->peer != campaign->peer_epoch
        || claim->scene != campaign->scene || !claim->revision
        || claim->revision != 1 + (uint64_t)p->revision
        || claim->revision != world_launch_revision() || campaign->now < claim->at
        || campaign->now - claim->at > CR_WINDOW_MS
        || claim->subject != (campaign->host ? W_PLAYER : p->key ^ ((uint64_t)p->lifetime << 32))
        || claim->actor != p->actor || claim->owner != p->owner || claim->manager != p->manager
        || claim->pool != p->pool || claim->group != p->group || claim->serial != p->serial
        || claim->tag != p->tag || claim->tag != p->source || claim->behavior != p->behavior
        || claim->bullet != p->bullet || claim->dummy != p->dummy || claim->kind != p->kind)
        return false;
    if (!p->kind)
        return true;
    if (p->kind < 4)
        return p->target == claim->target && p->component == claim->component
               && p->bone == claim->bone;
    double d = 0;
    for (unsigned i = 0; i < 3; i++) {
        double delta = p->point[i] - claim->point[i] * .001;
        d += delta * delta;
    }
    return p->cell == claim->scene && d < .09;
}

static inline bool w_alike(const WRelease *a, const WRelease *b) {
    /* A label can only DISQUALIFY an otherwise plausible
       collision duplicate. It never permits a looser impact match. */
    if (a->order && b->order && a->order != b->order)
        return false;
    if (!a->rounds || a->rounds != b->rounds || a->revision != b->revision || !a->lifetime
        || a->lifetime != b->lifetime || !w_recent(b->when, a->when, W_PAIR_MS)
        || a->manager != b->manager || a->pool != b->pool || a->owner != b->owner
        || a->actor != b->actor || a->key != b->key || a->serial == b->serial
        || a->behavior != b->behavior || a->bullet != b->bullet || a->dummy != b->dummy
        || (a->hand != b->hand && !(a->hand == 0 && b->hand == 255)) || a->node != b->node
        || a->lock != b->lock || a->port != b->port || a->kind != b->kind || a->target != b->target
        || a->component != b->component || a->bone != b->bone || a->cell != b->cell)
        return false;
    double d = 0, dot = 0, aim = 0;
    for (unsigned i = 0; i < 3; i++) {
        double gap = a->muzzle[i] - b->muzzle[i];
        double offset = a->point[i] - b->point[i];
        aim += offset * offset;
        dot += a->forward[i] * (double)b->forward[i];
        d += gap * gap;
    }
    /* The local-first predictor never cancels a hit. Here a false match
       could discard a real contact. Require the same narrow spatial
       envelope and near-parallel shot rather than the presentation cone. */
    return aim < .09 && d < .09 && dot >= .999;
}

/* Guard is held only over POD state. No engine call, memory probe or
   arbitrary callback is made under it. Local first => no suppression. */
static inline bool w_register(WRelease p, const uint64_t *ids, bool native) {
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return native;
    bool result = native;
    if (!atomic_load_explicit(&w_live_lease, memory_order_acquire) || w_lease.host
        || p.revision != atomic_load_explicit(&w_revision, memory_order_acquire)
        || w_lease.expires <= p.when)
        goto done;
    unsigned total = p.rounds;
    WMark *fresh[W_ROUNDS];
    p.rounds = 0;
    for (unsigned j = 0; j < total; j++) {
        WMark *mark = w_marks + (ids[j] & 0x3fff);
        if (mark->id == ids[j] && mark->owner == p.owner && mark->manager == p.manager
            && mark->revision == p.revision && mark->serial == p.serial)
            continue;
        *mark = (WMark){.id = ids[j],
                        .owner = p.owner,
                        .when = p.when,
                        .key = p.key,
                        .actor = p.actor,
                        .manager = p.manager,
                        .serial = p.serial,
                        .revision = p.revision,
                        .tag = p.tag,
                        .source = p.source,
                        .behavior = p.behavior,
                        .bullet = p.bullet,
                        .dummy = p.dummy};
        fresh[p.rounds++] = mark;
    }
    if (!p.rounds) {
        result = false;
        goto done;
    }
    if (!native) {
        w_offers[w_next++ % W_ECHO] = p;
        atomic_fetch_add_explicit(&w_seen, 1, memory_order_relaxed);
    } else {
        WRelease *match = NULL;
        for (unsigned j = 0; j < W_ECHO; j++)
            if (w_alike(&w_offers[j], &p)) {
                if (match)
                    goto done; /* several plausible releases: no unique proof */
                match = w_offers + j;
            }
        if (match) {
            match->rounds = 0;
            for (unsigned j = 0; j < p.rounds; j++)
                fresh[j]->echo = true;
            atomic_fetch_add_explicit(&w_pairs, 1, memory_order_relaxed);
            result = false;
        }
    }
done:
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    return result;
}

#include "world/controller/combat/contact_origin.h"

/* The host remembers only rounds which had already materialized while
   the wing was in control. A later child in the same group is NOT proof.
   w_cancel invalidates the exact same revision as the ordinary echo path. */
static inline void w_register_wing(const Campaign *campaign, const LaunchClaim *claim,
                                   const LaunchMembers *members) {
    bool observed = false;
    uint32_t serial = claim->serial;
    WRelease p = {.revision = atomic_load_explicit(&w_revision, memory_order_acquire)};
    WRef actor_ref = {.actor = campaign->guest->actor, .handle = campaign->guest->handle};
    uint64_t ids[W_ROUNDS];
    if (!campaign->host || campaign->peer_down || !w_anchors(campaign)
        || !w_rounds(campaign, &actor_ref, W_PLAYER, serial, false, &p, ids)
        || !w_arrived(campaign, &p, ids, claim, members) || !w_anchors(campaign))
        return;
    p.when = w_clock();
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return;
    if (atomic_load_explicit(&w_live_lease, memory_order_acquire) && w_lease.host
        && !w_lease.peer_down && w_lease.expires > p.when
        && w_lease.partner.actor == actor_ref.actor && w_lease.partner.handle == actor_ref.handle
        && p.revision == atomic_load_explicit(&w_revision, memory_order_acquire)) {
        observed = true;
        for (unsigned j = 0; j < p.rounds; j++) {
            WMark *mark = w_marks + (ids[j] & 0x3fff);
            if (mark->id == ids[j] && mark->revision == p.revision && mark->manager == p.manager
                && mark->serial == serial)
                continue;
            *mark = (WMark){.id = ids[j],
                            .owner = p.owner,
                            .when = p.when,
                            .key = W_PLAYER,
                            .actor = p.actor,
                            .manager = p.manager,
                            .serial = p.serial,
                            .revision = p.revision,
                            .tag = p.tag,
                            .source = p.source,
                            .behavior = p.behavior,
                            .bullet = p.bullet,
                            .dummy = p.dummy};
            atomic_fetch_add_explicit(&w_airborne, 1, memory_order_relaxed);
        }
    }
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    if (observed)
        oc_record(campaign, &p, ids, claim->release);
}

/* Only direct projectile hits with locally resolved owner and victim qualify. Check the reciprocal
 * associations. */
static inline bool w_direct(const WLease *lease, const Campaign *campaign, unsigned revision,
                            uintptr_t damage, uintptr_t source, uintptr_t hit, uintptr_t victim) {
    TandemRead read = lease->read;
    uintptr_t owner, modules, bullet, mgr, pool, base, again, slot;
    uint64_t id, h;
    uint32_t serial, tag, count;
    uint8_t flags;
    if (!valid(source) || source == lease->pilot.actor
        || (lease->host ? (source != lease->partner.actor || victim == lease->pilot.actor
                           || victim == lease->partner.actor || !lease->peer_down)
                        : (source == lease->partner.actor || victim != lease->pilot.actor))
        || !GET(hit, 0x1f0, again) || again != victim || !GET(hit, 0x1e8, bullet)
        || !GET(bullet, 8, id) || (id & 0x3fff) >= W_POOL || !GET(victim, 0x320, modules)
        || !GET(modules, 0xa0, owner) || owner != damage
        || (!lease->host && !w_owned(lease->image, read, damage, W_AC_DAMAGE, victim))
        || !GET(source, 8, h) || !GET(source, 0x10, slot) || !GET(lease->image, AC6_BULLET_RVA, mgr)
        || !GET(mgr, 0, pool) || !valid(pool) || bullet != pool + (id & 0x3fff) * W_INST
        || !GET(mgr, 0x20, base) || !valid(base) || !GET(bullet, 0x170, serial)
        || (serial & 0x3fff) >= W_POOL
        || atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return false;
    WMark mark = w_marks[id & 0x3fff];
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    if ((lease->host ? (mark.echo || mark.key != W_PLAYER || mark.owner != lease->partner.handle
                        || mark.tag != mark.source || mark.source == UINT32_MAX)
                     : !mark.echo)
        || mark.id != id || mark.revision != revision || mark.owner != h || mark.actor != source
        || mark.manager != mgr || mark.serial != serial
        || !w_recent(w_clock(), mark.when, W_RESIDENCE_MS))
        return false;
    uintptr_t group = base + (serial & 0x3fff) * W_GROUP;
    int32_t profile[3];
    uint64_t members[W_ROUNDS];
    if (!GET(group, 0x418, tag) || tag != serial || !GET(group, 0x41c, tag) || tag != mark.tag
        || !GET(group, 0xac4, tag) || tag != mark.source || !GET(group, 0x434, flags)
        || !(flags & 1) || (!lease->host && (flags & 8)) || !GET(group, 0x480, profile)
        || profile[0] != mark.behavior || profile[1] != mark.bullet || profile[2] != mark.dummy
        || !GET(group, 0x490, h) || h != mark.owner || !GET(group, 0x420, count) || !count
        || count > W_ROUNDS || !field(read, group, 0x18, members, count * 8))
        return false;
    unsigned occurrences = 0;
    for (unsigned j = 0; j < count; j++)
        if (members[j] == id)
            occurrences++;
    if (occurrences != 1 || !w_round(read, lease->image, pool, id, serial, mark.owner)
        || !GET(group, 0x418, tag) || tag != serial || !GET(lease->image, AC6_BULLET_RVA, again)
        || again != mgr || !GET(mgr, 0, again) || again != pool || !GET(mgr, 0x20, again)
        || again != base || !GET(damage, 8, again) || again != victim || !GET(hit, 0x1f0, again)
        || again != victim || !GET(hit, 0x1e8, again) || again != bullet || !w_anchors(campaign))
        return false;
    if (lease->host)
        return true; /* requesting caller has bound the NPC */
    for (unsigned k = 0; k < lease->count; k++) {
        const WArea *area = lease->areas + k;
        if (area->map >= W_MAPS || slot < area->slots)
            continue;
        uintptr_t delta = slot - area->slots;
        if (delta % 16 || delta / 16 >= w_maps[area->map].count)
            continue;
        WSlot s;
        WRef actor_ref;
        return w_slots[w_maps[area->map].first + delta / 16] == mark.key
               && w_area_same(lease->image, read, &lease->maps, area) && GET(slot, 0, s)
               && s.actor == source
               && w_bind(campaign, area, (unsigned)(delta / 16), &s, &actor_ref)
               && actor_ref.handle == mark.owner
               && w_round(read, lease->image, pool, id, serial, actor_ref.handle)
               && atomic_load_explicit(&w_live_lease, memory_order_acquire)
               && revision == atomic_load_explicit(&w_revision, memory_order_acquire)
               && lease->expires > w_clock();
    }
    return false;
}
#endif
