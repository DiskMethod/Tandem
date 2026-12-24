#ifndef TANDEM_CAMPAIGN_WORLD_H
#define TANDEM_CAMPAIGN_WORLD_H

#include "runtime/context.h"
#include "pilot/weapons/launch.h"
#include "world/behavior/orders.h"
#include "world/actors/model.h"

/* Single worker install. Ordinary scene changes keep all dispatch slots
   and revoke only the per-world leases. Stop only after callbacks quiesce. */
bool world_install(uintptr_t image, TandemRead read);
/* Registration is not proof that a particular enemy is under control. */
bool world_director_available(void);
void world_stop(void);

/* No game reads or extra packets. Same attempt as the local F9. */
enum { WORLD_BIND_MARKS = 4, WORLD_MARK_LIMIT = 72 + WORLD_BIND_MARKS };

void world_mark(const Campaign *campaign, uint32_t marker);
void world_attention(const Campaign *campaign, uint16_t entity, uint16_t placement);
ProjectionFence world_projection_fence(const Campaign *campaign, uint64_t actor_key);

/* Game side only. Receive validates and stages scalar observations; only
   world_tick can update an actor, on the engine thread in the same world.
   A non-live context also tells the service to drop its previous leases. */
void world_tick(const Campaign *campaign);
bool world_receive_aged(const Campaign *campaign, uint16_t type, const void *data, size_t n,
                        uint32_t lag, uint64_t sample);

/* Portable endpoints that supply an immediate local observation. */
static inline bool world_receive(const Campaign *campaign, uint16_t type, const void *data,
                                 size_t n) {
    return world_receive_aged(campaign, type, data, n, 0, 0);
}

/* Opaque NPC launch/lock keys include the host's current placement lifetime.
   Zero = not yet jointly bound, UINT64_MAX = no matching local handle.
   Local marker/focus queries also accept the static placement fingerprint.
   All lookups re-resolve the live placement; cache hits are not authority. */
uint64_t world_key(const Campaign *campaign, uint64_t local_handle);
uint64_t world_handle(const Campaign *campaign, uint64_t key);
bool world_position(const Campaign *campaign, uint64_t key, int32_t xyz[3]);
/* Target only. A typed, living objective with an independently owned
   physics point may receive a lock; it can never own a release. */
uint64_t world_aim_endpoint(const Campaign *campaign, uint64_t local_handle, int32_t xyz[3]);
uint64_t world_endpoint_handle(const Campaign *campaign, uint64_t key);
/* Landing exclusion for a local regroup. Includes allies and overlapping
   targets; this is not a terrain probe or a nearest-enemy query. */
bool world_open_space(const Campaign *campaign, const int32_t xyz[3]);
/* One-shot game-side ping search; shares world_position's local frame.
   Returns zero for an ambiguous nearest match or no living hostile. */
uint64_t world_nearest(const Campaign *campaign, const int32_t xyz[3], unsigned radius_mm);
/* The game's selected FCS actor, if it is a mapped living opponent. */
uint64_t world_lock(const Campaign *campaign);
/* Damage callback only. True exclusively for a locally observed,
   consenting numbered pilot hitting this game's primary damage module. */
bool world_rival(uintptr_t damage, uintptr_t source);
/* Story-side leases on local, authored encounters. Pure reads; no marker,
   script, gate or completion writes and no remote entity-number lookup. */
bool world_encounter(const Campaign *campaign);
/* At least one matching local subject (not a count or a death result).
   Shield conditions additionally need the actor's real barrier module. */
bool world_event(const Campaign *campaign, uint32_t entity);
/* A positive, zero-AP condition in the matching script, not a death.
   Only a locally named damage receiver can corroborate this predicate. */
void world_component_watch(const Campaign *campaign, uint32_t entity, uint16_t site);
/* Poll the exact local AP predicate. This observation never comes from
   a withheld or mirrored positive. Repeated reads have separate stamps. */
void world_component_sample(const Campaign *campaign, uint32_t entity, uint16_t site,
                            uint64_t observation);
bool world_component_zero(const Campaign *campaign, uint32_t entity);
bool world_event_shield(const Campaign *campaign, uint32_t entity);
/* A current, named, unambiguous live controller with a matching published
   host lifetime. Never a passive receiver, retired owner or group. */
uint32_t world_controller_life(const Campaign *campaign, uint32_t entity);
/* Recent AP-zero AND native ending proof for one named participant.
   The same host lifetime is returned in both games, or zero if unknown. */
uint32_t world_defeat_receipt(const Campaign *campaign, uint32_t entity);

/* Local continuity only. This is not a kill, a message or a lifetime
   obtained from a partner's script. Never service a group or a proxy. */
typedef struct {
    uint64_t last_live;
    uint32_t sender, local, revision;
    int32_t maximum, base;
    uint16_t placement;
} WorldTrail;

bool world_zero_trail(const Campaign *campaign, uint32_t entity, WorldTrail *trail);
/* Single named, live waypoint subject only. The wing also verifies that
   its actual body is close to the last accepted authoritative point. */
bool world_event_aligned(const Campaign *campaign, uint32_t entity);
uint32_t world_aligned_life(const Campaign *campaign, uint32_t entity);
/* As above for AI wake conditions: at least one ordinary living group
   member. Never a named individual, hidden body or objective proxy. */
bool world_alert(const Campaign *campaign, uint32_t group);

typedef struct {
    uint64_t damage, boss_damage;
    uint32_t defeats, assists, staggers;
} WorldPilotStats;

typedef struct {
    WorldPilotStats host, wing;
    uint32_t scaled;
} WorldStatistics;

/* Authoritative paired-sortie totals. The caller may keep a copy for
   debrief; false means this incarnation has no valid party total yet. */
bool world_statistics(const Campaign *campaign, WorldStatistics *out);
bool world_projectile(const Campaign *campaign, uint64_t key, const LaunchPermit *profile,
                      uintptr_t *out_actor, uint64_t *out_handle);

/* After a successful local permit, qualify the emitter, not the target.
   A lease change is not permission to switch from an action to a shot. */
enum WEmitter { WE_EXPIRED, WE_ORDINARY, WE_AC, WE_VOLLEY };
enum WEmitter world_emitter(const Campaign *, uint64_t, uintptr_t, uint64_t, const LaunchPermit *);
/* Only a second, same-lease observation of new local pool members can
   supply direct-contact evidence. A submission serial is not a round. */
uint64_t world_launch_revision(void);
void world_wing_origin(const Campaign *campaign, uint32_t code, uint32_t release, int32_t behavior,
                       int32_t projectile, const LaunchMembers *members);
uint64_t world_launch_order(const Campaign *, uint64_t, unsigned, bool);
void world_note_arrival(const Campaign *campaign, const LaunchClaim *claim,
                        const LaunchMembers *members);

/* Local diagnostics only. 'release' is the host's own launch ordinal,
   not a pool identity. No raw object identifier is logged or exchanged. */
enum { WA_SOURCE = 1, WA_LOCAL, WA_CONFLICT, WA_RESIDENT, WA_CHANGED };

void world_trace_aim(const Campaign *campaign, uint64_t subject, uint32_t release, unsigned stage,
                     unsigned kind, uint64_t local_target);
/* true only when the launch predictor may remember this fresh local shot */
bool world_note_local(const Campaign *campaign, uint64_t key, uint32_t local_group_serial);
/* Observed local pilot launch only. Never a request to select a target. */
void world_release_target(const Campaign *campaign, uint64_t key);

/* This is the live ACS gauge, not the separate death calculation.
   owner identity is supplied by the local campaign context only. */
typedef struct {
    uint16_t force, centiseconds;
} WCharge;

typedef struct {
    uint32_t maximum, total; /* maximum is the actor's AP capacity binding */
    float time;
    uint16_t residual, count;
    WCharge entries[31];
} WingImpact;

_Static_assert(sizeof(WingImpact) == 140, "typed pilot gauge");
bool world_impact(const Campaign *campaign, bool guest, WingImpact *out);
bool world_valid_impact(const WingImpact *in);
bool world_restore_impact(const Campaign *campaign, const WingImpact *in);

#endif
