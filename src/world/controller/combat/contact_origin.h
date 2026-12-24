#ifndef STATION_CONTACT_ORIGIN_H
#define STATION_CONTACT_ORIGIN_H

/* a diagnostic trail for a wing pilot's direct rounds. Independent
   of the gameplay marks, escrow and damage decision. An absent observation
   has no meaning: melee, blast, reused groups and projectiles whose first
   collision precedes the scan can be invisible to this witness. */
typedef struct {
    uint64_t id, owner, when, label;
    uintptr_t manager, actor;
    uint32_t group, revision, tag, source;
    int32_t behavior, bullet, dummy;
    bool host;
} OCOrigin;

static struct {
    atomic_bool busy;
    OCOrigin known[W_POOL];
} oc_source;

/* This label is local evidence, never carried into a game call or sent.
   A member number distinguishes local pellets, not their order on the
   other computer. Only the launch itself is comparable between owners. */
static void oc_record(const Campaign *campaign, const WRelease *p, const uint64_t *ids,
                      uint32_t release) {
    if (!release || !p->rounds || p->rounds > W_ROUNDS || !campaign->report
        || p->revision != atomic_load(&w_revision) || !atomic_load(&w_live_lease))
        return;
    if (atomic_exchange_explicit(&oc_source.busy, true, memory_order_acquire))
        return;
    uint64_t now = w_clock();
    unsigned recorded = 0;
    for (unsigned j = 0; j < p->rounds; j++) {
        unsigned slot = (unsigned)ids[j] & 0x3fff;
        if (slot >= W_POOL)
            continue;
        OCOrigin *o = oc_source.known + slot;
        if (o->revision == p->revision && o->id == ids[j] && o->manager == p->manager
            && o->group == p->serial && o->owner == p->owner) {
            /* A second attribution to the same resident round is ambiguous.
               Do not refresh the evidence or relabel an older child. */
            if ((uint32_t)o->label != release)
                o->label = 0;
            continue;
        }
        *o = (OCOrigin){.id = ids[j],
                        .manager = p->manager,
                        .actor = p->actor,
                        .owner = p->owner,
                        .when = now,
                        .label = release | ((uint64_t)(j + 1) << 32) | ((uint64_t)p->rounds << 40),
                        .host = campaign->host,
                        .group = p->serial,
                        .revision = p->revision,
                        .tag = p->tag,
                        .source = p->source,
                        .behavior = p->behavior,
                        .bullet = p->bullet,
                        .dummy = p->dummy};
        ++recorded;
    }
    atomic_store_explicit(&oc_source.busy, false, memory_order_release);
    if (recorded)
        campaign->report("oc.resident", release, recorded, p->rounds);
}

/* No lock shared with the collision policy. Recheck the complete local
   instance and its actual membership, source and victim. Never correlate
   by elapsed time, actor proximity, AP amount or a weapon ID alone. */
static uint64_t oc_label(const WContact *contact, uintptr_t source, enum WDispatch dispatch) {
    if ((dispatch != W_HOST_HIT && dispatch != W_GUARDED) || contact->referral || contact->inherited
        || !contact->read || !contact->hit || !contact->ref.actor)
        return 0;
    TandemRead read = contact->read;
    uintptr_t bullet, victim, mgr, base, pool, again;
    uint64_t id, owner;
    if (!GET(contact->hit, 0x1f0, victim) || victim != contact->ref.actor
        || !GET(contact->hit, 0x1e8, bullet) || !valid(bullet) || !GET(bullet, 8, id) || !id
        || (id & 0x3fff) >= W_POOL
        || atomic_exchange_explicit(&oc_source.busy, true, memory_order_acquire))
        return 0;
    OCOrigin o = oc_source.known[id & 0x3fff];
    atomic_store_explicit(&oc_source.busy, false, memory_order_release);
    if (o.host != (dispatch == W_HOST_HIT) || !o.label || o.revision != contact->revision
        || o.id != id || o.actor != source || (o.group & 0x3fff) >= W_POOL
        || !w_recent(w_clock(), o.when, W_RESIDENCE_MS) || !GET(source, 8, owner)
        || owner != o.owner || !GET(w_image, AC6_BULLET_RVA, mgr) || mgr != o.manager
        || !GET(mgr, 0, pool) || !valid(pool) || bullet != pool + (id & 0x3fff) * W_INST
        || !GET(mgr, 0x20, base) || !valid(base))
        return 0;
    uintptr_t g = base + (o.group & 0x3fff) * W_GROUP;
    uint32_t serial, tag, back, n;
    uint8_t flags;
    uint64_t ids[W_ROUNDS];
    int32_t profile[3];
    if (!GET(g, 0x418, serial) || serial != o.group || !GET(g, 0x41c, tag) || tag != o.tag
        || !GET(g, 0xac4, back) || back != o.source || !GET(g, 0x434, flags) || !(flags & 1)
        || (!o.host && (flags & 8)) || !GET(g, 0x480, profile) || profile[0] != o.behavior
        || profile[1] != o.bullet || profile[2] != o.dummy || !GET(g, 0x490, owner)
        || owner != o.owner || !GET(g, 0x420, n) || !n || n > W_ROUNDS
        || !field(read, g, 0x18, ids, n * 8))
        return 0;
    unsigned copies = 0;
    for (unsigned j = 0; j < n; j++)
        copies += ids[j] == id;
    if (copies != 1 || !w_round(read, w_image, pool, id, o.group, o.owner) || !GET(g, 0x418, serial)
        || serial != o.group || !GET(g, 0x420, serial) || serial != n
        || !GET(w_image, AC6_BULLET_RVA, again) || again != o.manager || !GET(mgr, 0, again)
        || again != pool || !GET(mgr, 0x20, again) || again != base
        || !GET(contact->hit, 0x1e8, again) || again != bullet || !GET(contact->hit, 0x1f0, again)
        || again != victim || !GET(contact->ref.damage, 8, again) || again != victim
        || contact->revision != atomic_load(&w_revision))
        return 0;
    return o.label;
}
#endif
