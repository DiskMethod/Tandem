#ifndef TANDEM_PLAYER_RECEIPT_H
#define TANDEM_PLAYER_RECEIPT_H

/* Local engine thread only. The shape is verified at submission, and again
   at the appearance of a genuinely new round. The group scheduler clears
   bit 3 of +434 after an ATTEMPT, even an unsuccessful one. Neither that
   bit nor the returned serial is a durable receipt. */
enum { CR_TICKETS = 128, CR_BUDGET = 64, CR_ROUND_TYPE = LAUNCH_INSTANCE_TYPE };

static void cy_resident(const Campaign *, const LaunchClaim *, const LaunchMembers *);

typedef struct {
    LaunchClaim claim;
    LaunchMembers before;
    bool active, reused, overlap;
} CRPending;

typedef struct {
    CRPending pending[CR_TICKETS];
    unsigned next, cursor, live;
    unsigned confirmed, rounds, late, unseen, invalid, overlap, full;
    unsigned locked, changed, owner, other, retained, overflow;
} CRBook;

enum CRStep { CR_WAIT, CR_BIRTH, CR_INVALID, CR_EXPIRED };

typedef struct {
    LaunchMembers all;
    unsigned born;
    uint8_t kind;
    bool component;
    uint64_t target;
    int32_t bone;
    float point[3];
    uint32_t cell;
} CRRead;

static bool cr_scope(const Campaign *campaign, const LaunchClaim *claim) {
    return claim->room && claim->room == campaign->room && claim->epoch == campaign->epoch
           && claim->peer == campaign->peer_epoch && claim->scene == campaign->scene
           && campaign->engine && campaign->world && campaign->synced && campaign->linked
           && campaign->guest && campaign->now >= claim->at
           && campaign->now - claim->at <= CR_WINDOW_MS;
}

static bool cr_group(TandemRead read, uintptr_t image, const LaunchClaim *claim) {
    uint32_t serial, tag, source;
    uint8_t flags;
    uint64_t owner;
    int32_t profile[3];
    uintptr_t mgr, pool;
    return (claim->serial & CS_KEY_BITS) < CAP_GROUPS && claim->owner && claim->owner != UINT64_MAX
           && GET(image, AC6_BULLET_RVA, mgr) && mgr == claim->manager && GET(mgr, 0, pool)
           && pool == claim->pool && group_identity(read, mgr, claim->group, claim->serial)
           && GET(claim->actor, 8, owner) && owner == claim->owner
           && GET(claim->group, 0x418, serial) && serial == claim->serial
           && GET(claim->group, 0x434, flags) && (flags & 1) && GET(claim->group, 0x41c, tag)
           && tag == claim->tag && tag != UINT32_MAX && GET(claim->group, 0xac4, source)
           && source == tag && GET(claim->group, 0x490, owner) && owner == claim->owner
           && GET(claim->group, 0x480, profile) && profile[0] == claim->behavior
           && profile[1] == claim->bullet && profile[2] == claim->dummy;
}

static bool cr_keys(TandemRead read, uintptr_t group, LaunchMembers *out) {
    return GET(group, 0x420, out->count) && out->count <= CR_MEMBERS
           && (!out->count || field(read, group, 0x18, out->ids, out->count * 8));
}

static bool cr_same(const LaunchMembers *a, const LaunchMembers *b) {
    return a->count == b->count && !memcmp(a->ids, b->ids, a->count * 8);
}

static bool cr_aim(TandemRead read, uintptr_t group, CRRead *r) {
    uintptr_t child = 0;
    if (!GET(group, 0x5a0, r->kind) || r->kind > 5)
        return false;
    if (r->kind && r->kind < 4) {
        if (!GET(group, 0x5a8, r->target) || !GET(group, 0x5b0, child)
            || !GET(group, 0x600, r->bone))
            return false;
    } else if (r->kind >= 4) {
        if (!GET(group, 0x604, r->point) || !GET(group, 0x610, r->cell))
            return false;
    }
    r->component = !!child;
    return true;
}

static bool cr_agrees(const LaunchClaim *claim, const CRRead *r) {
    if (claim->kind != r->kind)
        return false;
    if (!claim->kind)
        return true;
    if (claim->kind < 4)
        return r->target == claim->target && r->component == claim->component
               && r->bone == claim->bone;
    double d = 0;
    for (unsigned j = 0; j < 3; j++) {
        double delta = r->point[j] - claim->point[j] * .001;
        d += delta * delta;
    }
    return r->cell == claim->scene && d < .09;
}

static enum CRStep cr_sample(const Campaign *campaign, const CRPending *p, CRRead *r) {
    TandemRead read = campaign->read;
    const LaunchClaim *claim = &p->claim;
    if (!cr_scope(campaign, claim))
        return CR_EXPIRED;
    if (p->overlap)
        return CR_WAIT;
    /* Waiting on zero rounds is common. Don't sweep the pool for it. */
    if (!cr_keys(read, claim->group, &r->all))
        return CR_INVALID;
    if (!r->all.count) {
        uint32_t serial;
        return GET(claim->group, 0x418, serial) && serial == claim->serial ? CR_WAIT : CR_INVALID;
    }
    if (!cr_group(read, campaign->image, claim) || !cr_aim(read, claim->group, r))
        return CR_INVALID;
    uint64_t occupied[16] = {0};
    for (unsigned i = 0; i < r->all.count; i++) {
        uint64_t id = r->all.ids[i], key, owner;
        unsigned index = (unsigned)(id & CS_KEY_BITS);
        uint32_t serial;
        if (!id || index >= CAP_GROUPS || (occupied[index / 64] & (UINT64_C(1) << (index % 64))))
            return CR_INVALID;
        occupied[index / 64] |= UINT64_C(1) << (index % 64);
        uintptr_t round = claim->pool + index * SHOT_BYTES, vt;
        if (!GET(round, 0, vt) || vt != campaign->image + CR_ROUND_TYPE || !GET(round, 8, key)
            || id != key || !GET(round, 0x170, serial) || serial != claim->serial
            || !GET(round, 0xce0, owner) || owner != claim->owner || !GET(round, 8, key)
            || id != key)
            return CR_INVALID;
        bool seen = false;
        for (unsigned j = 0; j < p->before.count; j++)
            if (id == p->before.ids[j]) {
                seen = true;
                break;
            }
        if (!seen)
            r->born++;
    }
    CRRead again = {0};
    if (!cr_keys(read, claim->group, &again.all) || !cr_same(&again.all, &r->all)
        || !cr_aim(read, claim->group, &again) || again.kind != r->kind || again.target != r->target
        || again.bone != r->bone || again.component != r->component || again.cell != r->cell
        || memcmp(again.point, r->point, sizeof(r->point))
        || !cr_group(read, campaign->image, claim))
        return CR_INVALID;
    return r->born ? CR_BIRTH : CR_WAIT;
}

static void cr_forget(CRBook *b) {
    if (!b->live)
        return;
    b->unseen += b->live;
    b->live = 0;
    for (unsigned i = 0; i < CR_TICKETS; i++)
        b->pending[i].active = false;
}

/* Called on an accepted LOCAL result. A second writer to a still-pending
   group invalidates both attributions for the entire remaining window. */
static CRPending *cr_begin(CRBook *b, const LaunchClaim *claim, const LaunchMembers *prior) {
    if (prior && (!prior->count || prior->count > CR_MEMBERS)) {
        b->invalid++;
        return NULL;
    }
    unsigned free_slot = b->live ? CR_TICKETS : b->next;
    for (unsigned j = 0; b->live && j < CR_TICKETS; j++) {
        unsigned i = (b->next + j) % CR_TICKETS;
        CRPending *p = b->pending + i;
        if (!p->active) {
            if (free_slot == CR_TICKETS)
                free_slot = i;
            continue;
        }
        if (p->claim.serial == claim->serial && p->claim.manager == claim->manager) {
            b->overlap++;
            p->overlap = true;
            p->claim.at = claim->at;
            return NULL;
        }
    }
    if (free_slot == CR_TICKETS) {
        b->full++;
        return NULL;
    }
    CRPending *p = b->pending + free_slot;
    p->claim = *claim;
    p->active = true;
    p->overlap = false;
    p->reused = prior != NULL;
    p->before.count = prior ? prior->count : 0;
    if (prior)
        memcpy(p->before.ids, prior->ids, prior->count * 8);
    b->next = (free_slot + 1) % CR_TICKETS;
    b->live++;
    return p;
}

static void cr_observe(CRBook *b, const Campaign *campaign, CRPending *p) {
    const LaunchClaim *claim = &p->claim;
    CRRead r = {0};
    enum CRStep step = cr_sample(campaign, p, &r);
    if (step == CR_WAIT)
        return;
    p->active = false;
    b->live--;
    if (step == CR_INVALID) {
        b->invalid++;
        return;
    }
    if (step == CR_EXPIRED) {
        b->unseen++;
        return;
    }
    b->confirmed++;
    b->rounds += r.born;
    if (campaign->now != claim->at)
        b->late++;
    bool same = cr_agrees(claim, &r);
    if (!p->reused && claim->subject >= CS_NPC)
        cy_resident(campaign, claim, &r.all);
    if (claim->subject >= CS_NPC)
        world_trace_aim(campaign, claim->subject, claim->release, same ? WA_RESIDENT : WA_CHANGED,
                        r.kind, r.target);
    if (!same) {
        b->changed++;
        if (r.kind > 0 && r.kind < 4 && r.target == claim->owner)
            b->owner++;
        else
            b->other++;
        return; /* AC6 may legitimately reselect. Never fire again. */
    }
    if (r.kind > 0 && r.kind < 4)
        b->locked++;
    /* Old group children can corroborate a new release but cannot prove
       their exact origin. Do not supply contact credit for a reused group. */
    if (p->reused) {
        b->retained++;
        return;
    }
    if (claim->revision
        && (claim->subject >= CS_NPC || (claim->subject == CS_PILOT && campaign->host)))
        world_note_arrival(campaign, claim, &r.all);
}

static void cr_tick(CRBook *b, const Campaign *campaign) {
    unsigned work = 0;
    for (unsigned j = 0; j < CR_TICKETS && b->live && work < CR_BUDGET; j++) {
        CRPending *p = b->pending + b->cursor;
        b->cursor = (b->cursor + 1) % CR_TICKETS;
        if (p->active) {
            cr_observe(b, campaign, p);
            work++;
        }
    }
}
#endif
