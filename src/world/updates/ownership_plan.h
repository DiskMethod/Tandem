#ifndef TANDEM_OWNERSHIP_PLAN_H
#define TANDEM_OWNERSHIP_PLAN_H
#include "network/flow.h"

/* One host selection per active map. A declaration of scheduling
   intent can only retire or prioritize an existing command. It never
   binds a guest entity, starts AI, extends authority or renews a pose.
   Keep the physical loading and display budgets independent. */
/* A carry is a positive, short-lived reference to an actual prior
   transmission. Only a still-running, unchanged owner may finish it. */
enum { OR_CARRY = 4, OR_COAST = 84 };

typedef struct {
    uint32_t life[OR_CARRY], serial[OR_CARRY];
    uint16_t seat[OR_CARRY];
} OrCarry;

typedef struct {
    uint32_t life[OR_LIVE];
    uint16_t seat[OR_LIVE];
    uint8_t count, cap;
    uint16_t reserved;
    OrCarry coast;
} OrPlan;

typedef struct {
    WHeader h;
    OrPlan list;
} OrMessage;

_Static_assert(sizeof(OrPlan) == 164 && sizeof(OrMessage) <= TC_SMALL, "bounded host roster");

static struct {
    OrPlan offered, latest;
    uint64_t tx, rx, turn, room, epoch, peer;
    uint32_t serial, revision;
    uint8_t cap, stable, desired;

    struct {
        uint64_t at;
        uint32_t serial, life, revision;
    } posted[OR_SEATS];

    uint16_t finishing[OR_CARRY];
    uint8_t finishes;
    unsigned preserved;
    unsigned changes, removed;
} seats;

static bool or_accept_plan(const Campaign *campaign, const WHeader *header, const uint8_t *src,
                           size_t size, unsigned lag, uint64_t sample) {
    if (campaign->host || header->count != 1 || size != sizeof(OrPlan) || !sample)
        return false;
    OrPlan p;
    memcpy(&p, src, sizeof p);
    ORMap map = or_map(campaign->mission);
    if (!map.count || p.count > p.cap || p.cap < OR_NORMAL || p.cap > OR_LIVE
        || (p.cap - OR_NORMAL) % (OR_ROWS - OR_CORE) || p.reserved)
        return false;
    for (unsigned k = 0; k < OR_LIVE; k++) {
        if (k >= p.count) {
            if (p.seat[k] || p.life[k])
                return false;
            continue;
        }
        unsigned n = p.seat[k];
        if (!p.life[k] || n >= map.count || or_seat(map, map.first + n) != (int)n
            || w_proxy(map.first + n))
            return false;
        for (unsigned j = 0; j < k; j++)
            if (p.seat[j] == n)
                return false;
    }
    for (unsigned k = 0; k < OR_CARRY; k++) {
        unsigned n = p.coast.seat[k];
        if (!p.coast.life[k]) {
            if (n || p.coast.serial[k])
                return false;
            continue;
        }
        if ((k && !p.coast.life[k - 1]) || !p.coast.serial[k] || p.coast.serial[k] >= header->serial
            || or_seat(map, map.first + n) < 0 || !al_ordinary(map, map.first + n))
            return false;
        for (unsigned j = 0; j < p.count; j++)
            if (n == p.seat[j])
                return false;
        for (unsigned j = 0; j < k; j++)
            if (n == p.coast.seat[j])
                return false;
    }
    if (lag > OD_LAG || header->serial <= seats.serial)
        return true;
    seats.latest = p;
    seats.serial = header->serial;
    seats.rx = w_sample_at(campaign->now, lag);
    seats.revision = atomic_load(&w_revision);
    seats.room = campaign->room;
    seats.epoch = campaign->epoch;
    seats.peer = campaign->peer_epoch;
    return true;
}

static bool or_plan_fresh(const Campaign *campaign) {
    return !campaign->host && seats.serial && seats.room == campaign->room
           && seats.epoch == campaign->epoch && seats.peer == campaign->peer_epoch
           && seats.revision == atomic_load(&w_revision)
           && w_recent(campaign->now, seats.rx, OD_LAG);
}

static int or_planned_cost(const Campaign *campaign, const ODInbox *inbox, unsigned seat,
                           int fallback) {
    if (!or_plan_fresh(campaign))
        return fallback;
    for (unsigned j = 0; j < seats.latest.count; j++)
        if (seats.latest.seat[j] == seat && seats.latest.life[j] == inbox->data.life)
            return (int)j;
    /* A newer scoped command can precede the announcement. Never let
       an older packet keep a displaced action alive for the full TTL. */
    if (inbox->sequence > seats.serial)
        return OR_LIVE + fallback + 10;
    return INT_MAX;
}

#include "world/updates/ownership_feedback.h"

static unsigned or_budget(const Campaign *campaign, bool send) {
    if (!campaign->host)
        return or_plan_fresh(campaign) ? seats.latest.cap : OR_NORMAL;
    if (!seats.cap)
        seats.cap = OR_NORMAL;
    if (!send)
        return seats.cap;
    uint64_t dt = seats.turn && campaign->now > seats.turn ? campaign->now - seats.turn : 0;
    seats.turn = campaign->now;
    /* Normal verification and drive bandwidth do not grow with this
       roster. Expand only with sustained headroom on both computers.
       A high rate pilot must not force a slow peer to work harder. */
    WAudience *u = &ws.audience;
    unsigned n = OR_NORMAL;
    if (dt && dt <= 28 && u->room && !u->limited && u->frame && u->frame <= 28
        && !w_recent(campaign->now, feedback.hold, 410)
        && w_recent(campaign->now, u->advised, W_AUTH_MS) && campaign->cost.mean_us
        && campaign->cost.mean_us < 850 && campaign->cost.last_us < 2100
        && campaign->cost.queued < 12 && !w_recent(campaign->now, u->throttle, 260)) {
        n = 16;
        if (dt <= 21 && u->frame <= 21 && u->room >= 2 && campaign->cost.mean_us < 620)
            n = OR_LIVE;
    }
    if (seats.desired != n) {
        seats.desired = (uint8_t)n;
        seats.stable = 0;
    }
    if (seats.stable < 24)
        seats.stable++;
    if ((n < seats.cap && (seats.stable >= 3 || dt > 50 || campaign->cost.queued >= 20))
        || (n > seats.cap && seats.stable >= 16))
        seats.cap = (uint8_t)n;
    return seats.cap;
}

static void or_coast(const Campaign *campaign, OrPlan *p, const bool eligible[OR_SEATS]) {
    if (campaign->down || campaign->peer_down || !eligible || !wl_can_talk(campaign))
        return;
    unsigned put = 0;
    for (unsigned k = 0; k < seats.offered.count + OR_CARRY && put < OR_CARRY; k++) {
        bool previous = k < seats.offered.count;
        unsigned j = previous ? k : k - seats.offered.count;
        unsigned n = previous ? seats.offered.seat[j] : seats.offered.coast.seat[j];
        uint32_t life = previous ? seats.offered.life[j] : seats.offered.coast.life[j];
        unsigned i = od.map.first + n;
        if (!life || !eligible[n] || !al_ordinary(od.map, i) || seats.posted[n].life != life
            || seats.posted[n].revision != atomic_load(&w_revision)
            || !w_recent(campaign->now, seats.posted[n].at, OR_COAST) || !wl_owner_ok(i, life)
            || w_track(i)->life != life || w_track(i)->reaction.held || w_track(i)->reaction.waiting
            || !w_track(i)->body || od.inbox[n].data.body != w_track(i)->body
            || od.inbox[n].data.life != life || od.inbox[n].data.aim.trigger)
            continue;
        bool present = false;
        for (unsigned z = 0; z < p->count; z++)
            if (p->seat[z] == n)
                present = true;
        if (present)
            continue;
        p->coast.seat[put] = (uint16_t)n;
        p->coast.life[put] = life;
        p->coast.serial[put++] = seats.posted[n].serial;
    }
}

static void or_declare(const Campaign *campaign, const ORSelection *set, unsigned cap,
                       const bool eligible[OR_SEATS]) {
    OrMessage packet = {.h = {.count = 1}};
    OrPlan *p = &packet.list;
    p->cap = (uint8_t)cap;
    /* A current owner set has no dependence on this send's rotation. */
    for (unsigned k = 0; k < set->count; k++) {
        unsigned n = set->pick[k].seat;
        if (n >= od.map.count || !w_track(od.map.first + n)->life)
            continue;
        p->seat[p->count] = (uint16_t)n;
        p->life[p->count++] = w_track(od.map.first + n)->life;
    }
    or_coast(campaign, p, eligible);
    bool changed = memcmp(p, &seats.offered, sizeof *p) != 0;
    if (!campaign->host || !od.map.count
        || (!p->count && !seats.offered.count && !seats.offered.coast.life[0])
        || w_recent(campaign->now, seats.tx, changed ? 29 : 84) || !w_anchors(campaign))
        return;
    if (w_send(campaign, TC_ROSTER, &packet.h, sizeof *p)) {
        or_remember(campaign, &packet);
        seats.offered = *p;
        seats.tx = campaign->now;
        seats.changes += changed;
    }
}

static void or_reset_plan(void) {
    memset(&seats, 0, sizeof seats);
    memset(&feedback, 0, sizeof feedback);
}
#endif
