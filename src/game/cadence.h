#ifndef TANDEM_CADENCE_H
#define TANDEM_CADENCE_H
#include "game/seat_binding.h"

typedef struct {
    uint32_t observed, requested, confirmed, unavailable, slow;
    int32_t period, ceiling, priority;
    uint8_t fixed, loaded, control;
} ActorCadence;

#include "game/reader.h"

/* Request a transient scheduling priority for the verified actor only. Zero means every tick. Do
 * not change global frame rate, persistent limits or map streaming. */
typedef void (*CadenceRequest)(uintptr_t, int32_t);

static inline bool cadence_tick(uintptr_t image, TandemRead read, const GuestSeat *pin,
                                const CandidateIdentity *guest, ActorCadence *state,
                                CadenceRequest request) {
    uintptr_t row, owner, rows, pilot, actor = guest->actor;
    uint64_t key;
    uint8_t flags, current, code, local;
    int32_t values[3], answer;
    if (!actor || actor == pin->actor || !guest->data || guest->data != pin->slot
        || guest->data_id != 1 || !guest->controller.control
        || guest->controller.control != guest->controller.effective
        || guest->controller.control == guest->controller.local_effective
        || !GET(image, AC6_CHARS_RVA, owner) || owner != pin->manager || !GET(owner, 0xa5a0, pilot)
        || pilot != pin->actor || !GET(owner, 0x6550, rows) || rows != guest->rows
        || !GET(actor, 0, owner) || owner != image + AC6_PLAYER_TYPE || !GET(actor, 0x10, row)
        || row != rows + 16 * (guest->handle & 0xfffff) || !(guest->handle & 0xfffff)
        || (guest->handle & 0xfffff) >= 9 || !GET(row, 0, owner) || owner != actor
        || !GET(actor, 8, key) || key != guest->handle || !GET(actor, 0x4700, owner)
        || owner != pin->slot || !GET(actor, 0x3b2, local) || local != 1 || !GET(row, 8, current)
        || !GET(row, 10, code) || !GET(actor, 0x364, flags) || !GET(actor, 0x188, values))
        return false;
    state->observed++;
    state->fixed = flags & 1;
    state->loaded = current;
    state->control = code;
    state->period = values[0];
    state->ceiling = values[1];
    state->priority = values[2];
    if (values[0] > 1)
        state->slow++;
    if (current != 4 || (flags & 1) || (code & 3) || values[0] < 0 || values[0] > 120
        || values[1] < -2 || values[1] == -1 || values[1] > 120 || values[2] < -2 || values[2] == -1
        || values[2] > 120)
        return false;
    if (!values[2])
        return true;
    if (!request || !GET(row, 0, owner) || owner != actor || !GET(actor, 8, key)
        || key != guest->handle)
        return false;
    state->requested++;
    request(actor, 0);
    if (!GET(actor, 0x190, answer) || answer || !GET(row, 0, owner) || owner != actor
        || !GET(actor, 8, key) || key != guest->handle)
        return false;
    state->confirmed++;
    return true;
}
#endif
