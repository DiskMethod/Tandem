#ifndef TANDEM_STATION_TEMPO_SCOPE_H
#define TANDEM_STATION_TEMPO_SCOPE_H

/* Animation and controller updates derive their clocks independently. Limit the temporary
 * multiplier to the verified replica's active animation update. */
enum { OF_TIMER = 0x42344c0 };

typedef struct {
    uintptr_t type;
    float dt;
    uint32_t pad;
} OFTime;

static bool of_frame(TandemRead read, const WRef *actor_ref, unsigned *micros) {
    OFTime primary, previous;
    float scale, rate, base;
    if (!GET(actor_ref->act, 0x3a040, primary) || primary.type != w_image + OF_TIMER
        || !GET(actor_ref->act, 0x3a058, previous) || previous.type != primary.type
        || !GET(actor_ref->act, 0x3a050, scale) || scale != 1.f
        || !GET(actor_ref->act, 0x3a068, rate) || !(fabsf(rate - 1.f) < .005f)
        || !GET(actor_ref->actor, 0x180, base) || !(base >= .004f && base <= .04f)
        || !(fabsf(previous.dt - primary.dt) < .0005f && fabsf(primary.dt - base) < .002f))
        return false;
    *micros = (unsigned)lroundf(base * 1000000.f);
    return true;
}

static float of_open(ODDock *dock, const ODLease *lease, uintptr_t args, uintptr_t context,
                     int32_t row) {
    OFMeter *m = &dock->rate;
    const OFRequest *v = &lease->trim;
    if (!v->usec || !v->tick || !oj_allowed(&m->disabled, lease->tenure) || !lease->serial)
        return 0.f;
    uint64_t prior = atomic_load(&m->consumed);
    if (prior >= v->tick || !atomic_compare_exchange_strong(&m->consumed, &prior, v->tick))
        return 0.f;
    TandemRead read = od.read;
    unsigned frame;
    int32_t selected;
    OFTime tick;
    if ((uint32_t)row != v->row || !of_frame(read, &lease->ref, &frame) || v->usec > 6000
        || v->usec > frame * 15u / 100u || v->expected < 4000 || v->expected > 40000
        || v->expected > frame + 1500 || frame > v->expected + 1500 || !GET(args, 0, tick)
        || tick.type != w_image + OF_TIMER || !(fabsf(tick.dt - frame / 1000000.f) < .0001f)
        || !GET(context, 0x158, selected) || selected != v->clip || od_number(dock) != lease->serial
        || atomic_load(&dock->engaged) != lease->serial || w_clock() >= lease->expires) {
        atomic_fetch_add(&m->rejected, 1);
        return 0.f;
    }
    float rate = 1.f + (float)v->usec / frame;
    if (!(rate > 1.f && rate <= 1.15f) || !w_multiplier(lease->ref.act + 0x3a050, 1.f, rate)) {
        atomic_fetch_add(&m->rejected, 1);
        return 0.f;
    }
    atomic_fetch_add(&m->applied, 1);
    atomic_fetch_add(&m->added, v->usec);
    return rate;
}

static void of_close(ODDock *dock, uintptr_t actor, uintptr_t act, uint64_t handle, float scale,
                     uint64_t tenure) {
    if (!scale)
        return;
    if (og_check(od.read, actor, act, handle) && w_multiplier(act + 0x3a050, scale, 1.f)) {
        atomic_fetch_add(&dock->rate.restored, 1);
        return;
    }
    /* Never overwrite a replacement actor or another native writer. */
    oj_stop(&dock->rate.disabled, tenure);
    atomic_fetch_add(&dock->rate.unsafe, 1);
}
#endif
