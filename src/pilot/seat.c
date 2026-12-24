/* Real guest construction inside the game-owned world update. No debug
   command, input automation, teleport to a mission, save swap or profile
   import. The peer can never choose an address, pool slot or actor. */
#include "pilot/seat.h"
#include "game/guest_abi.h"
#include "assembly/assembly.h"
#include "pilot/pilot.h"
#include "pilot/movement/replica.h"
#include "runtime/local_data.h"
#include "campaign/campaign.h"
#include "game/landing.h"
#include "content/mechanics.h"
#include <math.h>
#include <string.h>

static struct {
    GuestSeat pin, carry;
    CandidateIdentity guest;
    uint64_t placed, room, seen, attempt, ready, retire_check;
    uint64_t epoch;
    bool creating, depart;
    ReplicaFall fall;
    uint64_t fall_at;
    int fall_state;
    const char *status;
    unsigned reason;
} duo;

static bool copy_switch(uintptr_t part, uint8_t expected, uint8_t value) {
    return campaign_local_data(part, 0x20)
           && __atomic_compare_exchange_n((uint8_t *)(part + 0x16), &expected, value, false,
                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static void fall_policy(const Campaign *campaign, bool acquire) {
    if (acquire) {
        if (duo.fall.part || campaign->now < duo.fall_at || !duo.placed
            || campaign->room != duo.room || !player_linked()
            || story_activity(campaign->mission) != STORY_CAMPAIGN)
            return;
        duo.fall_at = campaign->now + 800;
    } else if (!duo.fall.part)
        return;
    int state = replica_fall(campaign, &duo.pin, &duo.guest, &duo.fall, acquire, copy_switch);
    if (state != duo.fall_state && campaign->report)
        campaign->report("seat.fall", campaign->mission, state, campaign->epoch);
    duo.fall_state = state;
}

const char *seat_status(void) {
    return duo.status ? duo.status : "Waiting for sortie";
}

uint64_t seat_age(const Campaign *campaign) {
    return duo.placed && campaign->now >= duo.placed ? campaign->now - duo.placed : 0;
}

bool seat_ready(const Campaign *campaign) {
    return campaign->guest && campaign->pin && campaign->room == duo.room && duo.placed;
}

static bool match(TandemRead read, uintptr_t base, unsigned offset, uintptr_t expected) {
    uintptr_t v;
    return GET(base, offset, v) && v == expected;
}

static bool inactive(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t session, lo, hi;
    uint32_t active, phase;
    return campaign->state->gate == GATE_INACTIVE && GET(campaign->image, AC6_SESSION_RVA, session)
           && GET(session, 8, active) && !active && GET(session, 0x10, phase) && !phase
           && GET(session, 0x68, lo) && GET(session, 0x70, hi) && lo == hi;
}

static bool owned(const Campaign *campaign, const GuestSeat *seat, uint32_t number) {
    TandemRead read = campaign->read;
    uint8_t in_use, primary;
    uint32_t identity;
    return seat->index < 16 && seat->slot == seat->base + seat->index * GUEST_STRIDE
           && seat->primary != seat->slot
           && match(read, campaign->image, AC6_PROFILES_RVA, seat->owner)
           && match(read, seat->owner, 8, seat->primary) && match(read, seat->owner, 16, seat->base)
           && match(read, seat->owner, 24, seat->flags) && GET(seat->flags, seat->index, in_use)
           && in_use == 1 && match(read, seat->slot, 0, campaign->image + GUEST_PROFILE)
           && GET(seat->slot, 8, identity) && identity == number
           && match(read, seat->slot, 0xdf0, seat->slot)
           && match(read, seat->slot, 0x1518, UINT64_MAX)
           && match(read, seat->slot, 0x1520, UINT64_MAX) && GET(seat->slot, 0x1418, primary)
           && !primary && match(read, seat->manager, 0xa5a0, seat->actor)
           && match(read, seat->actor, 8, seat->local_handle)
           && match(read, seat->actor, 0x4700, seat->primary)
           && match(read, campaign->image, AC6_CHARS_RVA, seat->manager)
           && match(read, campaign->image, AC6_WORLD_RVA, seat->world)
           && match(read, seat->map, 0x138, seat->step)
           && match(read, campaign->image, AC6_FLOW_RVA, seat->flow) && inactive(campaign);
}

static bool single(const TandemState *state) {
    return state->positioned && state->mission > 0 && state->replay >= 0
           && state->gate == GATE_INACTIVE && state->world.slots == SLOTS_SOLO
           && state->world.roster == ROWS_SOLO && !state->world.body
           && state->secondary == SECONDARY_NONE && state->step.route == ROUTE_PUBLISHED
           && state->step.phase == PHASE_UPDATE && state->step.profile == PROFILE_SHARED
           && state->step.capacity == CAPACITY_ROOM && state->step.receipt == RECEIPT_EMPTY;
}

static bool before(const Campaign *campaign, const GuestSeat *seat, uint32_t number) {
    return owned(campaign, seat, number)
           && guest_recheck_seat(campaign->image, campaign->read, campaign->self, seat, number);
}

static bool identified(const Campaign *campaign, const GuestSeat *seat,
                       const CandidateIdentity *guest) {
    TandemRead read = campaign->read;
    uint32_t role;
    uint8_t retiring;
    return seat->actor == campaign->self->actor && seat->manager == campaign->self->manager
           && seat->world == campaign->self->world && seat->physics == campaign->self->physics
           && guest->actor && guest->actor != seat->actor && guest->physics
           && guest->physics != seat->physics && guest->data == seat->slot && guest->data_id == 1
           && guest->handle != seat->local_handle && (uint32_t)guest->handle != UINT32_MAX
           && guest->controller.shape == CONTROL_NUMBERED && guest->binding.kind == BIND_NUMBERED
           && guest->roster == seat->roster
           && match(read, guest->actor, 0, campaign->image + AC6_PLAYER_TYPE)
           && match(read, guest->actor, 8, guest->handle)
           && match(read, guest->actor, 0x4700, guest->data) && GET(guest->actor, 0x90, role)
           && role == 1 && GET(guest->actor, 0x365, retiring) && !(retiring & 0x40)
           && owned(campaign, seat, 1);
}

static void result(const Campaign *campaign, const char *label, unsigned reason) {
    if (reason != duo.reason || duo.epoch != campaign->epoch) {
        campaign->report("seat.state", reason, campaign->mission, campaign->epoch);
        duo.reason = reason;
    }
    duo.status = label;
    duo.epoch = campaign->epoch;
}

static void clear(const Campaign *campaign) {
    if (duo.placed)
        player_forget();
    if (duo.pin.slot)
        duo.carry = duo.pin;
    duo.placed = duo.room = duo.seen = duo.ready = duo.retire_check = 0;
    duo.pin = (GuestSeat){0};
    duo.guest = (CandidateIdentity){0};
    duo.creating = duo.depart = false;
    duo.fall = (ReplicaFall){0};
    duo.fall_at = duo.fall_state = 0;
    result(campaign, "Preparing the next sortie", 0);
}

static void retire(const Campaign *campaign) {
    const GuestSeat *seat = &duo.pin;
    const CandidateIdentity *guest = &duo.guest;
    TandemRead read = campaign->read;
    uint64_t code;
    if (duo.depart || campaign->now < duo.retire_check || !identified(campaign, seat, guest)
        || !guest_pair_valid(campaign->image, read, campaign->self, seat)
        || !GET(campaign->image, 0x1151150, code) || code != 0x5755531024548948ULL
        || !GET(campaign->image, 0x981d50, code) || code != 0x000219840fd28548ULL)
        return;
    unsigned hits = 0;
    for (unsigned j = 0; j < 9; j++) {
        uint64_t h;
        uint32_t tag;
        if (!GET(seat->roster, 0x20 + 32 * j, h))
            return;
        if (h == guest->handle) {
            if (!GET(seat->roster, 0x28 + 32 * j, tag) || tag != 1)
                return;
            hits++;
        }
    }
    uintptr_t ref;
    if (hits != 1 || !GET(guest->actor, 0x10, ref) || !match(read, ref, 0, guest->actor))
        return;
    fall_policy(campaign, false);
    duo.retire_check = campaign->now + 800;
    uint8_t removed = ((uint8_t (*)(uintptr_t, uint64_t))(campaign->image + 0x1151150))(
        seat->roster, guest->handle);
    if (!removed) {
        result(campaign, "Waiting to release wingmate", 80);
        return;
    }
    duo.depart = true;
    player_forget();
    if (!match(read, ref, 0, guest->actor) || !match(read, guest->actor, 8, guest->handle)
        || !match(read, seat->manager, 0xa5a0, seat->actor) || !owned(campaign, seat, 1)) {
        result(campaign, "Waiting for map cleanup", 81);
        return;
    }
    for (unsigned j = 0; j < 9; j++) {
        uint64_t h;
        if (!GET(seat->roster, 0x20 + 32 * j, h) || h == guest->handle)
            return;
    }
    ((void (*)(uintptr_t, uintptr_t))(campaign->image + 0x981d50))(seat->manager, guest->actor);
    result(campaign, "Wingmate left", 82);
}

static bool fresh_or_carried(const Campaign *campaign, uintptr_t step, GuestSeat *seat,
                             bool *carry) {
    enum SeatCheck check = SEAT_POOL;
    if (duo.carry.slot) {
        check = guest_carried_seat(campaign->image, campaign->read, campaign->self, step,
                                   &duo.carry, seat);
        if (check == SEAT_READY) {
            *carry = true;
            return true;
        }
    }
    *seat = (GuestSeat){0};
    *carry = false;
    check = guest_find_seat(campaign->image, campaign->read, campaign->self, step, seat);
    if (check != SEAT_READY) {
        result(campaign, guest_seat_reason(campaign->image, campaign->read, campaign->self),
               100 + check);
        return false;
    }
    return true;
}

/* The primary's pose need not be frozen. Both games independently start
   from their local world. Only the numbered guest pointer is positioned.
   Where engines start on the same point, preserve the native spawn offset
   until normal motion separates the two pilots. */
static void destination(const Campaign *campaign, const TandemState *state, float out[4]) {
    const int32_t *p = campaign->peer_xyz;
    double dx = p[0] - (double)state->xyz1000[0], dz = p[2] - (double)state->xyz1000[2];
    if (hypot(dx, dz) < 11000 && fabs(p[1] - (double)state->xyz1000[1]) < 12500) {
        const int32_t *pad =
            td_measured_pad(campaign->mission) ? landing_partner(state->xyz1000) : NULL;
        if (pad)
            p = pad;
        else {
            float q[4];
            TandemRead read = campaign->read;
            double y = 0, w = 1;
            if (GET(campaign->self->physics, 0x50, q) && fabs(q[1]) <= 1.001
                && fabs(q[3]) <= 1.001) {
                y = q[1];
                w = q[3];
            }
            out[0] = (float)(state->xyz1000[0] * .001 + (2 * y * y - 1) * 18);
            out[1] = state->xyz1000[1] * .001f + 1.8f;
            out[2] = (float)(state->xyz1000[2] * .001 + 2 * y * w * 18);
            out[3] = 1;
            return;
        }
    }
    for (unsigned j = 0; j < 3; j++)
        out[j] = p[j] * .001f;
    out[3] = 1;
}

static bool construct(Campaign *campaign, uintptr_t step) {
    GuestABI api;
    GuestSeat seat = {0};
    bool carry = false;
    if (!guest_bind(campaign->image, campaign->read, &api)
        || !fresh_or_carried(campaign, step, &seat, &carry))
        return false;
    AssemblyRow row = {0};
    /* A stock, known-valid seed initializes the empty pool's character
       structure. The verified remote assembly replaces it BEFORE publication. */
    api.lookup(&row, GUEST_ASSEMBLY);
    if (row.id != GUEST_ASSEMBLY || row.row != seat.assembly
        || api.record((uint32_t)seat.index) != seat.slot) {
        result(campaign, "Waiting for AC data", 11);
        return false;
    }
    duo.attempt = campaign->now;
    if (!carry) {
        if (api.first_free() != (int32_t)seat.index || !api.reserve(&seat))
            return false;
        if (!before(campaign, &seat, UINT32_MAX))
            return false;
        api.equip(seat.owner, seat.slot, &row, 0);
        if (!before(campaign, &seat, UINT32_MAX))
            return false;
        api.adjust(seat.owner, seat.slot, &row);
    }
    uint32_t current = carry ? 1 : UINT32_MAX;
    if (!before(campaign, &seat, current))
        return false;
    if (!assembly_equip(campaign, &seat)) {
        if (!carry && before(campaign, &seat, UINT32_MAX))
            api.release((uint32_t)seat.index);
        result(campaign, "Validating wingmate assembly", 12);
        return false;
    }
    if (!before(campaign, &seat, current) || (!carry && !api.number_one(&seat))
        || !before(campaign, &seat, 1))
        return false;
    duo.carry = seat;
    _Alignas(16) PlayerArgs args = {0};
    const uint64_t local = 0;
    if (api.describe(&args, seat.slot, &local) != &args || args.kind != 2 || args.number != 1
        || args.key || args.profile != seat.slot || args.settings != seat.settings + 0x580)
        return false;
    _Alignas(16) LocalInfo meta = {0};
    meta.flags = 0x10002;
    meta.type = campaign->image + 0x423ad48;
    meta.text = (uintptr_t)meta.inline_text;
    TandemContinuity live = {0};
    TandemState state;
    observe(campaign->image, campaign->read, campaign->now, &live, &state);
    if (!single(&state) || live.last.actor != seat.actor || !before(campaign, &seat, 1))
        return false;
    const uint32_t role = 1;
    uintptr_t actor = api.place(step, &args, &meta, &role, 1);
    if (!actor) {
        result(campaign, "Waiting for AC6 to open the player slot", 13);
        return false;
    }
    duo.pin = seat;
    duo.room = campaign->room;
    duo.placed = campaign->now;
    duo.creating = true;
    duo.guest.actor = actor;
    observe(campaign->image, campaign->read, campaign->now, &live, &state);
    if (state.secondary != SECONDARY_CANDIDATE || live.candidate.actor != actor
        || !identified(campaign, &seat, &live.candidate)) {
        result(campaign, "AC registered; waiting for its controller", 15);
        return false;
    }
    duo.guest = live.candidate;
    _Alignas(16) float desired[4];
    destination(campaign, &state, desired);
    api.position_guest(actor, desired);
    duo.creating = false;
    duo.seen = campaign->now;
    campaign->report("seat.created", campaign->mission, carry, campaign->epoch);
    result(campaign, "Wingmate deploying", 17);
    return true;
}

bool seat_update(Campaign *campaign, uintptr_t step, const TandemContinuity *history, bool spawn,
                 bool leave) {
    campaign->pin = NULL;
    campaign->guest = NULL;
    if (!campaign->engine || !campaign->world || !step || !inactive(campaign))
        return false;
    const TandemState *state = campaign->state;
    if (duo.placed && single(state)
        && (duo.depart || duo.pin.step != step || duo.pin.actor != campaign->self->actor
            || (duo.seen && campaign->now - duo.seen > 450)
            || (duo.creating && seat_age(campaign) > 3000)))
        clear(campaign);
    if (duo.placed) {
        const CandidateIdentity *guest = &history->candidate;
        if (state->secondary != SECONDARY_CANDIDATE || state->world.slots != SLOTS_PAIR
            || guest->actor != duo.guest.actor
            || (!duo.creating && guest->handle != duo.guest.handle) || step != duo.pin.step
            || !identified(campaign, &duo.pin, guest)) {
            result(campaign, "Waiting for the mission controller", 18);
            return false;
        }
        duo.guest = *guest;
        duo.creating = false;
        duo.seen = campaign->now;
        if (leave || (campaign->room && campaign->room != duo.room) || assembly_reseat(campaign)) {
            retire(campaign);
            return false;
        }
        if (duo.depart
            || !guest_pair_valid(campaign->image, campaign->read, campaign->self, &duo.pin))
            return false;
        campaign->pin = &duo.pin;
        campaign->guest = &duo.guest;
        if (spawn && player_stranded(campaign)) {
            retire(campaign);
            campaign->pin = NULL;
            campaign->guest = NULL;
            if (duo.depart) {
                campaign->report("seat.recover", campaign->mission, campaign->epoch, 0);
                campaign->notice("Restoring wingmate position.", 2400);
                result(campaign, "Restoring wingmate position", 83);
            }
            return false;
        }
        if (spawn)
            fall_policy(campaign, true);
        result(campaign, "Wingmate active", 20);
        return true;
    }
    if (!spawn || !single(state)) {
        duo.ready = 0;
        if (!state->positioned)
            result(campaign, "Waiting for sortie", 21);
        else if (spawn)
            result(campaign, "Waiting for a free campaign slot", 22);
        return false;
    }
    if (!duo.ready) {
        duo.ready = campaign->now;
        return false;
    }
    if (campaign->now - duo.ready < 32 || (duo.attempt && campaign->now - duo.attempt < 800))
        return false;
    construct(campaign, step);
    return false;
}
