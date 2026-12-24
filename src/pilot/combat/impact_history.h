#ifndef TANDEM_IMPACT_HISTORY_H
#define TANDEM_IMPACT_HISTORY_H
#include "game/launch_layout.h"

/* The amount in an impact result, the requested AP debit and the
   observed change are three different things. Never add the two streams:
   the game may issue a debit inside an ordinary contact. This channel has
   no say in whether a hit, a debit or a knockout is accepted. */
typedef struct {
    LaunchImpact hit;
    uint64_t life, when;
    uint32_t before, request, after;
    uint8_t route;
} CIPrice;

enum { CI_MAX = 40, CI_CONTACT = 5 };

static struct {
    atomic_bool busy;
    atomic_uint missed;
    CIPrice slot[CI_MAX];
    unsigned filled, number;
} ci;

/* A contact may be the first AND last appearance of a round between
   scanner turns. Capture the direct group parameters while they still
   exist. They don't identify a parent/host release or grant a permit. */
static void ci_profile(TandemRead read, LaunchImpact *p) {
    uintptr_t base, again;
    uint32_t serial, count, n;
    uint64_t owner, ids[CR_MEMBERS];
    uint8_t flags;
    int32_t params[2], check[2];
    if (!GET(p->manager, 0x20, base) || !valid(base))
        return;
    uintptr_t g = base + (p->group & 0x3fff) * GROUP_BYTES;
    if (!GET(g, 0x418, serial) || serial != p->group || !GET(g, 0x490, owner) || owner != p->owner
        || !GET(g, 0x434, flags) || !(flags & 1) || !GET(g, 0x480, params) || params[0] < -1
        || params[0] >= 1000000000 || params[1] <= 0 || params[1] >= 1000000000
        || !GET(g, 0x420, count) || !count || count > CR_MEMBERS
        || !field(read, g, 0x18, ids, count * sizeof(ids[0])))
        return;
    unsigned at = 0;
    while (at < count && ids[at] != p->key)
        ++at;
    if (at == count || !GET(g, 0x420, n) || n != count || !GET(g, 0x18 + at * 8, owner)
        || owner != p->key || !GET(g, 0x490, owner) || owner != p->owner || !GET(g, 0x480, check)
        || memcmp(params, check, sizeof check) || !GET(g, 0x418, serial) || serial != p->group
        || !GET(p->manager, 0x20, again) || again != base)
        return;
    p->behavior = params[0];
    p->bullet = params[1];
}

/* Match the victim, owner and exact instance in the currently bound
   pool. A blast without this evidence remains an unattributed cost. */
static LaunchImpact ci_origin(const CRPair *v, uintptr_t source, uintptr_t result) {
    TandemRead read = v->read;
    LaunchImpact out = {0};
    uintptr_t victim, bullet, vt, again;
    uint32_t serial;
    uint64_t owner, id;
    if (valid(source) && GET(result, 0x1f0, victim) && victim == v->ac[0].actor
        && GET(result, 0x1e8, bullet) && valid(bullet) && GET(bullet, 0, vt)
        && vt == v->image + LAUNCH_INSTANCE_TYPE && GET(bullet, 8, out.key) && out.key
        && (out.key & 0x3fff) < CAP_GROUPS && GET(v->image, AC6_BULLET_RVA, out.manager)
        && GET(out.manager, 0, out.pool) && valid(out.pool)
        && bullet == out.pool + (out.key & 0x3fff) * SHOT_BYTES && GET(bullet, 0x170, out.group)
        && (out.group & 0x3fff) < CAP_GROUPS && GET(source, 8, out.owner) && out.owner
        && GET(bullet, 0xce0, owner) && owner == out.owner && GET(bullet, 8, id) && id == out.key
        && GET(bullet, 0x170, serial) && serial == out.group && GET(result, 0x1e8, again)
        && again == bullet && GET(result, 0x1f0, again) && again == victim && GET(source, 8, owner)
        && owner == out.owner && GET(out.manager, 0, again) && again == out.pool) {
        ci_profile(read, &out);
        if (GET(bullet, 8, id) && id == out.key)
            return out;
    }
    return (LaunchImpact){0};
}

static void ci_note(uint64_t life_id, unsigned path, uint32_t before, uint32_t want, uint32_t after,
                    LaunchImpact hit) {
    if (!life_id || !before || !want)
        return;
    uint64_t now = campaign_millis();
    if (atomic_exchange_explicit(&ci.busy, true, memory_order_acquire)) {
        atomic_fetch_add(&ci.missed, 1);
        return;
    }
    if (ci.filled < CI_MAX)
        ci.slot[ci.filled++] = (CIPrice){hit, life_id, now, before, want, after, (uint8_t)path};
    else
        atomic_fetch_add(&ci.missed, 1);
    atomic_store_explicit(&ci.busy, false, memory_order_release);
}

/* Only the serialized engine update touches this batch. Snapshot the
   active pilot life BEFORE any recovery, but join with shots AFTER the
   survey of this same tick. A close-range burst can be born and hit
   between scans. A missing projectile is never inferred from a debit. */
static struct {
    CIPrice rows[CI_MAX];
    unsigned count, missed;
    uint64_t life, room, epoch, peer, at;
} pending_prices;

static void ci_take(const Campaign *campaign) {
    pending_prices.count = pending_prices.missed = 0;
    if (atomic_exchange_explicit(&ci.busy, true, memory_order_acquire))
        return;
    unsigned n = ci.filled;
    if (n)
        memcpy(pending_prices.rows, ci.slot, n * sizeof *ci.slot);
    ci.filled = 0;
    atomic_store_explicit(&ci.busy, false, memory_order_release);
    pending_prices.missed = atomic_exchange(&ci.missed, 0);
    pending_prices.count = n;
    pending_prices.life = stamp;
    pending_prices.at = campaign->now;
    pending_prices.room = campaign->room;
    pending_prices.epoch = campaign->epoch;
    pending_prices.peer = campaign->peer_epoch;
}

void recovery_evidence(const Campaign *campaign) {
    unsigned n = pending_prices.count, missed = pending_prices.missed;
    pending_prices.count = pending_prices.missed = 0;
    if ((!n && !missed) || !campaign->report || !campaign->engine
        || campaign->now != pending_prices.at || campaign->room != pending_prices.room
        || campaign->epoch != pending_prices.epoch || campaign->peer_epoch != pending_prices.peer)
        return;
    for (unsigned i = 0; i < n; i++) {
        const CIPrice *p = pending_prices.rows + i;
        if (p->life != pending_prices.life
            || (campaign->now >= p->when && campaign->now - p->when > 2000))
            continue;
        unsigned id = ++ci.number;
        if (!id)
            id = ++ci.number;
        if (p->route == CI_CONTACT) {
            campaign->report("pilot.contact-ap", id, p->before, p->request);
            campaign->report("pilot.contact-end", id, p->after,
                             campaign->now > p->when ? campaign->now - p->when : 0);
            if (p->hit.bullet)
                campaign->report("pilot.contact-round", id, p->hit.behavior, p->hit.bullet);
            if (p->hit.key)
                launch_price(campaign, &p->hit, id);
        } else
            campaign->report("pilot.debit-ap", ((int64_t)id << 4) | p->route, p->before,
                             p->request);
    }
    if (missed)
        campaign->report("pilot.price-gaps", missed, n, campaign->mission);
}
#endif
