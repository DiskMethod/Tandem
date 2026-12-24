#ifndef TANDEM_STATION_RESIDENCY_H
#define TANDEM_STATION_RESIDENCY_H
/* One map placement's normal streaming radius may be requested by either
   pilot. Do not replace the primary, add actors, alter a hidden flag or
   write to a placement entry. The stock loader and activation scripts
   remain independent authorities. */
static bool od_radius_owned(TandemRead, const WRef *, float);
#include "world/controller/animation/layer_claim.h"

typedef struct {
    float enter_xz, enter_y, stay_xz, stay_y;
} ODRange;

typedef struct {
    double xz, y;
} ODGap;

typedef struct {
    uint64_t seen, prior, started, delivered, checked;
    WRef r;
    float radius;
    ALNote ticket;
    ALMask local_area;
    ALLayer layer;
    uint64_t issued, finishing, transfer;
    uint32_t closing_life;
    bool crossing;
} ODResident;

typedef void (*ODSetRadius)(uintptr_t, float);
typedef uintptr_t (*ODMap)(uintptr_t, const uint32_t *);

/* Membership lives in the current mission's own directory; no
   ten-site table and no scan of arbitrary actor memory. Do not turn
   discovery into full-rate validation of every unloaded seat. Reserve
   time for previously acquired residents and for scanning new candidates. */
enum { OZ_TICK = 13, OZ_RECHECK = 80, OZ_INSPECT = 4, OZ_HINTS = 14, OZ_LIMIT = 2 * OR_NORMAL };

typedef struct {
    unsigned pos, next;
    unsigned expedite;
    bool release_pending, used_last;
    uint64_t tick;
    unsigned polls, hints, denied, revisits, reads, peak;
} OZBoard;

typedef struct {
    unsigned seats[OZ_INSPECT], count, live, renewed, hints;
} OZVisit;

static ODResident od_zone[OR_SEATS];
static OZBoard oz;

static inline OZVisit oz_due(uint64_t now, const ODResident *list, unsigned size, OZBoard *board) {
    OZVisit v = {0};
    if (!size || size > OR_SEATS)
        return v;
    for (unsigned i = 0; i < size; i++)
        v.live += !!list[i].r.actor;
    unsigned budget = v.live < OZ_LIMIT ? OZ_INSPECT - 1 : OZ_INSPECT;
    for (unsigned j = 0; j < size && v.count < budget; j++) {
        unsigned n = board->pos % size;
        board->pos = (n + 1) % size;
        if (list[n].r.actor && !w_recent(now, list[n].checked, OZ_RECHECK))
            v.seats[v.count++] = n;
    }
    v.renewed = v.count;
    return v;
}

static inline bool oz_room(OZVisit v) {
    return v.count < OZ_INSPECT && v.live + v.count - v.renewed < OZ_LIMIT && v.hints < OZ_HINTS;
}
#ifdef WORLD_TEST
static ODSetRadius oz_radius_stub;
static ODMap oz_map_stub;

static inline bool oz_set(uintptr_t actor, float radius) {
    if (!oz_radius_stub)
        return false;
    oz_radius_stub(actor, radius);
    return true;
}

static inline uintptr_t oz_find(uintptr_t manager, const uint32_t *id) {
    return oz_map_stub ? oz_map_stub(manager, id) : 0;
}
#else
static inline bool oz_set(uintptr_t actor, float radius) {
    ((ODSetRadius)(w_image + 0x743e10))(actor, radius);
    return true;
}

static inline uintptr_t oz_find(uintptr_t manager, const uint32_t *id) {
    return ((ODMap)(w_image + 0x980060))(manager, id);
}
#endif
static bool od_inside(ODRange l, ODGap g, bool stay) {
    return g.xz >= 0 && g.y >= 0 && g.xz < (stay ? l.stay_xz : l.enter_xz)
           && g.y < (stay ? l.stay_y : l.enter_y);
}

static bool od_defaults(const float pair[2]) {
    return pair[0] == -1.f && pair[1] == -1.f;
}

static bool od_expected(float radius, const float pair[2]) {
    return radius >= 10 && pair[0] == (radius - 10.f) * (radius - 10.f)
           && pair[1] == radius * radius;
}

static bool od_radius_owned(TandemRead read, const WRef *actor_ref, float radius) {
    uintptr_t tag;
    uint8_t retired;
    float limits[2];
    return actor_ref->actor && !actor_ref->ac && w_keep(actor_ref, read)
           && GET(actor_ref->actor, 0, tag) && tag == w_image + ENEMY_TYPE
           && GET(actor_ref->actor, 0x365, retired) && !(retired & 64)
           && GET(actor_ref->actor, 0x378, limits)
           && (radius ? od_expected(radius, limits) : od_defaults(limits))
           && w_keep(actor_ref, read);
}

static int od_release(ODResident *resident, TandemRead read) {
    if (!resident->radius)
        return 0;
    /* A mission/competing owner may have taken over. Never revert it. */
    bool owned = od_radius_owned(read, &resident->r, resident->radius);
    resident->radius = 0;
    resident->started = resident->delivered = resident->prior = 0;
    if (!owned)
        return 2;
    if (!oz_set(resident->r.actor, -1.f))
        return 3;
    return od_radius_owned(read, &resident->r, 0) ? 1 : 3;
}

#include "world/controller/scheduling/interest_receiver.h"

static void od_retire_zones(void) {
    if (!oz.tick)
        return;
    for (unsigned n = 0; n < OR_SEATS; n++) {
        ODResident *resident = od_zone + n;
        if (resident->layer.active && od.read)
            (void)al_end(resident, od.read);
        if (resident->radius && od.read)
            (void)od_release(resident, od.read);
        if (resident->r.actor)
            al.blocked[n] = ws.now;
        *resident = (ODResident){0};
    }
    oz = (OZBoard){0};
}

/* A non-engine timeout can revoke permission immediately, but must
   not call the loader. Complete restoration on the next engine turn
   (or the serialized world teardown) against the original incarnation. */
static void oz_revoke(const Campaign *campaign) {
    od_revoke();
    if (!oz.tick)
        return;
    if (campaign && campaign->engine)
        od_retire_zones();
    else
        oz.release_pending = true;
}

static ODGap od_gap(const float p[4], const int32_t mm[3]) {
    double x = (double)p[0] - mm[0] * .001;
    double y = (double)p[1] - mm[1] * .001;
    double z = (double)p[2] - mm[2] * .001;
    return (ODGap){x * x + z * z, y * y};
}

static unsigned od_gap_mm(ODGap q) {
    return q.xz >= 0 && q.y >= 0 && q.xz + q.y < 1.e10 ? (unsigned)llround(sqrt(q.xz + q.y) * 1000)
                                                       : UINT32_MAX;
}

#include "world/updates/residency_handoff.h"
#include "world/actors/acquisition.h"

static unsigned od_observe_region(const Campaign *campaign, unsigned n, const WArea *area,
                                  bool report) {
    unsigned i = od.map.first + n, local = n;
    if (n >= od.map.count || area->map >= W_MAPS || w_maps[area->map].first != od.map.first
        || w_maps[area->map].count != od.map.count || or_seat(od.map, i) != (int)n || or_ac(i)
        || w_bar(i) || w_rule_index[i])
        return 22;
    ODResident *resident = od_zone + n;
    TandemRead read = campaign->read;
    WSlot seat;
    if (!GET(area->slots, 16u * local, seat) || !valid(seat.actor)
        || seat.actor == campaign->self->actor || seat.actor == campaign->guest->actor)
        return 1;
    if (resident->radius && resident->r.actor != seat.actor)
        return 2;
    if (seat.flags & 3 || w_staged_member(campaign->staged, i) || w_proxy(i) || w_driven[i])
        return 3;
    if (seat.status > 5 || seat.want > 5)
        return 23;
    bool preloaded = wl_preload(campaign, i, &seat);
    if ((seat.status != 0 && seat.status != 4 && !preloaded) || seat.want != seat.status) {
        if (resident->ticket.life && !al_holds(campaign, n, resident))
            return 30;
        return (resident->radius || resident->layer.active)
                       && w_recent(campaign->now, resident->seen, 2000)
                   ? 0
                   : 4;
    }
    WRef actor_ref;
    WBindReport why;
    if (!w_bind_visibility(campaign, area, local, &seat, &actor_ref, &why, false, seat.status != 4)
        || actor_ref.ac
        || !w_owned(w_image, read, actor_ref.body, AC6_PHYSICS_TYPE, actor_ref.actor))
        return 5;
    if (resident->r.actor && !w_same_ref(&actor_ref, &resident->r))
        return 6;
    uint32_t map = 0, positive = 0, negative = 0;
    float distance[3], limits[2], point[4];
    uint8_t flags[2], teardown, override, retired, ended, ai, loaded;
    Vital hp;
    if (!GET(actor_ref.actor, 0x330, positive) || !GET(actor_ref.actor, 0x4274, negative)
        || !GET(actor_ref.actor, 0x4250, distance) || !GET(actor_ref.actor, 0x378, limits)
        || !GET(actor_ref.body, 0x60, point) || !GET(actor_ref.data, 0x84, map)
        || (map == UINT32_MAX && !GET(actor_ref.actor, 0x40cc, map))
        || !GET(actor_ref.actor, 0x20, flags) || !GET(actor_ref.actor, 0x45c1, teardown)
        || !GET(actor_ref.actor, 0x462e, override) || !GET(actor_ref.actor, 0x365, retired)
        || !GET(actor_ref.actor, 0x366, ended) || !GET(actor_ref.control, 0x118, ai)
        || !GET(actor_ref.data, 0x278, hp) || !GET(actor_ref.actor, 0x369, loaded)
        || !w_keep(&actor_ref, read))
        return 7;
    wl_inspected(campaign, i, &seat, positive, negative, loaded);
    if (preloaded
        && ((loaded & 1) || !al_shape(read, &actor_ref, &al.peer[n].note) || (negative & ~12u)
            || !(negative & 4) || !w_hostile(read, campaign->self->actor, actor_ref.actor)))
        return 23;
    ODGap home = {distance[1], distance[2]}, peer = od_gap(point, campaign->peer_xyz);
    ODGap actual = od_gap(point, campaign->state->xyz1000);
    if (report) {
        campaign->report("oz.map", i, map, area->area.map);
        campaign->report("oz.mask", i, positive, negative);
        campaign->report("oz.distance", i, od_gap_mm(home), od_gap_mm(peer));
        campaign->report("oz.witness", i, od_gap_mm(actual), resident->radius);
    }
    if (flags[0] || flags[1] || teardown & 0xc0 || override || retired & 0x40 || hp.current < 0
        || hp.maximum < hp.current || hp.maximum > 10000000)
        return 8;
    if (map != area->area.map || oz_find(campaign->self->manager, &map) != area->area.bucket - 0x78)
        return 9;
    ODRange range;
    if (!GET(area->area.bucket, 0x78, range)
        || !(range.enter_xz > 0 && range.enter_y > 0 && range.stay_xz >= range.enter_xz
             && range.stay_y >= range.enter_y && range.stay_xz < 1.e10f && range.stay_y < 1.e10f))
        return 10;
    if (report) {
        campaign->report("oz.enter", i, (int)sqrt(range.enter_xz), (int)sqrt(range.enter_y));
        campaign->report("oz.stay", i, (int)sqrt(range.stay_xz), (int)sqrt(range.stay_y));
    }
    if ((resident->radius && !od_expected(resident->radius, limits))
        || (!resident->radius && !od_defaults(limits)))
        return 11;
    if (od_gap_mm(home) > 18000000 || od_gap_mm(peer) > 18000000
        || fabs(sqrt(home.xz) - sqrt(actual.xz)) > 120.
        || fabs(sqrt(home.y) - sqrt(actual.y)) > 120.)
        return 12;
    if (campaign->peer_down || !od_inside(range, peer, resident->radius != 0))
        return 13;
    if (!hp.current && !(negative & ~12u)
        && oz_wait_for_end(campaign, i, resident, &actor_ref, &seat, &hp, ended))
        return 0;
    if (!hp.current || !(ai & 1) || (ended & 0x27) || resident->finishing)
        return 8;
    if (resident->ticket.life || ((negative & 1) && al_due(campaign, n)))
        return al_visit(campaign, n, area, &seat, &actor_ref, resident, point, positive, negative,
                        home, range);
    if ((negative & 1) && wl_transfer(campaign, n, resident, &seat, positive, negative))
        return 0;
    resident->transfer = 0;
    if (od_inside(range, home, false))
        return 14;
    bool crossing = !resident->radius && seat.status == 4;
    if (crossing
        && (negative || positive != 511 || !oz_band(range, home, peer)
            || !oz_live_candidate(campaign, i, &seat) || !w_same_ref(&w_track(i)->ref, &actor_ref)
            || !w_hostile(read, campaign->self->actor, actor_ref.actor)))
        return 14;
    /* Only the distance and loader-request bits may be failing. Do not
       revive a parked, disabled, script-gated, or terminal actor. */
    if (!resident->radius && !crossing
        && (!(negative & 4) || (negative & ~12u) != 0 || !(positive & 0x20)))
        return 15;
    if (resident->radius && (negative & ~12u) != 0)
        return 16;
    if (!resident->prior || !w_recent(campaign->now, resident->seen, 450)
        || (!resident->radius && resident->crossing != crossing)) {
        resident->crossing = crossing;
        resident->r = actor_ref;
        resident->seen = resident->prior = campaign->now;
        return 0;
    }
    resident->seen = campaign->now;
    if (!resident->radius && campaign->now - resident->prior < 75)
        return 0;
    if (seat.status == 4 && resident->radius && !resident->delivered) {
        resident->delivered = campaign->now;
        if (campaign->report)
            campaign->report("oz.ready", i, campaign->now - resident->started, hp.current);
    }
    if (resident->radius && resident->radius > sqrt(fmax(home.xz, home.y)) + 40.)
        return 0;
    double basis = sqrt(fmax(home.xz, home.y));
    float need = (float)(ceil((basis + 180.) / 100.) * 100.);
    if (!(need >= 10 && need <= 18500.f))
        return 17;
    if (!od_radius_owned(read, &actor_ref, resident->radius)
        || !w_area_same(w_image, read, &ws.index, area))
        return 18;
    WSlot again;
    if (!GET(actor_ref.slot, 0, again) || memcmp(&again, &seat, sizeof(again)))
        return 19;
    if (!oz_set(actor_ref.actor, need))
        return 20;
    if (!resident->radius)
        resident->started = campaign->now;
    if (crossing) {
        resident->delivered = campaign->now;
        if (campaign->report)
            campaign->report("oz.cross", i, od_gap_mm(home), od_gap_mm(peer));
    }
    resident->r = actor_ref;
    resident->radius = need;
    if (!od_radius_owned(read, &actor_ref, need))
        return 20;
    if (campaign->report)
        campaign->report("oz.request", i, (int)need, seat.status);
    return 0;
}

static bool oz_static(const Campaign *campaign, unsigned i) {
    return or_seat(od.map, i) >= 0 && !or_ac(i) && !w_bar(i) && !w_proxy(i) && !w_driven[i]
           && !w_rule_index[i] && !w_staged_member(campaign->staged, i);
}

/* Prefer only previously instantiated slots with a distance veto. This
   fast hint is not permission to claim or write anything. Re-check
   through the full identity, map, location, mask and script contract. */
static inline bool al_probe(const Campaign *campaign, unsigned n) {
    if (n >= od.map.count || n >= OR_SEATS)
        return false;
    if (w_recent(campaign->now, al.blocked[n], AL_COLD))
        return false;
    al.probed[n] = campaign->now;
    return al_due(campaign, n);
}

static bool oz_hint(const Campaign *campaign, const WSlot *slot, unsigned i, OZVisit *v) {
    if (((slot->status || slot->want) && !wl_preload(campaign, i, slot)) || (slot->flags & 3)
        || !valid(slot->actor) || slot->actor == campaign->self->actor
        || slot->actor == campaign->guest->actor || !oz_static(campaign, i))
        return false;
    TandemRead read = campaign->read;
    WHead h;
    uint32_t mask;
    v->hints++;
    return GET(slot->actor, 0, h) && h.table == w_image + ENEMY_TYPE && h.id
           && h.id != campaign->guest->handle && GET(slot->actor, 0x4274, mask)
           && (((mask & 4) != 0 && (mask & ~12u) == 0)
               || ((mask == 13 || mask == 9) && al_probe(campaign, i - od.map.first)));
}

#include "world/controller/scheduling/interest_source.h"

/* A full loop over a large map can take longer than an answer is
   useful. Bring one matching answer to the front instead of waiting to
   rediscover it by chance. A new wave or host drive list may nominate
   a question too. Neither a question nor its answer unlocks an actor.
   The ordinary hint and the entire area/identity/distance path still
   run. One existing inspection at most, and keep the rolling scan live. */
static unsigned oz_priority(const Campaign *campaign, const WArea *area, const WSlot *slot,
                            OZVisit *v) {
    unsigned size = od.map.count;
    bool one_left = v->count + 1 >= OZ_INSPECT || v->live + 1 >= OZ_LIMIT;
    bool skip = one_left && oz.used_last;
    oz.used_last = false;
    if (!size || !oz_room(*v) || skip)
        return OR_SEATS;
    unsigned candidate = OR_SEATS;
    unsigned crossing = OR_SEATS;
    TandemRead read = campaign->read;
    ODRange range = {0};
    bool ring = area && GET(area->area.bucket, 0x78, range) && range.enter_xz > 0
                && range.enter_y > 0 && range.stay_xz >= range.enter_xz
                && range.stay_y >= range.enter_y && range.stay_xz < 1.e10f && range.stay_y < 1.e10f;
    ALList offered = {0};
    if (or_plan_fresh(campaign))
        for (unsigned k = 0; k < seats.latest.count; k++) {
            unsigned n = seats.latest.seat[k];
            offered.bits[n >> 5] |= 1u << (n & 31);
        }
    for (unsigned j = 0; j < size; j++) {
        unsigned n = (oz.expedite + j) % size, i = od.map.first + n;
        if (od_zone[n].r.actor || (slot[n].flags & 3) || !valid(slot[n].actor)
            || w_recent(campaign->now, al.blocked[n], AL_COLD))
            continue;
        if (slot[n].want || slot[n].status) {
            if (slot[n].status == 2 && wl_preload(campaign, i, slot + n)
                && oz_static(campaign, i)) {
                candidate = n;
                break;
            }
            const WTrack *track = w_track(i);
            if (ring && crossing == OR_SEATS && oz_static(campaign, i)
                && oz_live_candidate(campaign, i, slot + n)
                && w_recent(campaign->now, track->pace.at, W_AUTH_MS)
                && oz_band(range, od_gap(track->pace.position, campaign->state->xyz1000),
                           od_gap(track->pace.position, campaign->peer_xyz)))
                crossing = n;
            continue;
        }
        if (al.peer[n].pair && al_due(campaign, n) && oz_static(campaign, i)) {
            candidate = n;
            break;
        }
        if (candidate != OR_SEATS || w_recent(campaign->now, al.probed[n], 170))
            continue;
        if ((w_alerted(campaign, i) || al_listed(&offered, n) || wl_pair_needed(campaign, i))
            && oz_static(campaign, i))
            candidate = n;
    }
    if (crossing != OR_SEATS && (candidate == OR_SEATS || !al_due(campaign, candidate))) {
        oz.expedite = (crossing + 1) % size;
        v->seats[v->count++] = crossing;
        oz.used_last = one_left;
        return crossing;
    }
    if (candidate != OR_SEATS) {
        oz.expedite = (candidate + 1) % size;
        if (oz_hint(campaign, slot + candidate, od.map.first + candidate, v)) {
            v->seats[v->count++] = candidate;
            oz.used_last = one_left;
        }
    }
    return candidate;
}

static void oz_drop(const Campaign *campaign, ODResident *resident, unsigned i, unsigned why) {
    if (i >= od.map.first && i - od.map.first < OR_SEATS
        && (resident->r.actor || al_due(campaign, i - od.map.first)))
        al.blocked[i - od.map.first] = campaign->now;
    if (resident->layer.active) {
        unsigned result = al_end(resident, campaign->read);
        if (campaign->report)
            campaign->report("al.release", i, why, result);
    }
    if (resident->radius) {
        if (resident->finishing && campaign->report)
            campaign->report("oz.settled", i, why, campaign->now - resident->finishing);
        int closed = od_release(resident, campaign->read);
        if (campaign->report)
            campaign->report("oz.release", i, why, closed);
    }
    *resident = (ODResident){0};
}

static void oz_service(const Campaign *campaign, const WArea *area, bool report) {
    if (!campaign->engine)
        return;
    if (oz.release_pending)
        od_retire_zones();
    if (campaign->peer_down || !od.map.count || od.mission != campaign->mission) {
        if (oz.tick)
            od_retire_zones();
        return;
    }
    if (w_recent(campaign->now, oz.tick, OZ_TICK))
        return;
    unsigned size = od.map.count;
    WSlot slots[OR_SEATS];
    TandemRead read = campaign->read;
    if (!area || area->map >= W_MAPS || size > OR_SEATS || w_maps[area->map].first != od.map.first
        || w_maps[area->map].count != size
        || !field(read, area->slots, 0, slots, size * sizeof(WSlot))
        || !w_area_same(w_image, read, &ws.index, area)) {
        if (oz.tick)
            od_retire_zones();
        return;
    }
    oz.tick = campaign->now;
    /* Revoke even a not-yet-due resident on a visible owner change
       or a mission script taking the slot. Never write the new owner. */
    for (unsigned n = 0; n < size; n++) {
        ODResident *resident = od_zone + n;
        unsigned i = od.map.first + n;
        if (!resident->r.actor)
            continue;
        if (resident->r.actor != slots[n].actor || (slots[n].flags & 3)
            || !oz_static(campaign, i)) {
            oz_drop(campaign, resident, i, 21);
            continue;
        }
        if (resident->ticket.life && !al_holds(campaign, n, resident)
            && !wl_release_layer(campaign, area, resident))
            oz_drop(campaign, resident, i, 21);
    }
    OZVisit v = oz_due(campaign->now, od_zone, size, &oz);
    unsigned first = oz_priority(campaign, area, slots, &v);
    for (unsigned j = 0; j < size && oz_room(v); j++) {
        unsigned n = oz.next % size;
        oz.next = (n + 1) % size;
        if (n == first || od_zone[n].r.actor || !oz_hint(campaign, slots + n, od.map.first + n, &v))
            continue;
        v.seats[v.count++] = n;
    }
    for (unsigned b = 0; b < v.count; b++) {
        unsigned n = v.seats[b], i = od.map.first + n;
        ODResident *l = od_zone + n;
        bool trace = report && b == 0 && campaign->report;
        unsigned why = od_observe_region(campaign, n, area, trace);
        if (why) {
            if (why != 13 && why != 14)
                oz.denied++;
            oz_drop(campaign, l, i, why);
        } else
            l->checked = campaign->now;
        if (trace)
            campaign->report("oz.demand", i, why, l->radius != 0);
    }
    oz.polls++;
    oz.hints += v.hints;
    oz.revisits += v.renewed;
    oz.reads += v.count;
    if (v.live > oz.peak)
        oz.peak = v.live;
    if (report && campaign->report && (oz.hints || oz.reads)) {
        campaign->report("oz.work", oz.reads, oz.revisits, oz.hints);
        campaign->report("oz.ceiling", oz.peak, oz.denied, oz.polls);
        oz.polls = oz.hints = oz.revisits = oz.reads = oz.peak = oz.denied = 0;
    }
}

static void od_regions(const Campaign *campaign, bool report) {
    if (!oz.release_pending && !campaign->peer_down && w_recent(campaign->now, oz.tick, OZ_TICK))
        return;
    oz_service(campaign, w_event_area(campaign), report);
}
#endif
