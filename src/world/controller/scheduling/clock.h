#ifndef TANDEM_STATION_CLOCK_H
#define TANDEM_STATION_CLOCK_H
/* Local diagnostics. Separate ordinal, graph entry, clip, playback and
   aim endpoint. A progressing clock still isn't a pixel or a hitbox. */
#include "game/pose.h"
#include "world/controller/motion/anchor.h"
extern bool od_pose_sample(uintptr_t, TandemRead, uintptr_t, PoseSample *);

static void og_clock(const Campaign *campaign, unsigned i, const WTrack *track) {
    if (!campaign->report)
        return;
    TandemRead read = campaign->read;
    const WRef *actor_ref = &track->ref;
    PoseSample s;
    if (od_pose_sample(campaign->image, read, actor_ref->actor, &s)) {
        campaign->report("og.clip", i, s.clip,
                         s.timed && s.playback < 1000000.f ? llround(s.playback * 1000.) : -1);
        campaign->report("og.layers", i, s.active, s.fingerprint);
    } else
        campaign->report("og.clip", i, -1, -1);
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        WRow b;
        uint32_t count;
        int32_t pending;
        uint8_t pulse;
        float value;
        if (w_row(read, actor_ref->act + 0x2700 + 0x1340 * j, false, j, &b, &count, &value,
                  &pending, &pulse))
            campaign->report("og.part", i, b.stamp, (int64_t)j * 4294967296 + count);
    }
}

static void og_vector(const Campaign *campaign, const char *name, uintptr_t base, unsigned ofs) {
    TandemRead read = campaign->read;
    float xyz[3];
    if (!GET(base, ofs, xyz))
        return;
    int32_t pose[3];
    for (unsigned j = 0; j < 3; j++) {
        double value = (double)xyz[j] - campaign->center[j];
        if (!(fabs(value) < 200000.))
            return;
        pose[j] = (int32_t)lround(value * 1000.);
    }
    campaign->report(name, pose[0], pose[1], pose[2]);
}

static void og_sight(const Campaign *campaign, unsigned i, const WRef *actor_ref) {
    if (!campaign->report || !campaign->self || !campaign->guest)
        return;
    TandemRead read = campaign->read;
    uintptr_t actor = campaign->self->actor, m, shoot, logic;
    uint64_t lock, held;
    if (!GET(actor, 0x320, m) || !GET(m, 0x130, shoot)
        || !w_owned(campaign->image, read, shoot, W_SHOOT, actor) || !GET(shoot, 0xc80, lock)
        || !GET(actor, 0x2f0, held) || !GET(m, 8, logic)
        || !w_owned(campaign->image, read, logic, W_LOGIC, actor))
        return;
    uint8_t visible = 0;
    uint32_t bits = 0;
    GET(actor, 0x1f0, visible);
    GET(logic, 0x10, bits);
    campaign->report("og.see", i,
                     ((lock == actor_ref->handle) ? 1 : 0) | ((held == actor_ref->handle) ? 2 : 0),
                     (visible ? 1 : 0) | ((bits & 0x40) ? 2 : 0));
    og_vector(campaign, "og.root", actor_ref->body, 0x60);
    oa_marker_report(campaign, i, actor_ref, 0);
    og_vector(campaign, "og.cast", actor, 0x1c0);
    if (visible)
        og_vector(campaign, "og.look", actor, 0x1e0);
    if (bits & 0x40)
        og_vector(campaign, "og.predict", logic, 0x430);
}
#endif
