/* Campaign-local state. StoryFrame is the periodic snapshot; pointers and callback mailboxes stay
 * local. */
enum {
    STORY_PACKET = 64,
    STORY_VERSION = 30,
    HEARTBEAT = 110,
    FRESH = 2200,
    MENU_MS = 450,
    MENU_INPUT_MS = 1100
};

#include "campaign/selection/suggestion_types.h"
#include "campaign/selection/ballot.h"
#include "campaign/interactions/boarding_policy.h"
#include "campaign/interactions/supply_policy.h"

/* StoryFrame.hit has a rule-specific meaning. Only for a boundary is it
   one of the following states, never an occurrence number. */
enum CrossingStage {
    CROSSING_ABSENT = 0,
    CROSSING_PRESENT = 1,
    CROSSING_BOTH_PRESENT = 2,
    CROSSING_RELEASED = 3
};

/* 'opened' is a local observation on the current pause revision.
   BACK means this pilot has dismissed Pause, not permission to close
   any other layer. The map is still held until the other seat agrees. */
enum { PAUSE_OPENING, PAUSE_HELD, PAUSE_BACK };

/* Ordinals in the pinned area's table, not native marker numbers.
   A survivor freezes its history when it sees the other pilot go down. */
enum { CP_MARK_BITS = 8 };

/* Snapshot, never an imperative RPC. All integer fields are little-endian
   on the two supported x64 clients. Reliably repeat transitions; ordinary
   updates also carry the last vote, receipt and per-rule pulse numbers. */
typedef struct {
    uint64_t room, epoch, saw_epoch, menu_mask;
    uint64_t available, cleared, locked;
    uint64_t known[FLAG_WORDS], on[FLAG_WORDS];
    uint32_t table, seq, chapter;
    Ballot plan;
    uint16_t live, pending, marker, highlight, credit, consent;
    uint8_t version, host, mode, menu_mode, book, cp, film, retry;
    uint8_t down, answer, agreed, released, focus, veto;
    /* Echo of the partner's KO. Down: mutually retained lethal hits.
       Not down: AC6 already processed this owner's last AP and loss.
       Neither form is a menu choice or an instruction to retry. */
    uint16_t defeat;
    uint8_t hit[MAX_INPUTS];
    RadioTx radio;
    uint32_t launch;
    GaugeWire gauge;
    ReadingWire reading;
    uint32_t cycle; /* one-based to keep zero distinct from raw cycle zero */
    /* Existing alignment space. These are local observations, never
       the partner's authority to change a result, dialog or journal. */
    uint16_t due;
    uint8_t handoff, dialog;
    uint64_t level[(MAX_INPUTS + 63) / 64];
    uint8_t cycles[MAX_INPUTS];
    RadioRx speech;
    uint32_t revision, scene, clip, skip;
    uint8_t pause, opened, route_veto, supply;
    uint16_t knockout, witness; /* current local KO or living pilot's echo */
    DuoWire duo;
    uint32_t cp_cell;
    CineWire cue;
    ShowTimes show;
    uint16_t boarding_site; /* travel rule ordinal + 1 */
    uint8_t boarding_stage, cp_history;
    OrderWire order;
    HallWire hall;
    MomentWire moments;
    OutcomeWire outcome;
    MilestoneWire milestones;
    WaveWire waves;
    ReelWire reel;
} StoryFrame;

#include "campaign/events/encounter_state.h"
#include "campaign/events/score.h"
_Static_assert(offsetof(StoryFrame, reading) == 324,
               "reading barrier occupies two reclaimed gauge words");
_Static_assert(offsetof(StoryFrame, radio) == 304 && offsetof(StoryFrame, speech) == 524,
               "two four-byte radio receipts, no new channel");
_Static_assert(offsetof(StoryFrame, knockout) == 548 && offsetof(StoryFrame, duo) == 552,
               "KO tickets use the existing departure alignment gap");
_Static_assert(offsetof(StoryFrame, due) == 332 && offsetof(StoryFrame, dialog) == 335
                   && offsetof(StoryFrame, level) == 336,
               "outcome and dialog report offsets");
_Static_assert(sizeof(Ballot) == 12 && offsetof(StoryFrame, hit) == 140
                   && offsetof(StoryFrame, reel) == 992 && sizeof(StoryFrame) == 1000,
               "story frame ABI");

typedef struct {
    uint16_t mst, slot, region, depth;
    double nx, nz;
} GateStrip;

static const GateStrip gate_strips[] = {
#include "content/tables/campaign/passages.inc"
};

enum { N_PASSAGES = sizeof gate_strips / sizeof *gate_strips };

typedef struct {
    uint64_t grant, guest, contact, deadline;
    uint32_t scene, left;
} ScanBreak;

typedef struct {
    uint64_t at;
    uint32_t scene;
    double last, entry;
    int approach;
    bool touched, across;
} StripTrack;

typedef struct {
    uint64_t last[MAX_INPUTS], since[MAX_INPUTS], lease[MAX_INPUTS];
    uint64_t witness_at[MAX_INPUTS];
    GaugeState gauge;

    struct {
        uint64_t since;
        bool reported;
    } door[DOOR_SITES];

    struct {
        uint64_t accepted;
        unsigned report;
    } circuits[TD_CIRCUITS + 1];

    uint64_t wait_scan[MAX_INPUTS];
    ReadingWork reader;
    ScanBreak scan_break;
    TripWork traps;
    uint8_t received[MAX_INPUTS], out_seq[MAX_INPUTS];
    bool released[MAX_INPUTS], recovered[MAX_INPUTS];
    uint64_t token;
    uint64_t local, peer;
    uint16_t mission, agreed_cp;
    unsigned cursor;
    unsigned phase_cursor;
    uint8_t held[MAX_INPUTS];
    EpEvidence evidence[MAX_INPUTS];
    EpLedger ledger;
    uint64_t phase_live;
    uint64_t holding_since[MAX_INPUTS];
    uint64_t poll, diag, board_since, board_ack, board_grant, aboard, passenger_since;
    uint16_t active_ride; /* one mission can contain successive lifts */
    uint8_t cabin_note, boarding_note;
    uint64_t cabin_at;

    struct {
        uint64_t since;
        uint32_t here, there;
        uint16_t a, b;
        bool told;
    } split;

    bool lock_seen, lock_used, enqueued;
    unsigned visit_bits;
    uint64_t choice_at, film_wait;
    bool waiting_film, sent_film, waiting_gate;
    bool choice_warned;
    uint8_t conflict, supplied, delivered, admitted_station;
    StripTrack passage[N_PASSAGES];
    MomentWork moments;
    MilestoneWork milestones;
    RadioWork radio;
    uint64_t last_voice;
    WaveWork waves;
    ScoreBook score;
} Inputs;

/* Short-lived proof of the local attempt, independent of the actor
   pointers which expire during teardown. Never persisted to a save. */
typedef struct {
    HallWire pair;
    uint64_t token, local, started, arrived, next;
    uint8_t reason;
    bool active, issued, accepted, failed, leave, unpair, solo;
} RetireTrack;

typedef struct {
    StoryFrame me, peer;
    RetireTrack exit;
    Inputs input;
    Menu menu;
    TitleCache title;
    StoryOffer offer;
    Nomination suggestion; /* garage advice; never part of a vote */
    LocalChoice choice;    /* a real local row press, not the other pilot's message */
    unsigned writer;
    uint64_t accepted_at, accepted_menu, requested_at, back_order, back_start;
    bool back_reported;
    bool terminal, quiet, returned, left_title;
    uint64_t rx, tx, book_at, menu_at, plan_at, go_at, nav_at, retry_at, down_at, observed_at;
    uint64_t menu_arm, menu_turn, attempt, attempt_peer, follow, post, post_epoch;
    /* A native click may precede the peer's first mission-list sample.
       Not a YES until both lists rule out a real route decision. */
    uint64_t selected_arm;

    struct {
        uint64_t prompt, arm;
        uint32_t ticket;
        bool clicked;
    } review;

    uint32_t proposed_here;
    uint64_t protecting, protect_arm;
    DuoDeparture departure;
    TcTrail flight_receipts;
    uint64_t last_probe;
    DuoMotion motion;
    CineWatch cinema;
    ReelWatch projection;
    OutcomeWork outcome;
    HallWire result;
    uint64_t result_at;
    uint64_t split_since;
    uint32_t split_stamp;
    bool split_held;
    uint64_t pause_token, pause_at, pause_manual, pause_back, pause_since, clip_token, clip_at;
    uint32_t prior_ticket, attempt_cell;
    uint32_t interrupted_retry;
    RetryTarget retry_target;
    StoryDecision retry_selection;
    uint64_t retry_blocked, sortie_blocked;
    Journal retry_journal, sortie_journal, invitation_journal;
    uint8_t retry_reason;
    bool retry_known;
    uint64_t previous_marks;

    struct {
        uint64_t epoch, peer, since, last;
        uint32_t seq, cell;
        uint16_t knockout, marker;
        bool ready;
    } rescue;

    uint64_t loss_at, garage_diag;
    uint64_t held_life;

    struct {
        uint64_t at, token, peer;
        uint16_t ko;
    } last_ap;

    unsigned garage_report;
    uint32_t loss_sent, loss_pair;
    int settlement;
    uint16_t ko_serial;
    uint8_t seen_marks;
    bool cp_baseline;
    uint8_t cp_reason;
    uint16_t manual, await_credit;
    uint32_t credit_cycle;
    uint8_t previous_mode, consent_mode;
    bool urgent, manual_launched, skippable, receipt;
    enum StoryCue cue;
    enum StoryIssue issue;
    char status[121];
} Story;

static Story story;
static uint32_t next_token, next_frame;
