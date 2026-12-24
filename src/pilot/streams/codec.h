#ifndef TANDEM_MOTION_CODEC_H
#define TANDEM_MOTION_CODEC_H
#include "pilot/streams/mailbox.h"

/* Purely local reconstruction. The private pilot transport contains no game
   object pointers, opaque native records or graph numbers. */
typedef void (*PackTurn)(MotionRecord *, const float *);
typedef uint64_t (*PackMotion)(const MotionRecord *, MotionDestination *, uint32_t);
typedef uint8_t (*ReadMotion)(MotionRecord *);

typedef struct {
    PackTurn turn;
    PackMotion write;
    ReadMotion read;
} MotionCodec;

typedef struct {
    float world[3];  /* rendered-space position on this machine */
    float center[3]; /* current map origin used by native reader */
    float aim[3];    /* rendered-space look point, not a target handle */
    float angles[3];
    float time;
    float velocity[3];
} PilotPose;

typedef struct {
    MotionRecord helper;
    unsigned char bytes[1024];
    size_t len;
} MotionPacket;

static inline bool motion_bus_encode(const MotionCodec *api, const PilotPose *input,
                                     MotionPacket *o) {
    memset(o, 0, sizeof(*o));
    if (!api->turn || !api->write || !api->read || !isfinite(input->time) || input->time < 0
        || input->time >= 999)
        return false;
    for (unsigned j = 0; j < 3; j++) {
        float p = input->world[j], a = input->aim[j], base = input->center[j];
        if (!isfinite(p) || !isfinite(a) || !isfinite(base) || !isfinite(input->angles[j])
            || fabsf(p) > 100000 || fabsf(a) > 100000 || fabsf(base) > 100000
            || fabsf(input->angles[j]) > 3.141593f || fabsf(p - base) > 100000
            || fabsf(a - base) > 100000)
            return false;
        if (!isfinite(input->velocity[j]) || fabsf(input->velocity[j]) > 10000)
            return false;
        o->helper.velocity[j] = input->velocity[j];
        o->helper.xyz[j] = p - base;
        o->helper.aim[j] = a - base;
    }
    o->helper.clock = input->time;
    api->turn(&o->helper, input->angles);
    MotionDestination output = {o->bytes, 1, 0};
    o->len = (size_t)api->write(&o->helper, &output, sizeof(o->bytes));
    return o->len >= 32 && o->len <= MOTION_BYTE_LIMIT && output.data == o->bytes;
}

/* Check both the build's active codec variant and its ACTUAL map conversion
   before any binding. This receives on disposable memory, not on the guest.
   An empty poll must not create a second update. */
static inline bool motion_bus_roundtrip(const MotionCodec *api, const PilotPose *in,
                                        const MotionPacket *packet, uint64_t (*clock_fn)(void)) {
    MotionBus scratch = {0};
    motion_bus_open(&scratch, 1, clock_fn);
    MotionRecord decoded = {.view = &scratch.view};
    if (!motion_bus_publish(&scratch, 1, 1, clock_fn(), &packet->helper, packet->bytes, packet->len)
        || !api->read(&decoded) || api->read(&decoded) || scratch.receipts != 1
        || scratch.polls != 2 || decoded.stamp != in->time
        || decoded.orientation != packet->helper.orientation)
        return false;
    for (unsigned j = 0; j < 3; j++) {
        if (!isfinite(decoded.decoded[j]) || fabsf(decoded.decoded[j] - in->world[j]) > .025f
            || !isfinite(decoded.aim[j])
            || fabsf(in->center[j] + decoded.aim[j] - in->aim[j]) > .025f
            || !isfinite(decoded.angles[j])
            || fabsf(remainderf(decoded.angles[j] - in->angles[j], 6.28318530718f)) > .00015f)
            return false;
    }
    return true;
}
#endif
