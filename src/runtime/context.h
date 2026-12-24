#ifndef TANDEM_CAMPAIGN_CONTEXT_H
#define TANDEM_CAMPAIGN_CONTEXT_H
#include "game/seat_binding.h"
#include "content/missions.h"
#include "game/reader.h"
#include "recovery/protocol.h"
#include "network/meeting.h"
#include "world/actors/model.h"
#include "content/watch.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* Build-time placement ordinals, scoped to a single scripted start.
   The pointer is into immutable local metadata, never a wire field. */
typedef struct {
    uint16_t count, slot[8];
} StagedGroup;

/* Local scheduling hints only. The finished viewport, aim point and
   callback measurements never leave the local process as world data. */
typedef struct {
    uint64_t at;
    float row[4][3], half_width, half_height, near_z;
} PlayView;

typedef struct {
    uint64_t at, epoch;
    float point[3];
} PlayLook;

typedef struct {
    unsigned mean_us, last_us, queued;
} PlayCost;

/* Handoff fences are separate by clock. Never compare a host timestamp
   with the receiving computer's uptime. */
typedef struct {
    uint64_t sender, local;
} ProjectionFence;

/* Single owner observation on this engine turn, never a peer AP value. */
enum { PILOT_UNREAD, PILOT_POSITIVE, PILOT_ZERO_EDGE };

/* A room can outlive a checkpoint reload. The epochs identify the two
   current worlds; only campaign_id identifies the saved run. Game and menu
   callbacks borrow the context under the same lock as the network worker. */
typedef struct Campaign {
    uintptr_t image, mission_view; /* mission_view only on the sortie menu update */
    TandemRead read;
    const TandemState *state;
    const TandemIdentity *self;       /* zero identity if !positioned */
    const CandidateIdentity *guest;   /* partner's local body on either machine, or NULL */
    const GuestSeat *pin;             /* NULL if no guest */
    uint64_t now;                     /* monotonic local milliseconds */
    uint64_t room, epoch, peer_epoch; /* random link ID, local and peer generations */
    int32_t mission, peer_mission;    /* -1 if unknown */
    uint32_t scene, peer_scene;       /* current local cell keys */
    float center[3];                  /* current local cell origin when world=true */
    int32_t peer_xyz[3];              /* peer in local display space when synced */
    int16_t sight[2];                 /* local horizontal aim for wingmate compass */
    PlayView view;
    PlayLook look;
    PlayCost cost;
    bool host, linked, engine, world, synced;
    TDWatch *content;    /* serialized local compatibility observations, never a wire field */
    PointID campaign_id; /* set only for a locally selected, mutually admitted run */
    bool crew_present, library;
    /* UI only. The pilot stream is too old to simulate but this
       client's renderer can still verify the existing ally's body. */
    bool tag_gap, watch_contact;
    /* true only in the same live mission and cell with recent peer evidence */
    bool down, peer_down;
    bool motion_hold; /* authored pause/reading, not a script rendezvous */
    /* A story visitor can play the host's contract on a disposable
       personal profile. Never infer isolation from a peer message. */
    bool visitor_isolated, visitor, peer_visitor;
    unsigned difficulty; /* host setting: 0 normal, 1 duo, 2 challenge */
    bool friendly_fire, duel;
    unsigned kits;    /* 1+remaining repair kits; zero if unknown */
    uint32_t rescues; /* completed local AP recoveries due to the partner */
    unsigned action;  /* local in-game UI confirmation; zero otherwise */
    /* 1..15 core, 16..31 build, 32..63 world, 64..95 story, 96..127 player.
       Payload is copied immediately; max 1000 unreliable or 16384 reliable.
       Sender ID and generation are added outside each typed message. */
    bool (*send)(uint16_t type, const void *packet, size_t length, bool reliable);
    /* Private scalar diagnostics. Names are short source constants, not player input. */
    void (*report)(const char *name, int64_t a, int64_t b, int64_t c);
    /* In-game status bar, message copied immediately, up to 120 UTF-8 bytes. */
    void (*notice)(const char *text, unsigned duration_ms);
    const PointPanel *points; /* read-only, worker-owned status */
    /* Local, non-blocking proof from the paired recovery relay. The
       story coordinator never opens a save or interprets UI labels. */
    bool (*point_ready)(const struct Campaign *, const PointBook *, bool listed);
    bool (*point_title)(const struct Campaign *, unsigned ordinal, char out[POINT_CAPTION]);
    bool point_advice;             /* UI consumes the typed status directly */
    TcMoment showtime;             /* presentation only, never simulation time */
    uint64_t wait_ticket;          /* local F2 action only, never transmitted */
    uint64_t action_clip;          /* exact pair of showings for a skip vote */
    uint64_t pose_path, pose_data; /* last echoed local send, any / actual motion only */
    uint64_t pose_sender;          /* sender stamp of the pose which echoed pose_data */
    uint16_t cleanup_wait;         /* local, live script observation; never transmitted */
    uint64_t lookout;              /* local story predicates, never serialized as ordinals */
    const StagedGroup *staged;     /* no combat for verified, not-yet-enabled actors */
    /* A local script may already own a world signal. A positive receipt
       can suppress a redundant visual; it can never start an event. */
    bool (*script_output)(const struct Campaign *, uint32_t entity, int32_t marker);
    /* Local authoring bridge. A completed script edge can suggest a
       near-term resample of that one subject. UINT16_MAX selects its
       whole authored group. No direct actor or spawning rights. */
    void (*attention)(const struct Campaign *, uint16_t entity, uint16_t placement);
    ProjectionFence (*projection_fence)(const struct Campaign *, uint64_t actor_key);
    CutStatus (*release_cut)(const struct Campaign *, uint64_t source, WorldCut *);
    bool (*step)(const struct Campaign *, uint16_t entity, uint16_t placement, WorldStep *);
    bool (*step_current)(const struct Campaign *, const WorldStep *);
    /* Local encounter coordinator. Interest schedules work; it is not
       a repair permit. A cohort is read-only and contains no handles. */
    bool (*cohort)(const struct Campaign *, uint16_t entity, WorldCohort *);
    void (*interest)(const struct Campaign *, uint16_t entity, uint16_t placement, WorldCue why);
    /* Validate the local lethal receipt; execute only from the engine,
       after both copies acknowledge this exact pair of knockouts.
       0 = unavailable, 1 = ready/applied, -1 = stock game declined. */
    int (*settle)(const struct Campaign *, bool apply);
    /* A surviving pilot can hit zero in AC6 itself, without a Tandem KO.
       Only a previously knocked-out spectator can complete its own
       retained debit. Nothing here is a mission failure/retry command. */
    unsigned owner_ap;
    uint64_t held_life;
    int (*finish_down)(const struct Campaign *, uint64_t held_life);
} Campaign;

static inline void campaign_evidence(const Campaign *campaign, enum TDSource source, uint32_t key,
                                     uint32_t expected, uint32_t actual) {
    if (!campaign->content || !campaign->linked)
        return;
    if (td_record(campaign->content, campaign->room, campaign->epoch, campaign->mission,
                  campaign->now, source, key, expected, actual)
        && campaign->report) {
        campaign->report("content.mismatch", source, campaign->mission, key);
        if (expected || actual)
            campaign->report("content.values", source, expected, actual);
    }
}

/* Bound the age using two local stamps and a difference between two
   sender stamps. Never subtract clocks from different PCs. The local
   motion send preceded its echo, so this is conservative, not a ping
   measurement. A newer source may shorten the estimate, never the
   independently measured transport lag. */
static inline uint32_t campaign_sample_age(const Campaign *campaign, uint64_t sample,
                                           uint32_t lag) {
    if (!sample || !campaign->pose_sender || !campaign->pose_data
        || campaign->pose_data > campaign->now)
        return lag;
    uint64_t age = campaign->now - campaign->pose_data;
    if (age >= UINT32_MAX)
        return UINT32_MAX;
    if (campaign->pose_sender >= sample) {
        uint64_t diff = campaign->pose_sender - sample;
        if (diff >= UINT32_MAX - age)
            return UINT32_MAX;
        age += diff;
    } else {
        uint64_t diff = sample - campaign->pose_sender;
        age = diff < age ? age - diff : 0;
    }
    return age > lag ? (uint32_t)age : lag;
}

enum {
    CAMPAIGN_CONFIRM = 1,
    CAMPAIGN_DECLINE = 2,
    CAMPAIGN_RETRY = 3,
    CAMPAIGN_END_WAIT = 4,
    CAMPAIGN_READY = 5,
    CAMPAIGN_LEAVE = 6,
    CAMPAIGN_PAUSE = 7,
    CAMPAIGN_SKIP = 8,
    CAMPAIGN_SPECTATE = 9,
    CAMPAIGN_PING = 10,
    CAMPAIGN_TRANSFER = 11,
    CAMPAIGN_DUEL = 12,
    CAMPAIGN_VISIT = 13,
    CAMPAIGN_RESTART = 14,
    CAMPAIGN_RETURN = 15,
    CAMPAIGN_RESUME = 16,
    CAMPAIGN_MARK = 17,
    CAMPAIGN_REGROUP = 18,
    CAMPAIGN_NO_ROLLBACK = 19,
    CAMPAIGN_RECOVER_FIRST = 20,
    CAMPAIGN_RECOVER_END = CAMPAIGN_RECOVER_FIRST + POINT_LIMIT,
    CAMPAIGN_DISBAND = CAMPAIGN_RECOVER_END
};

static inline bool campaign_turn_back(unsigned action) {
    return action == CAMPAIGN_RETURN || action == CAMPAIGN_DISBAND;
}
#endif
