#ifndef TANDEM_CAMPAIGN_STORY_H
#define TANDEM_CAMPAIGN_STORY_H

#include "runtime/context.h"
#include "content/gameplay.h"
#include "campaign/progress/capture.h"

/* Call once at verified-image bootstrap, before accepting a friend.
   On any incompatible slot the entire story layer stays pass-through. */
bool story_install(uintptr_t image, TandemRead read);
void story_uninstall(void);

enum StoryActivity { STORY_NONE = 0, STORY_CAMPAIGN = 1 };
enum StoryActivity story_activity(int32_t id);
const StagedGroup *story_staged(const Campaign *campaign);
bool story_owns_output(const Campaign *campaign, uint32_t entity, int32_t marker);
bool story_point_title(const Campaign *campaign, unsigned ordinal, char out[POINT_CAPTION]);
uint64_t story_lookout(const Campaign *campaign);
uint16_t story_cleanup_wait(const Campaign *campaign);

/* A loaded non-contract map is a personal activity, not a title
   screen. Keep the Steam session and leave that copy of AC6 alone. */
static inline bool story_personal(int32_t id) {
    return id > 0 && id != AC6_GARAGE_MISSION && story_activity(id) == STORY_NONE;
}

static inline const char *story_personal_name(int32_t id) {
    if (TD_GAMEPLAY == TD_INFERNO && id >= 9417 && id <= 9425)
        return "Arena";
    if (TD_GAMEPLAY == TD_ARMOURY
        && ((id >= 9430 && id <= 9432)
            || (id >= 209400 && id <= 269432 && id % 10000 >= 9400 && id % 10000 <= 9432)))
        return "Arena";
    return id >= 9200 && id <= 9206                 ? "Training"
           : id == 9100                             ? "AC Test"
           : id >= 9400 && id <= 9416 && id != 9407 ? "Arena"
                                                    : "Solo activity";
}

unsigned story_partner_activity(void);
unsigned story_partner_kits(void);
bool story_paused(void);
bool story_intermission(void);
bool story_reading(void);

/* A stock Archive dialog can hold the simulation before the local
   collection reaches the other pilot. This exception is not permission
   to process ordinary world inputs or another player command. */
enum { ARCHIVE_HERE = 1, ARCHIVE_THERE = 2 };

unsigned story_archive_window(const Campaign *campaign);
/* A currently polled, standalone shutter needs only the shared terminal
   pulse, not a second Talk action with its own meter and prompt. */
bool story_shutter_wait(const Campaign *campaign, unsigned actor, unsigned placement);

/* Local presentation, never part of StoryFrame or a grant. */
enum StoryCue {
    CUE_NONE,
    CUE_BOARD_LIFT,
    CUE_WAIT_LIFT,
    CUE_BOARD_PAD,
    CUE_WAIT_PAD,
    CUE_AREA,
    CUE_WAIT_AREA,
    CUE_ENTRANCE,
    CUE_WAIT_ENTRANCE,
    CUE_SUPPLY,
    CUE_WAIT_SUPPLY,
    CUE_PAIRED,
    CUE_DIFFER_CYCLE,
    CUE_DIFFER_LIST,
    CUE_UNSETTLED_RESULT,
    CUE_SPLIT_RESTART,
    CUE_PAUSE_BACK,
    CUE_WAIT_TRANSFER,
    CUE_STALLED_TRANSFER
};
enum StoryCue story_cue(void);

/* Current impediment, not a history or a second copy of the ballot.
   Local only. Values are also used in ui.advice diagnostic rows. */
enum StoryIssue {
    ISSUE_NONE = 0,
    ISSUE_RECORDS,
    ISSUE_UNLOCKS,
    ISSUE_CONTINUATION,
    ISSUE_CYCLE,
    ISSUE_UNREADABLE,
    ISSUE_UNCREDITED,
    ISSUE_CHAIN_GAP,
    ISSUE_STARTS,
    ISSUE_ONE_FAILED,
    ISSUE_CHECKPOINT,
    ISSUE_CHOICE_MISSING,
    ISSUE_CHOICE_WAIT,
    ISSUE_CHOICE_VETO,
    ISSUE_REGROUP,
    ISSUE_MOTION,
    ISSUE_NO_PAUSE,
    ISSUE_ROUTE,
    ISSUE_COUNT
};
enum StoryIssue story_issue(void);

enum { EXIT_NONE, EXIT_GAP, EXIT_WAIT, EXIT_ISSUED, EXIT_STALLED };

unsigned story_exit_state(const Campaign *campaign);
bool story_unpair(void);
bool story_retire_pending(void);
/* Serialized by the game menu owner, never run by a packet/worker. */
void story_retire_menu(const Campaign *campaign, uintptr_t root);
bool story_quiet(void);
/* A one-shot presence hint may replace ordinary garage silence, not a
   result, movie, shop, team choice or active mission. Presentation only. */
bool story_can_recap(const Campaign *campaign);
/* A new checkpoint reached by the living pilot *after* witnessing
   this knockout. Not a reload ticket or a change to the local snapshot. */
uint16_t story_recovery(const Campaign *campaign);
/* A recent one-way ascent on the same side of an already shared
   geometry switch. No standing privilege to warp to a partner. */
uint16_t story_ascent(const Campaign *campaign);
/* A disabled partner can remain part of the exact live attempt even
   when AC6 no longer renders their character in the survivor's cell. */
bool story_spectator_witness(const Campaign *campaign);
bool story_skippable(void);
uint64_t story_skip_ticket(void);
/* Local instance of a wait, not the film ID. Never a sortie vote. */
uint64_t story_wait_ticket(void);

/* Presentation only. A locally observed page is not a readiness vote. */
enum StoryLobby { LOBBY_UNKNOWN, LOBBY_GARAGE, LOBBY_DESIGN, LOBBY_STORE, LOBBY_SORTIE };
enum StoryLobby story_lobby(void);
uint16_t story_selection(void);

enum { CARD_LIST = 1, CARD_PROPOSED, CARD_ACCEPTED, CARD_LAUNCH };

enum { MODE_UNKNOWN = 0, MODE_STORY = 1, MODE_REPLAY = 2 };

enum { CARD_SAVE_NONE, CARD_SAVING, CARD_NO_BACKUP, CARD_SKIP_SENT };

/* Localized display only. No labels or overlay state on the wire. */
typedef struct {
    char name[160], mine[18], peer[18];
    char suggestion[232];
    uint64_t prompt; /* local notice on this mission list only */
    uint32_t ticket;
    uint16_t mission;
    uint8_t stage, save;
    bool replay, ready, partner_ready, cancelable, in_list, route;
} StoryOffer;

bool story_offer(StoryOffer *out);

/* Local F2 question, never transmitted. A contextual yes/no may not
   become an answer to an unrelated vote between input and game update. */
enum {
    ASK_NONE,
    ASK_LIST,
    ASK_SORTIE,
    ASK_PREP,
    ASK_ROUTE,
    ASK_CHOICE,
    ASK_MISSING,
    ASK_RETRY,
    ASK_RESTART,
    ASK_RETURN,
    ASK_SKIP = 11
};

enum { ASK_YES = 1, ASK_NO = 2, ASK_RECORDED = 4, ASK_SELECTED = 8 };

typedef struct {
    uint64_t room, local, peer, ticket;
    uint32_t cell;
    uint16_t mission, marker, highlight, detail;
    uint8_t kind, mode, option, actions;
} StoryDecision;

_Static_assert(sizeof(StoryDecision) == 48, "decision snapshot layout");
StoryDecision story_decision(const Campaign *campaign);
/* A *new* checkpoint request, separate from answering a proposal.
   Returns no command for an empty, disputed or unobserved checkpoint. */
StoryDecision story_retry_request(const Campaign *campaign);

static inline bool story_same_decision(const StoryDecision *a, const StoryDecision *b) {
    return a->room == b->room && a->local == b->local && a->peer == b->peer
           && a->ticket == b->ticket && a->cell == b->cell && a->mission == b->mission
           && a->marker == b->marker && a->highlight == b->highlight && a->detail == b->detail
           && a->kind == b->kind && a->mode == b->mode && a->option == b->option
           && a->actions == b->actions;
}

static inline bool story_accepts(const StoryDecision *decision, unsigned input) {
    return decision->kind
           && !!(decision->actions
                 & (input == CAMPAIGN_CONFIRM   ? ASK_YES
                    : input == CAMPAIGN_DECLINE ? ASK_NO
                                                : 0));
}

void story_guarded(const Campaign *campaign, const StoryDecision *shown);
/* Stable live-journal facts only. A title can discuss earlier points,
   but is never a witness that any profile or mission is durable. */
/* between can request a bounded sampling pause. Its book is for a
   local equality check only. No flags, actions or peer packets are
   inferred from the absence of the next rendered frame. */
unsigned story_read_point(const Campaign *campaign, PointBook *out, bool *between);
/* Candidate for the local campaign worker, not permission to write a
   save or confirmation that a previous clear is durable on disk. */
bool story_read_capture(const Campaign *campaign, StoryCapture *out);
bool story_title_ready(const Campaign *campaign);

static inline unsigned story_point_facts(const Campaign *campaign, PointBook *out) {
    return story_read_point(campaign, out, NULL);
}

/* Called only after PR_BOOKS on this serialized sample. Local launcher
   only: admitted claims positively observed in this cycle's journal. */
uint64_t story_point_awards(void);
uint64_t story_point_passage(void);
uint16_t story_point_leg(void);
typedef void (*StoryGarageHandler)(uintptr_t image, TandemRead read, uintptr_t view, bool submenu);
void story_garage_handler(StoryGarageHandler after);
/* After AC6's own CSMenuMan update. Called at the title, garage and
   in-game menus even before a room has been established. This callback
   is not inside the serialized story/flow dispatch. */
typedef void (*StoryMenuHandler)(uintptr_t image, TandemRead read, uintptr_t root);
void story_menu_handler(StoryMenuHandler after);
/* Observation after AC6 consumes the local map/UI decision. Rendering
   only, on the map owner. No input, retry or pause authority. */
typedef void (*StoryMapPresentation)(uintptr_t world, uintptr_t pilot);
void story_map_presentation(StoryMapPresentation after);

/* Local ESD dispatch, outside the game-state lock. No handle is a
   transferable identity. known is a bit mask of integer arguments.
   A true admission can affect only an eligible negative f56 or f325;
   completion f332 and command results are always observational. */
typedef struct {
    uint64_t handle;
    uint32_t map, script, model, ordinal, entity, placement, code, button;
    int32_t arg[4];
    uint8_t argc, known, query, positive;
} StoryTalkCall;

typedef void (*StoryTalkHandler)(const StoryTalkCall *call);
typedef bool (*StoryButtonHandler)(const StoryTalkCall *call);
void story_talk_handler(StoryTalkHandler after);
/* Optional cheap, non-consuming query. The admitting handler still
   performs the final authorization after all local controller tests. */
void story_button_probe(StoryButtonHandler pending);
void story_button_handler(StoryButtonHandler admit);
/* Poll after story_tick, game dispatch only. Returns one local AC6
   resupply command edge (1-based station ordinal), 0 if none. Present
   rechecks the exact live geometry rather than trusting a peer key. */
uint32_t story_supply_used(const Campaign *campaign);
bool story_supply_present(const Campaign *campaign, uint32_t ordinal);

/* Tick during transitions and while unlinked, not just when a replica is
   seated. Dispatch the received bytes under the same lock as story_tick.
   Neither receive nor an observer tick executes game code. A nonzero
   mission_view comes only from the owning mission-list update (after its
   original call); never retain the view on behalf of this module. */
void story_tick(const Campaign *campaign);

/* Serialized scalar evidence only. Never read the game from the F9 path. */
enum { STORY_MARK_LIMIT = 34 };

void story_mark(const Campaign *campaign, uint32_t marker);
bool story_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n);
/* Gates guest readiness. Do not gate menu input, the transport or flow
   observations on this result. The status string is borrowed until tick. */
bool story_approved(const Campaign *campaign);
bool story_checkpoint_split(const Campaign *campaign);
/* An attempt can still own its receipts while physical play is suspended. */
bool story_simulation(const Campaign *campaign);
bool story_tag_live(const Campaign *campaign);
/* Presentation only: permission to keep following an existing local
   body. Does not admit a camera packet, a pose or any game action. */
bool story_watch_live(const Campaign *campaign);
bool story_waiting_for_passenger(const Campaign *campaign);
bool story_check_motion(void);
const char *story_status(void);

#endif
