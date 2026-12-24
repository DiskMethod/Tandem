#ifndef TANDEM_RECOVERY_WRITER_H
#define TANDEM_RECOVERY_WRITER_H

/* A zero slot mask does not mean the save writer is idle. Check the 13 queued slot bits, the active
 * job and the profile queue separately. Profile index zero is valid; -1 is empty. Idle can only
 * remove a veto, not prove a durable save. */
enum { WRITER_UNKNOWN, WRITER_BUSY, WRITER_PENDING, WRITER_IDLE };

typedef struct {
    uint32_t queue, unused1, profile, unused2, active;
} WriterSample;

_Static_assert(0xcb4 + offsetof(WriterSample, profile) == 0xcbc
                   && 0xcb4 + offsetof(WriterSample, active) == 0xcc4 && sizeof(WriterSample) == 20,
               "AC6 profile work queue");

static unsigned writer_state(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t flow, again;
    WriterSample before, after;
    if (!read || !GET(campaign->image, AC6_FLOW_RVA, flow) || !valid(flow)
        || !GET(flow, 0xcb4, before) || !GET(flow, 0xcb4, after)
        || !GET(campaign->image, AC6_FLOW_RVA, again) || flow != again
        || before.active != after.active || before.queue != after.queue
        || before.profile != after.profile)
        return WRITER_UNKNOWN;
    if (before.active)
        return WRITER_BUSY;
    if ((before.queue & 0x1fffu) || before.profile != UINT32_MAX)
        return WRITER_PENDING;
    return WRITER_IDLE;
}
#endif
