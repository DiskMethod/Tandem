/* Owner-thread observations and validation. This layer, never the network
   parser or an AI worker, sees the campaign's mutable actor catalog. */
static bool od_tag(const Campaign *campaign, unsigned i, uint64_t id, uint64_t *out,
                   uint32_t *life) {
    if (!id || (uint32_t)id == UINT32_MAX)
        return true;
    if (id == w_track(i)->ref.handle || !w_goal(campaign, id, out))
        return false;
    if (*out <= W_PARTNER)
        return !!*out;
    int other = w_find(*out);
    if (other < 0 || od_ordinal(campaign->mission, (unsigned)other) < 0
        || w_track(other)->seen != ws.sweep || w_track(other)->ref.handle != id)
        return false;
    *life = w_track(other)->life;
    return *life != 0;
}

static unsigned od_label(uint64_t role) {
    if (role <= 2)
        return (unsigned)role;
    int i = w_find(role);
    return i < 0 ? 3 : 4 + (unsigned)i;
}

static bool od_read_goals(const Campaign *campaign, unsigned i, ODDrive *drive, int *kinds) {
    TandemRead read = campaign->read;
    const WRef *actor_ref = &w_track(i)->ref;
    uintptr_t plan, system;
    if (!GET(actor_ref->command, 0x1a0, plan) || !valid(plan) || !GET(plan, 0x2328, system)
        || !valid(system))
        return false;
    int both = 0;
    bool handled = true;
    for (unsigned j = 0; j < 2; j++) {
        _Alignas(16) ODNativeGoal g = {0};
        uintptr_t v = ((ODTarget)(w_image + (j ? 0x713c30 : 0x713d10)))(actor_ref->command, &g, 0);
        if (v != (uintptr_t)&g)
            return false;
        ODGoal *to = drive->lane + j;
        both |= g.kind << (j * 8);
        if (g.kind == OD_CHARACTER && !g.attachment
            && od_tag(campaign, i, g.handle, &to->role, &to->life) && to->role) {
            memcpy(to->offset, g.offset, sizeof to->offset);
        } else if (g.kind != OD_EMPTY) {
            *to = (ODGoal){0};
            drive->aim.flags |= OD_COMMAND_UNKNOWN;
        }
        if (g.attachment)
            both |= (1 << (j + 16));
        ((ODRelease)(w_image + 0x6829c0))(&g);
    }
    *kinds = both;
    return handled;
}

static bool od_local(const Campaign *, uint64_t, uint32_t, ODLocal *);
#include "world/controller/motion/projection.h"
#include "world/controller/scheduling/timeline.h"
#include "world/controller/motion/forecast.h"

static enum DriveResult od_record(const Campaign *campaign, unsigned n, const WLive *live,
                                  ODDrive *drive) {
    unsigned i = (unsigned)od.map.first + n;
    const WTrack *track = w_track(i);
    const WRef *actor_ref = &track->ref;
    TandemRead read = campaign->read;
    if (!track->body || !track->life || track->terminal)
        return DRIVE_SOURCE_INACTIVE;
    ct_inspect(w_track(i), live);
    if (!ct_live(campaign, i, track->life))
        return DRIVE_SOURCE_NOT_CURRENT;
    _Alignas(16) ODNativePose local = {0};
    for (unsigned j = 0; j < 3; j++)
        local.pos[j] = NAN;
    ((ODExport)(w_image + OD_EXPORT))(&local, actor_ref->actor);
    if (local.carrier != -1)
        return DRIVE_SOURCE_CARRIED;
    if (local.area == UINT32_MAX)
        return DRIVE_SOURCE_NO_AREA;
    _Alignas(16) float xyz[4] = {0};
    if (!((ODResolve)(w_image + 0xb2f520))(xyz, local.pos, &local.area))
        return DRIVE_SOURCE_TRANSFORM_FAILED;
    od.raw[n] = (int)local.area;
    drive->aim.family = (uint8_t)actor_ref->ac;
    drive->key = w_slots[i];
    drive->life = track->life;
    drive->body = track->body;
    drive->pose.placement = live->spawn;
    for (unsigned j = 0; j < 3; j++) {
        if (!(fabsf(local.pos[j]) <= 200000.f && fabsf(local.rot[j]) < 6.284f
              && fabs((double)xyz[j] - live->pos[j]) < 120.
              && fabs((double)xyz[j] - campaign->center[j]) <= 200000.))
            return DRIVE_SOURCE_POSE_INVALID;
        drive->pose.point[j] = (int32_t)lround(((double)xyz[j] - campaign->center[j]) * 1000.);
        drive->pose.angle[j] =
            (int16_t)lround(remainder((double)local.rot[j], 6.283185307179586) * 10000.);
    }
    if (!od_read_goals(campaign, i, drive, od.kind + n))
        return DRIVE_SOURCE_GOALS_UNREADABLE;
    od_points(campaign, i, live, drive);
    of_emit(campaign, i, drive);
    const WOrders *orders = w_orders(campaign, w_track(i));
    if (!orders)
        return DRIVE_SOURCE_CHANGED;
    drive->body = track->body;
    memcpy(drive->arms, orders->arm, sizeof drive->arms);
    /* Stagger is a coordinated body/reaction transition on the full
       state path, never a standalone order. */
    if (orders->epoch && w_lock_pair(read, actor_ref, 0))
        drive->order = (ODOrder){orders->row, orders->parameter};
    unsigned cause = od_stride_read(actor_ref, drive);
    atomic_fetch_add(&od.slot[n].input_gap[cause], 1);
    if (!od_valid(drive, i))
        return DRIVE_SOURCE_INVALID;
    return w_keep(actor_ref, read) ? DRIVE_OK : DRIVE_SOURCE_CHANGED;
}

static bool od_local(const Campaign *campaign, uint64_t role, uint32_t life, ODLocal *out) {
    TandemRead read = campaign->read;
    if (!role)
        return true;
    if (role == W_PLAYER || role == W_PARTNER) {
        bool here = (role == W_PLAYER) == campaign->host;
        uintptr_t actor = here ? campaign->self->actor : campaign->guest->actor;
        WHead h;
        if ((here ? campaign->down : campaign->peer_down) || !GET(actor, 0, h)
            || h.table != w_image + AC6_PLAYER_TYPE || !h.id || (uint32_t)h.id == UINT32_MAX
            || (!here && h.id != campaign->guest->handle))
            return false;
        out->actor = actor;
        out->handle = h.id;
        return true;
    }
    int j = w_find(role);
    if (j < 0 || !life || od_ordinal(campaign->mission, (unsigned)j) < 0)
        return false;
    const WTrack *track = w_track(j);
    WLive live;
    if (track->seen != ws.sweep || track->bound_to != life || track->terminal || track->inert
        || !w_recent(campaign->now, track->authority, W_AUTH_MS)
        || !w_live(campaign, &track->ref, &live) || !w_playing(&live))
        return false;
    out->actor = track->ref.actor;
    out->handle = track->ref.handle;
    return true;
}
