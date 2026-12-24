#ifndef TANDEM_GUEST_SEAT_H
#define TANDEM_GUEST_SEAT_H
/* Local observations of a reserved guest seat. Never serialized. */
#include "game/state.h"
#include "content/overhauls/common/layout.h"

enum {
    GUEST_STEP_TABLE = 0x4e1a088,
    GUEST_STEP_UPDATE = 0x127d390,
    GUEST_STEP_FINISH = 0x127d380,
    GUEST_FINISH_LABEL = 0x3a5df90,
    GUEST_TABLE_BYTES = 0x20,
    GUEST_LABEL = 0x3a5df58,
    GUEST_PROFILE = 0x374ec60,
    GUEST_STRIDE = 0x16a0,
    GUEST_ASSEMBLY = TD_SEED_AC
};

typedef struct {
    uintptr_t world, maps, record, manager, actor, physics, flow, roster, session;
    uintptr_t map, step, helper, owner, primary, base, flags, index, slot;
    uintptr_t assembly, settings, local_handle, primary_id;
    uintptr_t director, remo, repository, mission_data, assembly_file, map_service;
    uint8_t pool_state[16];
} GuestSeat;

/* Values are part of the local diagnostic format. A lookup that failed
   validation must never authorize creation, even on the next update. */
enum SeatCheck {
    SEAT_READY = 3,
    SEAT_CHANGED = 6,
    SEAT_ROUTE = 8,
    SEAT_SESSION = 9,
    SEAT_POOL = 10,
    SEAT_TEMPLATE = 11
};

/* Local pin evidence only, not a frame check or an authorization to create. */
const char *guest_seat_reason(uintptr_t image, TandemRead read, const TandemIdentity *self);
enum SeatCheck guest_find_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                               uintptr_t step, GuestSeat *pin);
bool guest_recheck_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                        const GuestSeat *proof, uint32_t expected_number);
/* Read-only continuity of the same numbered, reserved profile after the
   previous map has drained. Never a shortcut for reclaiming a live body. */
enum SeatCheck guest_carried_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                                  uintptr_t step, const GuestSeat *profile, GuestSeat *pin);
/* Passive movie identity; does NOT authorize a game transaction. */
bool guest_movie_active(uintptr_t image, TandemRead read, const GuestSeat *seat);
bool guest_pair_valid(uintptr_t image, TandemRead read, const TandemIdentity *self,
                      const GuestSeat *proof);
#endif
