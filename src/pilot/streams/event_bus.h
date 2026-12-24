#ifndef TANDEM_NATURAL_PLAYER_EVENT_BUS_H
#define TANDEM_NATURAL_PLAYER_EVENT_BUS_H
/* The local writer uses a scratch collector. The guest consumes a single read-only batch. No
 * network packet may supply raw native bytes, controller pointers or a guest descriptor. */
#include "pilot/streams/mailbox.h"
#include "pilot/streams/stream.h"

typedef struct {
    void *allocator;
    const void *first, *end, *limit;
} NrVector;

typedef struct {
    uint16_t row, pad;
    float parameter;
} NrBody;

typedef struct {
    uint16_t row;
    uint8_t index, slot;
} NrSlot;

typedef struct {
    uintptr_t empty[3];
    void *local;
    int32_t id;
    uint32_t pad;
} NrView;

typedef void (*NrWrite)(NrView **, const NrVector *, uint8_t);
_Static_assert(sizeof(NrVector) == 32 && offsetof(NrVector, first) == 8 && sizeof(NrBody) == 8
                   && sizeof(NrSlot) == 4 && offsetof(NrView, local) == 0x18,
               "private action writer");

enum { NR_GROUPS = 5, NR_BLOB = 128, NR_TTL = 85 };

typedef struct {
    uint32_t serial;
    unsigned mask;
    uint8_t used[NR_GROUPS], byte[NR_GROUPS][NR_BLOB];
} NrBatch;
typedef struct NrCollector NrCollector;
typedef uint8_t (*NrSend)(NrCollector *, const void *, uint32_t, uint32_t);

typedef struct {
    uintptr_t unused;
    NrSend send;
} NrWriterTable;

struct NrCollector {
    const NrWriterTable *table;
    unsigned expected, errors;
    NrBatch *dest;
};

static uint8_t nr_collect(NrCollector *s, const void *bytes, uint32_t size, uint32_t group) {
    if (!s)
        return 0;
    unsigned index = group - 8;
    if (!bytes || !s->dest || !size || size > NR_BLOB || index >= NR_GROUPS
        || !(s->expected & (1u << index)) || s->dest->used[index]) {
        ++s->errors;
        return 0;
    }
    s->dest->mask |= 1u << index;
    s->dest->used[index] = (uint8_t)size;
    memcpy(s->dest->byte[index], bytes, size);
    return 1;
}

static inline void nr_vector(NrVector *v, const void *p, unsigned len) {
    v->first = p;
    v->limit = v->end = (const uint8_t *)p + len;
}

static inline bool nr_encode(NrWrite writer, const NrEvent *e, NrBatch *out) {
    static const NrWriterTable t = {.send = nr_collect};
    /* Mount, then matching item. The installed attachment itself always
       uses its local slot zero; it is not the character's arm index. */
    static const uint8_t selector[6] = {0, 1, 3, 6, 10, 11};
    NrBody body = {0};
    NrSlot arm[3], item[3];
    unsigned arms = 0, items = 0;
    NrVector v[NR_GROUPS] = {0};
    NrCollector scratch = {.table = &t, .dest = out};
    if (!writer || !e || !e->serial || !out || !nr_nonempty(e))
        return false;
    *out = (NrBatch){.serial = e->serial};
    for (unsigned i = 0; i < NR_LANES; i++)
        if (e->state[i]) {
            int row = nr_local_row(i, e->state[i]);
            if (row < 0)
                return false;
            if (i == 0) {
                body.row = (uint16_t)row; /* Expected parameter = 0 */
                nr_vector(&v[0], &body, sizeof(body));
                scratch.expected |= 1;
            } else {
                NrSlot slot = {(uint16_t)row, selector[i - 1], 0};
                if (i <= 3)
                    arm[arms++] = slot;
                else
                    item[items++] = slot;
            }
        }
    if (arms) {
        nr_vector(&v[1], arm, arms * sizeof(*arm));
        scratch.expected |= 2;
    }
    if (items) {
        nr_vector(&v[3], item, items * sizeof(*item));
        scratch.expected |= 8;
    }
    NrView view = {.local = &scratch, .id = -1}, *helper = &view;
    writer(&helper, v, 0);
    return helper == &view && out->mask == scratch.expected && !scratch.errors;
}

typedef struct NrBus NrBus;
typedef MotionReply *(*NrRead)(NrBus *, MotionReply *, const MotionDestination *, uint32_t);

typedef struct {
    uintptr_t unused[6];
    NrRead read;
} NrTable;

struct NrBus {
    const NrTable *table;
    NrView view;
    uint64_t (*clock)(void);
    atomic_uint enabled, busy, polls, receipts, refused, expired, last_read, group[NR_GROUPS];
    uint64_t epoch, issued;
    uint32_t high, open;
    NrBatch next, active;
    /* Identifies a series discarded at the start of a poll, before any
       of its channels could be consumed. Not a counter-based guess. */
    atomic_uint unread_serial, retired;
};

_Static_assert(offsetof(NrTable, read) == 0x30 && offsetof(NrBus, view) == 8,
               "private action reader");

static inline bool nr_lock(NrBus *bus) {
    unsigned zero = 0;
    return atomic_compare_exchange_strong_explicit(&bus->busy, &zero, 1, memory_order_acquire,
                                                   memory_order_relaxed);
}

static inline void nr_unlock(NrBus *bus) {
    atomic_store_explicit(&bus->busy, 0, memory_order_release);
}

static MotionReply *nr_receive(NrBus *bus, MotionReply *out, const MotionDestination *dst,
                               uint32_t channel) {
    if (!out)
        return NULL;
    *out = (MotionReply){0};
    if (!bus || !atomic_load_explicit(&bus->enabled, memory_order_acquire))
        return out;
    if (channel < 8 || channel >= 18 || !dst || !dst->data || dst->capacity != 256
        || bus->view.local != bus || bus->view.id != -1 || !bus->clock) {
        atomic_fetch_add(&bus->refused, 1);
        return out;
    }
    if (channel >= 13)
        return out; /* no periodic or speculative repeats */
    /* Only the consumer uses active. The producer touches next, under the
       nonblocking single-slot lock. Never splice records across two polls. */
    if (channel == 8) {
        atomic_fetch_add(&bus->polls, 1);
        if (bus->open)
            atomic_fetch_add(&bus->refused, 1);
        bus->active.mask = 0;
        bus->open = 8;
        if (nr_lock(bus)) {
            if (bus->next.mask) {
                uint64_t now = bus->clock();
                if (bus->next.serial > atomic_load(&bus->retired) && now >= bus->issued
                    && now - bus->issued <= NR_TTL && atomic_load(&bus->enabled))
                    bus->active = bus->next;
                else {
                    atomic_store(&bus->unread_serial, bus->next.serial);
                    atomic_fetch_add(&bus->expired, 1);
                }
                bus->next.mask = 0;
            }
            nr_unlock(bus);
        }
    }
    if (channel != bus->open) {
        atomic_fetch_add(&bus->refused, 1);
        bus->active.mask = bus->open = 0;
        return out;
    }
    ++bus->open;
    unsigned n = channel - 8;
    if (bus->active.serial <= atomic_load(&bus->retired))
        bus->active.mask = 0;
    if (bus->active.mask & (1u << n)) {
        uint32_t bytes = bus->active.used[n];
        if (!bytes || bytes > NR_BLOB) {
            atomic_fetch_add(&bus->refused, 1);
            bus->active.mask = 0;
        } else {
            memcpy(dst->data, bus->active.byte[n], bytes);
            out->dest.data = dst->data;
            out->dest.capacity = dst->capacity;
            out->used = bytes;
            atomic_fetch_add(&bus->group[n], 1);
        }
    }
    if (channel == 12) {
        if (bus->active.mask) {
            atomic_store(&bus->last_read, bus->active.serial);
            atomic_fetch_add(&bus->receipts, 1);
        }
        bus->open = bus->active.mask = 0;
    }
    return out;
}

static inline void nr_open(NrBus *b, uint64_t epoch, uint64_t (*clock_fn)(void)) {
    static const NrTable t = {.read = nr_receive};
    b->table = &t;
    b->view.local = b;
    b->view.id = -1;
    b->epoch = epoch;
    b->clock = clock_fn;
    atomic_store_explicit(&b->enabled, 1, memory_order_release);
}

static inline void nr_close(NrBus *b) {
    atomic_store_explicit(&b->enabled, 0, memory_order_release);
}

/* A hint only. Do not run graph resolution and the native encoder on
   every tick of a stalled consumer. Never read the next slot unlocked
   or hold the lock across an engine call. nr_stage rechecks admission. */
static inline bool nr_available(NrBus *b, uint64_t epoch, uint32_t serial) {
    if (!epoch || !serial || b->epoch != epoch || !atomic_load(&b->enabled) || !nr_lock(b))
        return false;
    uint32_t retired = atomic_load(&b->retired);
    bool ok = (!b->next.mask || b->next.serial <= retired) && serial > b->high && serial > retired;
    nr_unlock(b);
    return ok;
}

static inline bool nr_stage(NrBus *b, uint64_t epoch, uint64_t now, const NrBatch *batch) {
    if (!epoch || !now || !batch || !batch->serial || !batch->mask || (batch->mask & ~15u)
        || b->epoch != epoch || !atomic_load(&b->enabled))
        return false;
    for (unsigned j = 0; j < NR_GROUPS; j++)
        if ((!!batch->used[j]) != !!(batch->mask & (1u << j)) || batch->used[j] > NR_BLOB)
            return false;
    if (!nr_lock(b))
        return false;
    uint32_t retired = atomic_load(&b->retired);
    if (b->next.mask && b->next.serial <= retired)
        b->next.mask = 0;
    bool ok = !b->next.mask && batch->serial > b->high && batch->serial > retired
              && now >= b->issued && atomic_load(&b->enabled);
    if (ok) {
        b->next = *batch;
        b->high = batch->serial;
        b->issued = now;
    }
    nr_unlock(b);
    return ok;
}
#endif
