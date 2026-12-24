/* World-local tracks, lifetimes and per-visit scheduling state. All access is serialized by the
 * coordinator. */
typedef struct {
    uint32_t consumed, request;
    uint64_t at;
    bool held, waiting;
} WReaction;

typedef struct {
    uint64_t hit[2], since, seen, advantage, window, rest, poll, diag, vision, notice, invite;
    uint64_t reaction;
    unsigned strikes[2], focus, evaluated;
} WAttention;

typedef struct {
    WRow target;
    uint64_t requested, tested;
    unsigned from, revision, serial, epoch, mismatch;
    int to;
    bool waiting, retried;
} WBodyCheck;

/* Small rolling samples for a manual local F9, never sent in world packets.
   Eight local subjects and eight spares for changes in ranking. */
typedef struct {
    uint64_t start;
    uint16_t inspected, slow, samples, poses, guided, resets, sample_gap, pose_gap;
    uint16_t offered, clipped, gait, stock, peak;
    uint16_t directions, updates, travel, stationary, opposite, skipped;
    uint16_t steps, joined, aligned, dry;
    uint8_t phase_ms, short_ms, sense, level;
    bool limited;
    uint8_t reserve;
    bool outer;
} WFrontSpan;

typedef struct {
    WFrontSpan prior, current;
    uint64_t at;
    uint32_t life, local;
    unsigned index;
    float host_sq, wing_sq;
    /* Local only, never serialized. */
    float prior_body[3], prior_curve[3];
    uint64_t prior_at, read_at;
} WFrontLog;

typedef struct {
    uint64_t start, when;
    uintptr_t module;
    uint32_t owner, revision, serial, remaining;
} AGTicket;

/* last_armor consumes a message once, including a refused native call.
   Only the separate receipt may authorize dependent combat or waits. */
typedef struct {
    uint32_t serial, revision;
    uint8_t fields, pending;
} AGReceipt;

/* One game turn, one action read. Movement snapshots and directed
   orders can be due at different times. Neither can advance an action
   twice when both happen to be due on this engine turn. */
typedef struct {
    uint64_t at;
    uint32_t epoch;
    WRow row;
    float parameter;
    WPart arm[W_MOUNTS];
} WOrders;

typedef struct {
    uint64_t checked, changed, blocked, ready, active;
    uint32_t revision, seen, after;
    uint8_t kind, sent, reason, service;
    bool transitioning;
} WMovement;

/* A host publication, a received packet, an attempted placement, and
   a locally integrated state are four different events. Only the first
   (host) or the last (wing) advances this actor's clock. */
typedef struct {
    WorldStep at;
    uint32_t incarnation, revision, driver_frame, waiting_for, action, base;
    uint16_t spawn;
    uint8_t driver;
    bool stagger, changed;
    uint64_t sample, phase_at, waited, driver_at;
} WTimeline;

typedef struct {
    uint64_t signature, since, at;
    uint32_t sweep;
    uint16_t alternate, model_tag;
    uint8_t count;
} WBinding;

/* A local observation only; never consulted by outcomes or animation playback. */
typedef struct {
    uint64_t at, last;
    uint32_t life;
    uint16_t spawn;
    WRow start;
    bool moved, ended, abandoned;
} WEndTrace;

typedef struct {
    WRef ref;
    WMovement movement;
    WEndTrace descent;
    WTimeline timeline;
    AGTicket shield;
    AGReceipt receipt;
    WOrders orders;
    bool charge_rush;
    uint8_t missing_fields;
    uint64_t shield_observe, missing_phase;
    WAttention attention;
    WPlayback play;
    WBodyCheck choreography;
    uint64_t driver_edge, graph_floor;
    uint32_t body_sent, graph_seen;
    uint64_t bound, sampled, authority, last_motion, last_target, verified, bar_at;
    /* Local proof only. Never a substitute for this placement's identity. */
    WBinding mismatch;
    uint64_t mismatch_at;
    uint32_t mismatch_life;
    bool mismatch_zero;
    uint64_t sought, checked_focus, focus_key, diverged;
    uint32_t bar_defeat, last_summary;
    uint64_t tracking, tracked, noticed, disabled;
    uint32_t life, body, seen, role_area;
    WRow previous;
    uint8_t pulse, phase, owned_floor, drains;
    uint64_t dry_at, fall_at, fall_diag;
    bool sent, terminal, rush, follow_phase, inert;
    WImpact impact;
    uint64_t impact_at;
    WReaction reaction;
    WArmor armor;
    uint64_t armor_at, played, queried, seen_effects, settled_effects, authored_effects, post_ap;
    uint32_t last_armor;
    uint32_t last_frame, last_gauge, dead_handled, body_received, part_received[W_LANES];
    uint32_t set_zero, attempted, proof_revision;
    uint64_t terminal_due, proof_at, anchor;
    uint64_t animated, guided, guide_seen, unclaimed;
    uint32_t examine, follow, ox_cursor;
    uint64_t ox_at, ox_seen;
    OFMark of_mark;
    OLTrail trigger[W_MOUNTS];
    uint32_t blocked_life, bound_to, resume_floor, local_end;
    ProjectionFence projected;
    uint32_t applied_hp;
    WAugment tuning;
    uint64_t tune_at;

    struct {
        float position[4], orientation[4];
        uint64_t at, slow, demand, sample, displaced, active_at, rate_at;
        uint32_t body, arms[W_MOUNTS];
        bool priority, nearby, still;
        uint8_t meter, period;
    } pace;

    double distance;
} WTrack;

typedef struct {
    unsigned observed, slow, distant, untouched, requested, confirmed, follow, full;
} WTRates;

typedef struct {
    uint64_t source, first, opposite;
    uint32_t owner, applied, revision;
} EffectCycle;

typedef struct {
    EffectCycle effects;
    WFrame previous, latest;
    WGlide glide;
    uint8_t direction;
    uint8_t mover;
    uint32_t mover_frame;
    uint64_t changed;
    WImpact impact;
    WArmor armor;
    uint64_t armor_time, steady, armor_before;
    uint32_t armoring;
    bool charge_edge;
    uint8_t constant;
    bool held;
    uint64_t when, before, gauge_time, sender_time;
    uint32_t lag, prior_lag, intent;
    uint32_t frame, prior_frame, gauge, series, reaction_edge, vital_edge;
} WRemote;

/* Receipt time protects the order and eligibility of AP/terminal
   readback. Pose, focus, body and reaction need fresher observations.
   A delayed reliable edge must never reset those shorter lifetimes. */
static inline uint64_t w_sample_at(uint64_t receipt, uint32_t lag) {
    return lag < receipt ? receipt - lag : 0;
}

static inline uint64_t w_motion_at(const WRemote *remote) {
    return w_sample_at(remote->when, remote->lag);
}

static inline uint64_t w_prior_at(const WRemote *remote) {
    return w_sample_at(remote->before, remote->prior_lag);
}

/* A remote pose echo was sampled AFTER our corresponding local send.
   Budget a score assist from that earliest possible sample, adjusted
   by the spacing between the two sender samples. It can only shorten
   the local decision lease, never extend it or change AP/motion. */
static uint32_t w_intent_age(const Campaign *campaign, uint64_t sample, uint32_t lag) {
    return campaign_sample_age(campaign, sample, lag);
}

typedef struct {
    WFrame frame;
    uint64_t recorded, retry;
    uint32_t index;
    unsigned revision, deliveries;
    uint64_t pending_at;
    WArmor pending_phase;
} WTerminal;

typedef struct {
    WLimb limb;
    uint64_t received;
    uint32_t serial, index;
} WPending;

typedef struct {
    uint16_t index;
    uint8_t area, priority;
} WJob;

typedef struct {
    uint64_t seen, first;
    uint32_t revision, serial;
} WLocalEnd;

/* A direct component may retire between two actor sweeps. Keep only
   current-attempt evidence, never pointers to a retired scene. */
typedef struct {
    uint64_t alive, zero, first, observed, issued, last, accepted;
    uint32_t life, revision, host, maximum, base;
    uint16_t site;
    bool verified, closed;
} WBreak;

typedef struct {
    WBreak broken;
    WLocalEnd closing;
    WObjective last;
    uint64_t retry;
    uint32_t deliveries, life, revision, previous, applied;
    uint64_t observed;

    struct {
        uint64_t watched, sent, first, arrived, last;
        uint32_t revision, serial;
        uint16_t site, source;
        uint64_t attempted;
        bool paired, used;
    } step;
} WGoalState;

enum { WL_LEASE = 160 };

typedef struct {
    uint64_t key;
    uint32_t life, unused;
} WLook;

typedef struct {
    WHeader header;
    WLook row[W_BURST];
} WLookPacket;

typedef struct {
    WLook received[W_BURST];
    uint64_t arrival, sent, noticed, marked, post;
    uint32_t serial, count, pulses, readback;
} WLookout;

_Static_assert(sizeof(WLook) == 16 && sizeof(WLookPacket) <= 1000, "lookout snapshot");

typedef struct {
    const WFinish *finish;
    const WSubject *team;
    uint32_t life[8], marked;
    uint8_t witnessed, zero, reported;
    uint64_t since, checked, announced;
    unsigned slot, pulses, observed;
} WCleanup;

typedef struct {
    WLookout lookout;
    WAudience audience;
    WCleanup cleanup;

    struct {
        unsigned posted, landed, old, held, parts, drive, charge, gauges, unconfirmed;
    } timing;

    unsigned capture_ticks, watch_ticks, angle_conflicts;
    unsigned crowded_views, parked_views, unselected_views;
    WTRates rates[2];
    unsigned intervals, starved, oldest, close_intervals, close_late, close_max;
    uint64_t room, epoch, peer_epoch, now, scan, post, logs, seated, lease;
    uintptr_t primary, guest;
    bool host, published_down, rescan;
    const StagedGroup *published_group;
    unsigned observed_idle, step_q8, step_count, spares, fall_steps;
    int32_t mission;
    uint32_t scene, peer_scene;
    uint32_t sweep, serial, spawn, cursor;
    ActiveMaps index;
    WArea areas[W_MAPS];
    unsigned count, units, queued, visit, end_cursor;
    uint64_t last_zero;
    unsigned bind_miss, live_miss, redirects, checks, unequal, verified_dead;
    unsigned sight_read, sight_down, sight_stuck;
    unsigned focus_samples, focus_matches, focus_stalls, focus_offers;
    uint64_t trace_start;
    unsigned trace_count;
    unsigned down_mask;
    uint16_t active[W_MAX];
    uint64_t alert[W_MAX];
    uint64_t alert_scan;
    WJob jobs[W_MAX];
    uint64_t protection[W_MAX];

    struct {
        uint64_t changed[(W_MAX + 63) / 64];
        uint32_t sweep, revision;
    } coverage;

    WFrontLog front[16];
    /* Map a catalog ordinal to transient storage, independently of the
       order either peer actually sees the population. Never a wire ID. */
    uint16_t resident[W_MAX], source[W_MAX];
    unsigned used;
    AVWatch waits[AV_WAITS];
    uint32_t watch_turn;
    WTerminal terminal[W_CUES];
    unsigned finals, archived, retired;
    WPending pending[W_PENDING];
    unsigned next, queued_parts, wire_parts, played_parts, lost_parts;
    unsigned shields, thresholds, immunity, effects, phase_rejects;
    unsigned shield_held, shield_recovered, shield_lapsed, shield_edges, shield_declined;
    unsigned effect_budget, late_effects, phase_checks, phase_matches;
    unsigned phase_pairs, phase_retries, post_witness, effect_visible;
    unsigned held, freed, late, reacted, reaction_retry, reaction_rejects;
    uint64_t report_at;
    uint32_t last_totals;
    WTotals totals;
    unsigned tx, rx, edges, misses, stale, refused, pose, turn, ap, kill, actions, aim, place,
        gauges;
    unsigned blends, underflows, reseeded;
    unsigned delayed, recovered, declined;
    unsigned script_seen, script_cut, script_retry;
    WGoalState objectives[W_COUNT(w_proxies)];
    unsigned next_goal, goal_sent, goal_ap, goal_dead, goal_missed, goal_diff, goal_expired;
    unsigned next_return;
} WService;

static WService ws;
#include "world/actors/population.h"
#include "world/controller/combat/coverage_tick.h"
#include "world/behavior/focus.h"
#include "world/behavior/vision.h"
static uint16_t indices[W_HASH];
static uint16_t wr_labels[W_MAX]; /* diagnostic reverse index, never a role grant */
static uint16_t w_rule_index[W_MAX];

typedef struct {
    uint16_t mst, entity;
} WDriver;

#include "content/tables/world/directors.inc"
static uint8_t w_driven[W_MAX];
static bool w_ready;
