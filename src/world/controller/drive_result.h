#ifndef TANDEM_CONTROLLER_DRIVE_RESULT_H
#define TANDEM_CONTROLLER_DRIVE_RESULT_H
#include "world/actors/model.h"

/* Local diagnostic values, shared by the host capture, guest publication,
   and motion ownership paths. Do not renumber an existing report value. */
enum DriveResult {
    DRIVE_OK = 0,

    /* Host: no eligible sample was captured. */
    DRIVE_SOURCE_INACTIVE = 11,
    DRIVE_SOURCE_CARRIED = 12,
    DRIVE_SOURCE_POSE_INVALID = 13,
    DRIVE_SOURCE_GOALS_UNREADABLE = 14,
    DRIVE_SOURCE_INVALID = 15,
    DRIVE_SOURCE_CHANGED = 16,
    DRIVE_SOURCE_TRANSFORM_FAILED = 17,
    DRIVE_SOURCE_NO_AREA = 18,
    DRIVE_SOURCE_NOT_CURRENT = 19,

    /* Guest: a command is not yet suitable for the local actor. */
    DRIVE_OUT_OF_SCOPE = 21,
    DRIVE_BODY_MISMATCH = 22,
    DRIVE_STALE_AUTHORITY = 23,
    DRIVE_KEY_UNREADABLE = 24,
    DRIVE_NO_AREA = 25,
    DRIVE_UNRESOLVED_TARGET = 28,
    DRIVE_COORDINATES_UNREADABLE = 29,
    DRIVE_FAR_FROM_ACTOR = 30,
    DRIVE_FAR_FROM_FRAME = 31,
    DRIVE_PUBLISHER_BUSY = 32,
    DRIVE_LOCAL_CARRIED = 33,
    DRIVE_TRANSFORM_FAILED = 34,
    DRIVE_TRANSFORM_MISMATCH = 35,
    DRIVE_REACQUIRING = 36,
    DRIVE_NEED_SECOND_SAMPLE = 37,

    /* Local seat check: distinguish a changed binding from a valid body
       temporarily controlled by another system. */
    DRIVE_PARTY_CHANGED = 101,
    DRIVE_SLOT_CHANGED = 102,
    DRIVE_SCRIPT_COMMAND = 103,
    DRIVE_SCRIPT_FLAGS = 104,
    DRIVE_BODY_ENDED = 105,
    DRIVE_REGION_CHANGED = 106,
    DRIVE_SUPPORTED = 107,
    DRIVE_SUSPENDED = 108,
    DRIVE_CONTROLLER_CHANGED = 109,
    DRIVE_PHYSICS_CHANGED = 110,
    DRIVE_ATTACHED = 111
};

enum { DRIVE_RECHECK_MS = 225 };

static inline WorldMotion drive_motion_owner(int result) {
    switch (result) {
        case DRIVE_SCRIPT_COMMAND:
        case DRIVE_SCRIPT_FLAGS:
            return MOVE_SCRIPT;
        case DRIVE_SOURCE_CARRIED:
        case DRIVE_LOCAL_CARRIED:
        case DRIVE_SUPPORTED:
            return MOVE_SUPPORT;
        case DRIVE_SUSPENDED:
            return MOVE_SUSPENDED;
        case DRIVE_ATTACHED:
            return MOVE_ATTACHMENT;
        default:
            return MOVE_UNKNOWN;
    }
}

/* Both the acquisition timer and the movement history must apply the
   same cooldown. A script or platform owning movement is not a bad seat. */
static inline bool drive_requires_recheck(int result) {
    switch (result) {
        case DRIVE_PARTY_CHANGED:
        case DRIVE_SLOT_CHANGED:
        case DRIVE_BODY_ENDED:
        case DRIVE_REGION_CHANGED:
        case DRIVE_CONTROLLER_CHANGED:
        case DRIVE_PHYSICS_CHANGED:
            return true;
        default:
            return false;
    }
}

#endif
