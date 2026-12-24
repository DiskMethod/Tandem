#ifndef TANDEM_PLAYER_REPLICA_H
#define TANDEM_PLAYER_REPLICA_H
/* A recoverable fall for the local pilot can look lethal on the remote copy. The owning pilot's
 * actual AP and downed state determine the result. */
#include "runtime/context.h"

typedef struct {
    uintptr_t actor, part;
    uint64_t handle;
} ReplicaFall;

typedef bool (*ReplicaSwitch)(uintptr_t part, uint8_t expected, uint8_t value);

static const struct {
    uint32_t rva;
    uint64_t value;
} fall_sites[] = {{0x88de9c, 0x4802f899ad058d48ULL},  {0x88dead, 0x43c600001443c766ULL},
                  {0x88e104, 0x8948e77500167f80ULL},  {0x88e1b1, 0x147f80ffeb2e4ae8ULL},
                  {0x88e2cf, 0x0f1247386875c084ULL},  {0x88e33b, 0x00f2850f00127f80ULL},
                  {0x88e37e, 0xcf8b48fff9b43de8ULL},  {0x88e423, 0x1547c6ffeab298e8ULL},
                  {0x741000, 0x8d158b4818ec8348ULL},  {0x7396c0, 0x81f620ec83485340ULL},
                  {0x82aba0, 0x00000000027881c7ULL},  {0x8c380f, 0x017b840f16683840ULL},
                  {0x112747d, 0x30c48348011641c6ULL}, {0x11286bb, 0xe8cb8b48001641c6ULL},
                  {0x747f61, 0x33000003208b8b48ULL},  {0x8c35fc, 0x8b4801b208478b48ULL}};

static bool replica_check(TandemRead read, uintptr_t at, unsigned offset, uintptr_t expected) {
    uintptr_t found;
    return GET(at, offset, found) && found == expected;
}

/* Caller has just verified the unique roster slot, AC6's inactive
   session and numbered actor. Re-establish the entire component chain
   independently on entry and on release. No cached dereference. */
static int replica_fall(const Campaign *campaign, const GuestSeat *seat,
                        const CandidateIdentity *guest, ReplicaFall *owned, bool acquire,
                        ReplicaSwitch change) {
    if (!campaign || !campaign->engine || !campaign->world || !campaign->state || !campaign->self
        || !seat || !guest || campaign->state->gate != GATE_INACTIVE || !seat->actor
        || seat->actor != campaign->self->actor || seat->world != campaign->self->world
        || seat->manager != campaign->self->manager || !guest->actor || guest->actor == seat->actor
        || !guest->handle || (uint32_t)guest->handle == UINT32_MAX
        || guest->handle == seat->local_handle || guest->controller.shape != CONTROL_NUMBERED
        || guest->binding.kind != BIND_NUMBERED || !seat->slot || seat->slot == seat->primary
        || guest->data != seat->slot || guest->data_id != 1 || guest->roster != seat->roster
        || !guest->controller.control
        || guest->controller.control == guest->controller.local_effective
        || (acquire
            && (!campaign->room || !campaign->linked || !campaign->synced || !campaign->epoch
                || !campaign->peer_epoch || campaign->duel || campaign->mission <= 0
                || campaign->peer_mission != campaign->mission || campaign->mission == 9100
                || campaign->mission == AC6_GARAGE_MISSION || owned->part))
        || (!acquire
            && (!owned->part || guest->actor != owned->actor || guest->handle != owned->handle)))
        return -1;
    TandemRead read = campaign->read;
    for (unsigned i = 0; i < sizeof(fall_sites) / sizeof(*fall_sites); i++)
        if (!replica_check(read, campaign->image, fall_sites[i].rva, fall_sites[i].value))
            return -2;
    uintptr_t modules, part, home, local, data;
    uint32_t role, active, phase;
    int32_t ap;
    uint8_t status[5], state;
    if (!replica_check(read, campaign->image, AC6_SESSION_RVA, seat->session)
        || !GET(seat->session, 8, active) || active || !GET(seat->session, 16, phase) || phase
        || !replica_check(read, campaign->image, AC6_WORLD_RVA, seat->world)
        || !replica_check(read, campaign->image, AC6_CHARS_RVA, seat->manager)
        || !replica_check(read, seat->manager, 0xa5a0, seat->actor)
        || !replica_check(read, seat->actor, 8, seat->local_handle)
        || !replica_check(read, guest->actor, 0, campaign->image + AC6_PLAYER_TYPE)
        || !replica_check(read, guest->actor, 8, guest->handle) || !GET(guest->actor, 0x90, role)
        || role != 1 || !replica_check(read, guest->actor, 0x4700, seat->slot)
        || !replica_check(read, guest->actor, 0x4710, guest->controller.control)
        || !replica_check(read, guest->controller.control, 0,
                          campaign->image + AC6_NETWORK_CONTROLLER)
        || !replica_check(read, guest->controller.control, 0x170, guest->actor)
        || !GET(seat->actor, 0x320, home) || !GET(home, 0x70, local) || !local
        || !GET(guest->actor, 0x320, modules) || home == modules || !GET(modules, 0x70, part)
        || !part || part == local || part % 8
        || !replica_check(read, part, 0, campaign->image + 0x3817850)
        || !replica_check(read, part, 8, guest->actor) || !GET(modules, 0, data)
        || !replica_check(read, data, 8, guest->actor) || !GET(data, 0x278, ap)
        || !GET(guest->actor, 0x366, state) || !GET(part, 0x12, status))
        return -3;
    if (acquire) {
        if (ap <= 0 || (state & 1) || status[0] || status[1] || status[2] || status[3])
            return -4;
        if (status[4])
            return status[4] == 1 ? 2 : -4;
    } else if (part != owned->part || status[4] != 1)
        return -5;
    if (!replica_check(read, seat->manager, 0xa5a0, seat->actor)
        || !replica_check(read, guest->actor, 8, guest->handle)
        || !replica_check(read, guest->actor, 0x320, modules)
        || !replica_check(read, modules, 0x70, part) || !replica_check(read, part, 8, guest->actor)
        || !change(part, !acquire, acquire))
        return -6;
    *owned = acquire ? (ReplicaFall){guest->actor, part, guest->handle} : (ReplicaFall){0};
    return acquire ? 1 : 0;
}
#endif
