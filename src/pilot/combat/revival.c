/* Checkpoint re-entry, spectator streaming and one-way climbs. Only local floor
   evidence can supply a destination. No remote coordinates, arbitrary
   offset placement or user-selectable teleport. */
#include "pilot/pilot.h"
#include "pilot/movement/tracking.h"
#include "campaign/campaign.h"
#include "world/world.h"
#include "game/gait.h"
#include "pilot/seat.h"
#include <math.h>
#include <string.h>
#include "pilot/movement/terrain.h"

enum { TRAIL = 52, SAMPLE_MS = 85, FOOTPRINT_MS = 4200 };

typedef struct {
    int32_t at[3];
    uint64_t when;
} Footprint;

/* The spectator and the recovery policy can use the same local trail,
   never the same search history, clearance result or spent ticket. */
typedef struct {
    uint64_t surveyed;
    Footprint blocked, anchor, safe;
    unsigned direction, source, miss, samples;
    uint16_t marker;
} GroundSearch;

typedef struct {
    GroundSearch search;
    Footprint pending;
    uint64_t far, checked, cooldown, reported;
    bool failed;
} StreamAnchor;

typedef struct {
    uint64_t room, epoch, peer, checked, seen;
    uint64_t owner, partner, since;
    uint16_t ascent;
    uint32_t scene;
    uintptr_t actor, wing, body, other_body;
    float center[3];
    uint32_t knockout;
    Footprint trail[TRAIL], requested;
    GroundSearch recovery;
    StreamAnchor stream;
    unsigned next;
    bool spent, settled, notified;
} Arrival;

static Arrival arrival;

static struct {
    uint64_t room, epoch;
} climbed;

/* Pausing, an interrupted camera, an origin rebase or a replacement
   wing invalidates a trail, but never grants a second placement. */
static struct {
    uint64_t room, epoch, when;
    uint32_t knockout;
} placement;

static bool walking(const Campaign *campaign, uintptr_t actor, bool rest) {
    GroundState foot;
    return ground_read(campaign->image, campaign->read, actor, &foot)
           && (ground_rest(&foot) || (!rest && ground_moving(&foot)));
}

static bool touched(const Campaign *campaign, uintptr_t actor, uintptr_t body) {
    return land_contact(campaign, actor, body) || walking(campaign, actor, false);
}

static bool eligible(const Campaign *campaign) {
    return campaign->linked && campaign->engine && campaign->world && campaign->synced
           && campaign->room && campaign->epoch && campaign->peer_epoch
           && campaign->mission == campaign->peer_mission && campaign->scene == campaign->peer_scene
           && campaign->state && campaign->state->positioned
           && campaign->state->gate == GATE_INACTIVE && campaign->self && campaign->pin
           && campaign->guest && campaign->pin->actor == campaign->self->actor
           && campaign->pin->physics == campaign->self->physics && campaign->self->actor
           && campaign->guest->actor && campaign->guest->actor != campaign->self->actor
           && !campaign->peer_down && !campaign->duel && !campaign->friendly_fire
           && story_activity(campaign->mission) == STORY_CAMPAIGN && story_approved(campaign)
           && !story_paused() && player_linked();
}

static bool same_world(const Campaign *campaign) {
    return arrival.room == campaign->room && arrival.epoch == campaign->epoch
           && arrival.peer == campaign->peer_epoch && arrival.actor == campaign->self->actor
           && arrival.wing == campaign->guest->actor && arrival.body == campaign->self->physics
           && arrival.other_body == campaign->guest->physics
           && arrival.owner == campaign->pin->local_handle
           && arrival.partner == campaign->guest->handle && arrival.scene == campaign->scene
           && !memcmp(arrival.center, campaign->center, sizeof(arrival.center));
}

static bool current(const Campaign *campaign, uintptr_t actor, uintptr_t body,
                    const int32_t pos[3]) {
    int32_t check[3];
    uintptr_t actual;
    return actor_position(campaign->image, campaign->read, actor, &actual, check) && actual == body
           && tracking_gap2(check, pos) < 250. * 250.;
}

static double clearance_mm(const Campaign *campaign) {
    /* Use both observed character and map radii. Require lateral separation
       even when an airborne leader is directly above the rendezvous. */
    TandemRead read = campaign->read;
    float radii = 0;
    for (unsigned j = 0; j < 2; j++) {
        uintptr_t body = j ? campaign->guest->physics : campaign->self->physics;
        float actor, map;
        if (!GET(body, 0x564, actor) || !GET(body, 0x570, map)
            || !(actor > 0 && actor <= 8 && map > 0 && map <= 8))
            return 0;
        radii += fmaxf(actor, map);
    }
    return fmax(18., radii + 6.) * 1000.;
}

static bool room_for(const Campaign *campaign, const int32_t point[3], double clearance) {
    for (unsigned j = 0; j < 2; j++) {
        const int32_t *pos = j ? campaign->state->candidate_xyz : campaign->peer_xyz;
        double gap = hypot((double)point[0] - pos[0], (double)point[2] - pos[2]);
        if (gap < clearance || gap > 95000. || fabs((double)point[1] - pos[1]) > 24000.)
            return false;
    }
    return true;
}

static void remember(const Campaign *campaign) {
    const int32_t *at = campaign->state->candidate_xyz;
    if (tracking_gap2(at, campaign->peer_xyz) > 5500. * 5500.
        || !touched(campaign, campaign->guest->actor, campaign->guest->physics)
        || !current(campaign, campaign->guest->actor, campaign->guest->physics, at))
        return;
    Footprint *f = &arrival.trail[arrival.next];
    arrival.next = (arrival.next + 1) % TRAIL;
    memcpy(f->at, at, sizeof(f->at));
    f->when = campaign->now;
}

static const Footprint *trail_site(const Campaign *campaign, GroundSearch *search,
                                   double clearance) {
    for (unsigned i = 0; i < TRAIL; i++) {
        const Footprint *f = &arrival.trail[(arrival.next + TRAIL - 1 - i) % TRAIL];
        if (!f->when || campaign->now < f->when
            || campaign->now - f->when > (arrival.ascent ? 2200 : FOOTPRINT_MS)
            || campaign->now - f->when < 130 || !room_for(campaign, f->at, clearance))
            continue;
        /* One occupancy scan per sample, not per frame or per footprint.
           If this section of trail is obstructed, try a different real
           ground contact next time instead of hammering the same one. */
        if (search->blocked.when && campaign->now >= search->blocked.when
            && campaign->now - search->blocked.when < 240
            && tracking_gap2(f->at, search->blocked.at) < 6000. * 6000.)
            continue;
        if (!world_open_space(campaign, f->at)) {
            search->blocked = *f;
            search->blocked.when = campaign->now;
            return NULL;
        }
        return f;
    }
    return NULL;
}

/* One bounded query set per sample, only after caller approval. A
   recently occupied trail is useful but can be absent if the survivor
   is stationary or boosting. Probe the actual map, first under the
   survivor and then at increasing lateral separation. Cache the first
   grounded contact at the crossing, not a map-coordinate database. */
static const Footprint *landing(const Campaign *campaign, GroundSearch *search, uint16_t marker) {
    if (search->surveyed && campaign->now >= search->surveyed
        && campaign->now - search->surveyed < SAMPLE_MS)
        return NULL;
    search->surveyed = campaign->now;
    ++search->samples;
    search->source = 0;
    double clearance = clearance_mm(campaign);
    if (!clearance) {
        search->miss = 1;
        return NULL;
    }
    const int32_t *live = campaign->state->candidate_xyz;
    if (!current(campaign, campaign->guest->actor, campaign->guest->physics, live)
        || tracking_gap2(live, campaign->peer_xyz) > 26500. * 26500.
        || !guest_pair_valid(campaign->image, campaign->read, campaign->self, campaign->pin)
        || guest_movie_active(campaign->image, campaign->read, campaign->pin)) {
        search->miss = 2;
        return NULL;
    }
    LandProbe probe;
    bool available = land_begin(campaign, &probe);
    const Footprint *trail = available || marker ? trail_site(campaign, search, clearance) : NULL;
    /* Old contact-only behavior for platforms without a verified physics
       service. A detected wall/edge must never become a fallback success. */
    if (!available) {
        search->miss = 3;
        if (!marker || !trail || tracking_gap2(live, campaign->peer_xyz) > 5500. * 5500.
            || !walking(campaign, campaign->self->actor, !arrival.ascent))
            return NULL;
        search->source = 1;
        return trail;
    }
    LandVector origin = land_point(live);
    LandVector top = origin;
    top.y += 1.f;
    LandVector floor;
    if (!land_floor(&probe, top, 24.f, &floor)) {
        search->miss = 4;
        return NULL;
    }
    if (marker != search->marker) {
        search->marker = marker;
        search->anchor = (Footprint){0};
    }
    if (!search->anchor.when && marker && fabsf(floor.y - origin.y) <= 1.75f) {
        search->anchor = (Footprint){.when = campaign->now};
        memcpy(search->anchor.at, live, sizeof search->anchor.at);
    }
    /* Derive the radius from both game collision estimates. */
    TandemRead read = campaign->read;
    float radius, map_radius;
    if (!GET(campaign->self->physics, 0x564, radius)
        || !GET(campaign->self->physics, 0x570, map_radius)
        || !(radius > 0 && radius <= 8.f && map_radius > 0 && map_radius <= 8.f)) {
        search->miss = 1;
        return NULL;
    }
    radius = fmaxf(4.5f, fmaxf(radius, map_radius) + .75f);
    unsigned pass = search->direction++, source = 2;
    float reach = (float)clearance * .001f + 3.f + (float)((pass / 12) % 3) * 8.f;
    LandVector target;
    if (trail && pass % 3 == 0) {
        target = land_point(trail->at);
        source = 1;
    } else if (pass % 4 == 3 && search->anchor.when && campaign->now >= search->anchor.when
               && campaign->now - search->anchor.when <= 3600
               && tracking_gap2(live, search->anchor.at) > 30000. * 30000.) {
        target = land_point(search->anchor.at);
        source = 3;
    } else
        target = land_offset(floor, reach, pass);
    Footprint spot = {.when = campaign->now};
    if (!land_pad(&probe, floor, target, radius, spot.at)) {
        search->miss = 5;
        return NULL;
    }
    if (!room_for(campaign, spot.at, clearance) || !world_open_space(campaign, spot.at)) {
        search->miss = 6;
        return NULL;
    }
    if (!land_same(&probe) || !same_world(campaign)
        || !current(campaign, campaign->guest->actor, campaign->guest->physics, live)) {
        search->miss = 7;
        return NULL;
    }
    search->miss = 0;
    search->source = source;
    search->safe = spot;
    return &search->safe;
}

static bool prepare_move(const Campaign *campaign, const Footprint *f, GuestABI *api,
                         float spot[4]) {
    float center[3];
    uint32_t scene;
    TandemRead read = campaign->read;
    uintptr_t owner;
    uint64_t handle;
    if (!guest_bind(campaign->image, read, api) || !api->position_guest
        || !current(campaign, campaign->self->actor, campaign->self->physics,
                    campaign->state->xyz1000)
        || !current(campaign, campaign->guest->actor, campaign->guest->physics,
                    campaign->state->candidate_xyz)
        || !campaign_cell(campaign->image, read, campaign->self, &scene, center)
        || scene != arrival.scene || memcmp(center, arrival.center, sizeof(center))
        || !GET(campaign->self->physics, 8, owner) || owner != campaign->self->actor
        || !GET(campaign->guest->actor, 8, handle) || handle != campaign->guest->handle
        || !GET(campaign->self->physics, 0x6c, spot[3]) || !(spot[3] == 0 || spot[3] == 1)
        || !guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)
        || guest_movie_active(campaign->image, read, campaign->pin))
        return false;
    for (unsigned i = 0; i < 3; i++)
        spot[i] = f->at[i] * .001f;
    return true;
}

static bool arrive(const Campaign *campaign, const Footprint *f) {
    GuestABI api;
    _Alignas(16) float spot[4];
    if (!prepare_move(campaign, f, &api, spot))
        return false;
    /* Nothing else can consume the same recovery. The pinned actor,
       the live primary, the physical body and cell have been re-read. */
    arrival.spent = true;
    arrival.requested = *f;
    arrival.requested.when = campaign->now;
    if (arrival.ascent) {
        climbed.room = campaign->room;
        climbed.epoch = campaign->epoch;
    } else {
        placement.room = campaign->room;
        placement.epoch = campaign->epoch;
        placement.knockout = arrival.knockout;
        placement.when = campaign->now;
    }
    if (campaign->report)
        campaign->report("pilot.landing", campaign->mission, arrival.recovery.source,
                         arrival.recovery.samples);
    api.position_guest(campaign->self->actor, spot);
    arrival.settled = current(campaign, campaign->self->actor, campaign->self->physics, f->at);
    if (arrival.ascent)
        campaign->report("pilot.ascent", campaign->mission, arrival.ascent,
                         arrival.settled ? 2 : 1);
    else
        campaign->report("pilot.rally", campaign->mission, arrival.settled, arrival.knockout);
    return arrival.settled;
}

static void follow_ground(const Campaign *campaign, uint32_t knockout, uint16_t ascent) {
    bool interrupted =
        !arrival.seen || campaign->now < arrival.seen || campaign->now - arrival.seen > 350;
    if (!same_world(campaign) || arrival.knockout != knockout || arrival.ascent != ascent
        || (interrupted && ascent)) {
        arrival = (Arrival){.room = campaign->room,
                            .epoch = campaign->epoch,
                            .peer = campaign->peer_epoch,
                            .scene = campaign->scene,
                            .actor = campaign->self->actor,
                            .wing = campaign->guest->actor,
                            .knockout = knockout,
                            .ascent = ascent,
                            .since = campaign->now,
                            .owner = campaign->pin->local_handle,
                            .partner = campaign->guest->handle,
                            .body = campaign->self->physics,
                            .other_body = campaign->guest->physics};
        memcpy(arrival.center, campaign->center, sizeof(arrival.center));
        arrival.spent = knockout && placement.room == campaign->room
                        && placement.epoch == campaign->epoch && placement.knockout == knockout;
    }
    if (interrupted) {
        memset(arrival.trail, 0, sizeof arrival.trail);
        arrival.stream.far = 0;
        arrival.stream.search = (GroundSearch){0};
    }
    arrival.seen = campaign->now;
    if (!arrival.checked || campaign->now - arrival.checked >= SAMPLE_MS) {
        arrival.checked = campaign->now;
        remember(campaign);
    }
}

#include "pilot/combat/spectator_ground.inc"

/* No distance leash in ordinary play. Even here, movement needs two
   independent facts: both scripts switched terrain and the partner alone
   crossed the corresponding region. Recheck the real CP at the landing.
   There's no in-air placement, guessed offset, AP change or repeated pull. */
void player_ascent(const Campaign *campaign) {
    if (!campaign || campaign->down)
        return;
    if (climbed.room == campaign->room && climbed.epoch == campaign->epoch) {
        if (arrival.ascent && !arrival.settled && arrival.requested.when
            && campaign->now >= arrival.requested.when
            && campaign->now - arrival.requested.when <= 450 && eligible(campaign)
            && same_world(campaign)
            && current(campaign, campaign->self->actor, campaign->self->physics,
                       arrival.requested.at)) {
            arrival.settled = true;
            campaign->report("pilot.ascent", campaign->mission, arrival.ascent, 2);
        }
        return;
    }
    uint16_t crossing = story_ascent(campaign);
    if (!crossing || !eligible(campaign)
        || (double)campaign->peer_xyz[1] - campaign->state->xyz1000[1] < 65000.
        || (double)campaign->state->candidate_xyz[1] - campaign->state->xyz1000[1] < 65000.
        || tracking_gap2(campaign->state->candidate_xyz, campaign->peer_xyz) > 26500. * 26500.) {
        if (arrival.ascent)
            arrival = (Arrival){0};
        return;
    }
    follow_ground(campaign, 0, crossing);
    if (campaign->now - arrival.since < 2400 || arrival.spent)
        return;
    if (!arrival.notified) {
        arrival.notified = true;
        campaign->report("pilot.ascent", campaign->mission, crossing, 0);
        if (campaign->notice)
            campaign->notice("Upper route open. Touch down to regroup on your wingmate's trail.",
                             3000);
    }
    if (!touched(campaign, campaign->self->actor, campaign->self->physics)
        || !touched(campaign, campaign->guest->actor, campaign->guest->physics))
        return;
    const Footprint *f = landing(campaign, &arrival.recovery, crossing);
    if (f && (double)f->at[1] - campaign->state->xyz1000[1] >= 50000.
        && story_ascent(campaign) == crossing && arrive(campaign, f) && campaign->notice)
        campaign->notice("Regrouped on the upper route.", 1800);
}

/* A missing trail never strands a pilot. Once a fresh survivor crossing
   is confirmed, allow a short landing window, then restore in place rather
   than move onto unknown geometry. No decision is made while unpaired. */
bool recovery_landing(const Campaign *campaign, uint32_t knockout, uint16_t marker,
                      uint64_t since) {
    if (!knockout || !campaign->down || !eligible(campaign)) {
        arrival = (Arrival){0};
        return false;
    }
    follow_ground(campaign, knockout, 0);
    if (!marker || !since || campaign->now < since || story_recovery(campaign) != marker)
        return false;
    if (arrival.settled)
        return true;
    if (arrival.requested.when
        && current(campaign, campaign->self->actor, campaign->self->physics,
                   arrival.requested.at)) {
        arrival.settled = true;
        campaign->report("pilot.rally", campaign->mission, 1, knockout);
        return true;
    }
    /* A nearby point on the floor above is not a nearby teammate.
       A placement request alone isn't proof of arrival, either. */
    if (!arrival.spent
        && tracking_gap2(campaign->state->xyz1000, campaign->peer_xyz) <= 29000. * 29000.
        && tracking_gap2(campaign->state->xyz1000, campaign->state->candidate_xyz)
               <= 32000. * 32000.
        && fabs((double)campaign->state->xyz1000[1] - campaign->peer_xyz[1]) <= 6000.)
        return true;
    if (campaign->now - since >= 4000
        && (!arrival.spent
            || (campaign->now >= placement.when && campaign->now - placement.when >= 450))) {
        campaign->report("pilot.landing", campaign->mission,
                         -(int64_t)(arrival.recovery.miss ? arrival.recovery.miss : 8),
                         arrival.recovery.samples);
        campaign->report("pilot.rally", campaign->mission, -1, knockout);
        arrival.spent = arrival.settled = true;
        return true;
    }
    if (!arrival.notified && campaign->now - since >= 900 && campaign->notice) {
        arrival.notified = true;
        campaign->notice("Checkpoint confirmed. Waiting for a clear landing near your wingmate.",
                         2400);
    }
    if (arrival.spent)
        return false;
    const Footprint *f = landing(campaign, &arrival.recovery, marker);
    /* Recheck the actual eligibility after tracing the floor. A
       knockout animation need not be an idle walking row. */
    return f && campaign->down && !campaign->peer_down && story_recovery(campaign) == marker
           && arrive(campaign, f);
}
