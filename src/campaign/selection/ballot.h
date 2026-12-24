#ifndef TANDEM_MISSION_BALLOT_H
#define TANDEM_MISSION_BALLOT_H

#include <stdint.h>

/* Both peers send their own ballot in the campaign snapshot. The ticket
   binds a proposal to one visit and distinguishes two attempts at the same
   mission. An invitation, highlight or suggestion never constitutes a vote. */
enum PlanKind { PLAN_NONE = 0, PLAN_SORTIE = 1, PLAN_RETRY = 2, PLAN_RESTART = 3 };

enum PlanStage {
    PLAN_IDLE = 0,
    PLAN_PROPOSED = 1, // The host has named the action.
    PLAN_READY = 2,    // Local consent and preconditions hold.
    PLAN_RELEASED = 3, // The host has observed two ready ballots.
    PLAN_APPLIED = 4,  // Local dispatch, not proof the map loaded.
    PLAN_CANCELED = 5
};

enum PilotVote { VOTE_PENDING = 0, VOTE_YES = 1, VOTE_NO = 2 };

/* A sortie cannot carry a checkpoint. This field instead describes the
   pilot's local backup decision. It never requests a remote save change. */
enum BackupReview { SAVE_NONE = 0, SAVE_WAIT = 0x5101, SAVE_ASK, SAVE_SKIP };

typedef struct {
    uint32_t ticket;
    uint16_t id;

    union {
        uint16_t marker;     // Checkpoint when retrying.
        uint16_t protection; // BackupReview for a sortie.
    };

    uint8_t kind, mode, stage, vote;
} Ballot;

_Static_assert(sizeof(Ballot) == 12, "campaign ballot wire size");

#endif
