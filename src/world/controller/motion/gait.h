#ifndef TANDEM_STATION_GAIT_H
#define TANDEM_STATION_GAIT_H

/* Reconcile at most once after the remote actor's native physics step. Do not discard a correction
 * the controller has already retained. */
static bool od_gait_ready(TandemRead read, const WRef *actor_ref, uintptr_t cmd) {
    uintptr_t now, logic;
    uint64_t mask;
    return w_keep(actor_ref, read) && GET(actor_ref->control, 0x58, now) && now == cmd
           && GET(actor_ref->modules, 8, logic) && actor_ref->logic == logic
           && w_owned(w_image, read, logic, W_LOGIC, actor_ref->actor) && GET(logic, 0x148, mask)
           && !(mask & (1ULL << 53));
}

static unsigned od_stride_read(const WRef *actor_ref, ODDrive *drive) {
    float value[3][4];
    TandemRead read = od.read;
    if (!od_gait_ready(read, actor_ref, actor_ref->command))
        return 1;
    if (!GET(actor_ref->command, 0x10, value[0]) || !GET(actor_ref->command, 0xd0, value[1])
        || !GET(actor_ref->command, 0xe0, value[2]))
        return 2;
    if (!od_pack_stride(&drive->stride, value))
        return 3;
    return 0;
}

static inline int od_stride_pick(const float v[4], const float aim[4]) {
    double delta = 0, source = 0, other = 0, dot = 0;
    for (unsigned j = 0; j < 3; j++) {
        double x = v[j], y = aim[j];
        source += x * x;
        other += y * y;
        dot += x * y;
        delta += (x - y) * (x - y);
    }
    if (!isfinite(delta))
        return 0;
    if (other < .0025 && source > .04)
        return 2;
    if (dot < 0. && source > .04 && other > .04)
        return 3;
    return delta > .04 ? 1 : 0;
}

static void od_stride_set(ODDock *dock, const ODLease *lease) {
    if (lease->stride.lanes != 7 || !lease->serial || lease->serial != atomic_load(&dock->taken)
        || lease->serial != od_number(dock) || w_clock() >= lease->expires || lease->hold_gait)
        return;
    TandemRead read = od.read;
    uintptr_t cmd = lease->remote;
    _Alignas(16) float v[3][4];
    float raw[4], confirm[4];
    if (!od_gait_ready(read, &lease->ref, cmd) || !GET(cmd, 0x10, raw))
        return;
    od_unpack_stride(&lease->stride, v);
    int kind = od_stride_pick(raw, v[0]);
    atomic_fetch_add(&dock->input_gap[kind], 1);
    ((WDMotion)(w_image + 0x711f10))(cmd, v[0]);
    if (!GET(cmd, 0x10, confirm) || memcmp(confirm, v[0], 16)
        || !od_gait_ready(read, &lease->ref, cmd)) {
        atomic_fetch_add(&dock->stride_failed, 1);
        return;
    }
    memcpy((void *)(cmd + 0xd0), v[1], 16);
    memcpy((void *)(cmd + 0xe0), v[2], 16);
    atomic_fetch_add(&dock->stride_set, 1);
}

static void od_stride_count(const Campaign *campaign, unsigned i, ODDock *dock) {
    unsigned a = atomic_exchange(&dock->stride_set, 0),
             b = atomic_exchange(&dock->stride_failed, 0);
    unsigned n[4];
    for (unsigned j = 0; j < 4; j++)
        n[j] = atomic_exchange(&dock->input_gap[j], 0);
    if (!campaign->report)
        return;
    unsigned spaced = atomic_exchange(&dock->spaced, 0), parked = atomic_exchange(&dock->parked, 0);
    if (spaced || parked)
        campaign->report("os.spaced", i, spaced, parked);
    unsigned batch = atomic_exchange(&dock->batched, 0),
             unexpected = atomic_exchange(&dock->atypical, 0);
    unsigned us = atomic_exchange(&dock->interval, 0);
    if (batch || unexpected)
        campaign->report("os.elapsed", i, batch + 65536LL * unexpected, us);
    if (campaign->host)
        campaign->report("os.emit", i, n[0], n[1] + 65536LL * n[2] + 4294967296LL * n[3]);
    else if (a || b) {
        campaign->report("os.walk", i, a, b);
        campaign->report("os.residual", i, n[0] + 65536LL * n[1], n[2] + 65536LL * n[3]);
    }
}
#endif
