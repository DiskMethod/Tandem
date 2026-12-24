#ifndef TANDEM_MOTION_MAILBOX_H
#define TANDEM_MOTION_MAILBOX_H
/* In-process consumer input for one paired pilot.
 * No sockets, platform session objects, writes to the primary, keys or file IO.
 * Only local writer output is admitted here, never a remote byte buffer. */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <stdatomic.h>

typedef struct MotionBus MotionBus;

typedef struct {
    void *data;
    uint32_t capacity, reserved;
} MotionDestination;

typedef struct {
    MotionDestination dest;
    uint32_t used, reserved;
} MotionReply;

typedef MotionReply *(*MotionRead)(MotionBus *, MotionReply *, const MotionDestination *, uint32_t);

typedef struct {
    uintptr_t unused[6];
    MotionRead receive;
} MotionTable;

/* Only the helper sees this private view. No real descriptor is edited. */
typedef struct {
    uintptr_t unused[3];
    MotionBus *bus;
    int32_t local;
    uint32_t pad;
} MotionView;

typedef struct {
    float xyz[3], velocity[3];
    uint32_t orientation;
    float clock;
    uint32_t unused[2];
    MotionView *view;
    float aim[3], pad, decoded[3], speed[3], angles[3], stamp;
    uint32_t tail[2];
} MotionRecord;

_Static_assert(sizeof(MotionDestination) == 16 && sizeof(MotionReply) == 24, "x64 return record");
_Static_assert(offsetof(MotionTable, receive) == 0x30 && offsetof(MotionView, bus) == 0x18
                   && offsetof(MotionView, local) == 0x20,
               "private input view");
_Static_assert(offsetof(MotionRecord, view) == 0x28 && offsetof(MotionRecord, aim) == 0x30
                   && offsetof(MotionRecord, decoded) == 0x40
                   && offsetof(MotionRecord, angles) == 0x58
                   && offsetof(MotionRecord, stamp) == 0x64 && sizeof(MotionRecord) == 0x70,
               "motion layout");

enum { MOTION_TTL = 85, MOTION_BYTE_LIMIT = 44 };

struct MotionBus {
    const MotionTable *table;
    MotionView view;
    uint64_t (*clock)(void);
    atomic_uint busy, enabled, polls, receipts, refused, expired, overwrites;
    uint32_t length;
    uint64_t generation, last, issued;
    unsigned char motion[MOTION_BYTE_LIMIT];
    _Atomic(uint64_t) retired;
};

static inline bool motion_bus_enter(MotionBus *b) {
    unsigned free_slot = 0;
    return atomic_compare_exchange_strong_explicit(&b->busy, &free_slot, 1, memory_order_acquire,
                                                   memory_order_relaxed);
}

static inline void motion_bus_leave(MotionBus *b) {
    atomic_store_explicit(&b->busy, 0, memory_order_release);
}

static MotionReply *motion_bus_receive(MotionBus *b, MotionReply *out, const MotionDestination *buf,
                                       uint32_t channel) {
    if (!out)
        return NULL;
    memset(out, 0, sizeof(*out));
    if (!b || !atomic_load_explicit(&b->enabled, memory_order_acquire))
        return out;
    atomic_fetch_add(&b->polls, 1);
    if (channel != 1 || !buf || !buf->data || buf->capacity != 1024 || b->view.bus != b
        || b->view.local != -1 || !b->clock) {
        atomic_fetch_add(&b->refused, 1);
        return out;
    }
    if (!motion_bus_enter(b))
        return out;
    if (b->length) {
        const uint64_t now = b->clock();
        if (!atomic_load(&b->enabled) || b->last <= atomic_load(&b->retired) || now < b->issued
            || now - b->issued > MOTION_TTL) {
            atomic_fetch_add(&b->expired, 1);
        } else if (b->length >= 32 && b->length <= sizeof(b->motion)) {
            memcpy(buf->data, b->motion, b->length);
            out->dest.data = buf->data;
            out->dest.capacity = buf->capacity;
            out->used = b->length;
            atomic_fetch_add(&b->receipts, 1);
        } else
            atomic_fetch_add(&b->refused, 1);
        b->length = 0; /* the engine drains until the callback returns empty */
    }
    motion_bus_leave(b);
    return out;
}

static inline void motion_bus_open(MotionBus *b, uint64_t generation, uint64_t (*clock_fn)(void)) {
    static const MotionTable table = {.receive = motion_bus_receive};
    /* Zero-initialized private storage. Never recycle an exposed view. */
    b->table = &table;
    b->clock = clock_fn;
    b->generation = generation;
    b->view.bus = b;
    b->view.local = -1;
    atomic_store_explicit(&b->enabled, 1, memory_order_release);
}

static inline void motion_bus_close(MotionBus *b) {
    atomic_store_explicit(&b->enabled, 0, memory_order_release);
}

static inline bool motion_bus_publish(MotionBus *b, uint64_t generation, uint64_t seq,
                                      uint64_t issued, const MotionRecord *frame,
                                      const unsigned char *encoded, size_t n) {
    /* Narrow internal ABI. Position, turn and tail must match the local
       scratch request exactly. The native codec alone handles velocity. */
    if (!generation || !seq || !encoded || !frame || n < 32 || n > MOTION_BYTE_LIMIT
        || !atomic_load_explicit(&b->enabled, memory_order_acquire) || b->generation != generation
        || memcmp(encoded, frame->xyz, 12) || memcmp(encoded + 12, &frame->orientation, 4)
        || memcmp(encoded + n - 16, &frame->clock, 4) || memcmp(encoded + n - 12, frame->aim, 12)
        || !isfinite(frame->clock) || frame->clock < 0 || frame->clock >= 999)
        return false;
    for (int j = 0; j < 3; j++)
        if (!isfinite(frame->xyz[j]) || fabsf(frame->xyz[j]) > 100000
            || !isfinite(frame->velocity[j]) || fabsf(frame->velocity[j]) > 10000
            || !isfinite(frame->aim[j]) || fabsf(frame->aim[j]) > 100000)
            return false;
    if (!motion_bus_enter(b))
        return false;
    bool ok = atomic_load(&b->enabled) && seq > b->last && seq > atomic_load(&b->retired)
              && issued >= b->issued;
    if (ok) {
        if (b->length)
            atomic_fetch_add(&b->overwrites, 1);
        b->last = seq;
        b->issued = issued;
        memcpy(b->motion, encoded, n);
        b->length = (uint32_t)n;
    }
    motion_bus_leave(b);
    return ok;
}
#endif
