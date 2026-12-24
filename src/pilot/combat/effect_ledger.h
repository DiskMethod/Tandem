#ifndef TANDEM_EFFECT_LEDGER_H
#define TANDEM_EFFECT_LEDGER_H

/* Observations only. Nothing here is consulted by projectile admission,
   damage policy or campaign progression. Keep actual group and instance
   identities on this computer. Cross-screen comparisons use host ordinal,
   placement incarnation, action entry and behavior, never wall time. */
enum {
    CY_AUTHORED = 1,
    CY_LOCAL,
    CY_SUBMITTED,
    CY_UNKNOWN,
    CY_WATCH = 64,
    CY_RESERVED = 16,
    CY_EXPIRES = 12000
};

typedef struct {
    uint64_t actor, when, revision, order, owner;
    uint32_t number, group, release;
    int32_t behavior, bullet;
    unsigned origin;
} CYObservation;

typedef struct {
    uint32_t number;
    uint64_t due;
} CYTail;

typedef struct {
    uint64_t actor;
    int32_t behavior, bullet;
    unsigned groups, members;
} CYFamily;

static struct {
    struct {
        uint64_t id;
        uint32_t number;
    } round[CAP_GROUPS];

    CYObservation obs[CAP_GROUPS];
    CYTail watch[CY_WATCH];
    CYFamily family[12];
    unsigned named, next, core, cursor, omitted, unsampled, physical;
    uint64_t rate;
} cy;

static void cy_reset(void) {
    memset(&cy, 0, sizeof cy);
}

static uint32_t cy_add(const Campaign *campaign, CYObservation row, const LaunchMembers *seen) {
    if (!campaign->report || !seen->count || seen->count > CR_MEMBERS || !row.revision || !row.owner
        || row.actor < CS_NPC || (row.group & CS_KEY_BITS) >= CAP_GROUPS || cy.named == UINT32_MAX)
        return 0;
    row.number = ++cy.named;
    row.when = campaign->now;
    cy.obs[row.number % CAP_GROUPS] = row;
    for (unsigned j = 0; j < seen->count; j++) {
        uint64_t id = seen->ids[j];
        unsigned i = id & CS_KEY_BITS;
        if (!id || i >= CAP_GROUPS)
            continue;
        /* Never assign two different launches to a retained child. */
        if (cy.round[i].id == id) {
            cy.round[i].number = 0;
            continue;
        }
        cy.round[i].id = id;
        cy.round[i].number = row.number;
    }
    bool graph = td_core_action(row.behavior) || td_volley(row.behavior);
    if (graph || row.origin == CY_SUBMITTED) {
        unsigned j =
            graph ? cy.core++ % CY_RESERVED : CY_RESERVED + cy.next++ % (CY_WATCH - CY_RESERVED);
        cy.watch[j] = (CYTail){row.number, campaign->now + 100};
        if (!cy.rate || campaign->now < cy.rate || campaign->now - cy.rate >= 250) {
            cy.rate = campaign->now;
            cy.physical = 0;
        }
        if ((graph || seen->count > 4) && cy.physical < (graph ? 24u : 8u)) {
            ++cy.physical;
            campaign->report("ol.physical", row.number, ((int64_t)row.release << 4) | row.origin,
                             seen->count);
            campaign->report("ol.subject", row.number, (uint32_t)row.actor,
                             (uint32_t)(row.actor >> 32));
            campaign->report("ol.profile", row.number, row.behavior, row.bullet);
        }
    }
    return row.number;
}

static uint32_t cy_local(const Campaign *campaign, const CShot *shot, const LaunchView *view,
                         const LaunchMembers *seen, uint32_t release) {
    return cy_add(campaign,
                  (CYObservation){.actor = shot->actor,
                                  .order = shot->order,
                                  .group = view->serial,
                                  .owner = view->owner,
                                  .behavior = view->behavior,
                                  .bullet = view->bullet,
                                  .release = release,
                                  .revision = world_launch_revision(),
                                  .origin = campaign->host ? CY_AUTHORED : CY_LOCAL},
                  seen);
}

static void cy_resident(const Campaign *campaign, const LaunchClaim *claim,
                        const LaunchMembers *seen) {
    cy_add(campaign,
           (CYObservation){.actor = claim->subject,
                           .order = claim->order,
                           .group = claim->serial,
                           .owner = claim->owner,
                           .behavior = claim->behavior,
                           .bullet = claim->bullet,
                           .release = claim->release,
                           .revision = claim->revision,
                           .origin = CY_SUBMITTED},
           seen);
}

/* Group identities are exact, not hit counts. Keep the noisy families
   (including child groups without an admissible launch) in fixed bins.
   Report overflow, not thousands of log lines during an effect storm. */
static void cy_unrouted(const Campaign *campaign, const LaunchView *view, uint64_t actor,
                        const LaunchMembers *seen, bool whole) {
    if (!campaign->report)
        return;
    if (!view) {
        ++cy.unsampled;
        return;
    }
    if (whole)
        cy_add(campaign,
               (CYObservation){.actor = actor,
                               .owner = view->owner,
                               .group = view->serial,
                               .behavior = view->behavior,
                               .bullet = view->bullet,
                               .revision = world_launch_revision(),
                               .origin = CY_UNKNOWN},
               seen);
    for (unsigned j = 0; j < sizeof cy.family / sizeof cy.family[0]; j++) {
        CYFamily *p = &cy.family[j];
        if (!p->groups)
            *p = (CYFamily){.actor = actor, .behavior = view->behavior, .bullet = view->bullet};
        if (p->actor != actor || p->behavior != view->behavior || p->bullet != view->bullet)
            continue;
        ++p->groups;
        if (whole)
            p->members += seen->count;
        return;
    }
    ++cy.omitted;
}

static void cy_totals(const Campaign *campaign) {
    if (!campaign->report)
        return;
    for (unsigned j = 0; j < sizeof cy.family / sizeof cy.family[0]; j++) {
        CYFamily *p = &cy.family[j];
        if (!p->groups)
            continue;
        campaign->report("ol.unrouted", j, p->behavior, p->bullet);
        campaign->report("ol.unrouted-actor", j, (uint32_t)p->actor, (uint32_t)(p->actor >> 32));
        campaign->report("ol.unrouted-count", j, p->groups, p->members);
        *p = (CYFamily){0};
    }
    if (cy.omitted || cy.unsampled)
        campaign->report("ol.unrouted-gap", cy.omitted, cy.unsampled, campaign->mission);
    cy.omitted = cy.unsampled = 0;
}

static void cy_twin(uint32_t number, const CShot *shot) {
    CYObservation *p = cy.obs + number % CAP_GROUPS;
    if (p->number == number && p->origin == CY_LOCAL && p->actor == shot->actor
        && p->behavior == shot->behavior && !p->release)
        p->release = shot->serial;
}

/* A hit can precede first observation or be indirect. Neither earns a
   guessed parent. A positive result must still name this exact round,
   actor handle, group generation, pool, session and world revision. */
void launch_price(const Campaign *campaign, const LaunchImpact *hit, unsigned event) {
    unsigned i = hit->key & CS_KEY_BITS;
    if (!campaign->report || !same(campaign) || state.baseline || !state.ready || !hit->key
        || i >= CAP_GROUPS || hit->pool != state.pool || hit->manager != state.manager
        || cy.round[i].id != hit->key)
        return;
    uint32_t n = cy.round[i].number;
    const CYObservation *p = cy.obs + n % CAP_GROUPS;
    if (!n || p->number != n || p->group != hit->group || p->owner != hit->owner
        || (hit->bullet && (p->behavior != hit->behavior || p->bullet != hit->bullet))
        || p->revision != world_launch_revision() || campaign->now < p->when
        || campaign->now - p->when > CY_EXPIRES)
        return;
    campaign->report("ol.cost", event, ((int64_t)p->release << 4) | p->origin, n);
    campaign->report("ol.cost-action", event, p->behavior, p->bullet);
    campaign->report("ol.cost-actor", event, (uint32_t)p->actor, (uint32_t)(p->actor >> 32));
    if (p->order)
        campaign->report("ol.cost-order", event, (uint32_t)(p->order >> 32), (uint32_t)p->order);
}

/* Follow only a few recent AC expansions and submitted groups per scan.
   Report a retired identity, not a claim that a rendering effect is over.
   A failed read, eviction, pause or changed lease proves nothing. */
static void cy_lifetimes(const Campaign *campaign) {
    if (!campaign->report || state.baseline || !cy.named)
        return;
    TandemRead read = campaign->read;
    unsigned budget = 6;
    for (unsigned j = 0; j < CY_WATCH && budget; j++) {
        CYTail *w = cy.watch + cy.cursor++ % CY_WATCH;
        if (!w->number || campaign->now < w->due)
            continue;
        const CYObservation *p = cy.obs + w->number % CAP_GROUPS;
        if (!same(campaign) || p->number != w->number || p->revision != world_launch_revision()
            || campaign->now < p->when || campaign->now - p->when > CY_EXPIRES) {
            w->number = 0;
            continue;
        }
        --budget;
        w->due = campaign->now + 140;
        uintptr_t base;
        uint32_t serial, n, again;
        uint64_t owner;
        uint8_t flags;
        if (!GET(state.manager, 0x20, base) || !valid(base))
            continue;
        uintptr_t g = base + (p->group & CS_KEY_BITS) * GROUP_BYTES;
        if (!GET(g, 0x418, serial) || !GET(g, 0x434, flags) || !GET(g, 0x490, owner)
            || !GET(g, 0x420, n) || !GET(g, 0x418, again) || again != serial)
            continue;
        uint64_t age = campaign->now - p->when;
        if (serial != p->group || owner != p->owner || !(flags & 1)) {
            if (age >= 500 || td_core_action(p->behavior) || td_volley(p->behavior))
                campaign->report("ol.retired", p->number, age, p->release);
            w->number = 0;
        } else if (age >= 500 && n <= CR_MEMBERS) {
            campaign->report("ol.tail", p->number, age, n);
            campaign->report("ol.tail-kind", p->number, p->behavior, p->release);
            w->due = campaign->now + 1000;
        }
    }
}
#endif
