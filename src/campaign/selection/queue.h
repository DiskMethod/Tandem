#ifndef TANDEM_STORY_QUEUE_H
#define TANDEM_STORY_QUEUE_H

/* A ballot approves the briefing, not deployment. Delay or abort only the first sortie action; AC6
 * retains ownership of the queue. Never create a second launch. */
enum {
    ORDER_NONE,
    ORDER_REVIEW,
    ORDER_REQUEST,
    ORDER_BOTH,
    ORDER_COMMIT,
    ORDER_GO,
    ORDER_ISSUED,
    ORDER_WITHDRAW
};

typedef struct {
    uint32_t ticket;
    uint16_t id;
    uint8_t mode, stage;
} OrderWire;

static inline uint64_t order_key(const OrderWire *o) {
    return ((uint64_t)o->ticket << 24) | ((uint64_t)o->mode << 16) | o->id;
}

static inline bool order_valid(const OrderWire *o) {
    if (!o->stage)
        return !order_key(o);
    return o->stage <= ORDER_WITHDRAW && o->ticket && contract(o->id)
           && (o->mode == MODE_STORY || o->mode == MODE_REPLAY);
}

static void order_cancel(void) {
    uint64_t key = atomic_load(&bridge.order);
    if (key) {
        atomic_store(&bridge.withdraw, key);
        atomic_store(&bridge.permit_order, 0);
        atomic_store(&bridge.order_until, 0);
    }
}

static void back_disarm(void) {
    atomic_store(&bridge.back_task, 0);
    atomic_store(&bridge.back_until, 0);
}

static void order_arm(uint64_t key) {
    back_disarm();
    atomic_store(&bridge.back_issued, 0);
    atomic_store(&bridge.back_outcome, 0);
    atomic_store(&bridge.order_until, callback_now() + 1600);
    atomic_store(&bridge.order, key);
}

static unsigned order_status(uintptr_t wrapper, uint64_t now) {
    uint64_t key = atomic_load(&bridge.order);
    if (!key || !wrapper || !atomic_load(&installed))
        return 0;
    uintptr_t image = atomic_load(&bridge.image), task;
    TandemRead read = atomic_load(&bridge.read);
    uint64_t normal;

    struct {
        uintptr_t type;
        uint32_t mission;
        uint8_t mode, replay, pad[2];
    } action;

    if (!read || !story_ptr(read, wrapper, 0, image + 0x3871aa8) || !GET(wrapper, 0x40, task)
        || !valid(task) || !GET(task, 0, action) || action.type != image + 0x390c0d0
        || !GET(wrapper, 0x48, normal) || normal != 2 || action.mission != (uint16_t)key
        || action.mode > 1 || action.replay > 1 || action.replay + 1u != ((key >> 16) & 255)
        || !story_ptr(read, wrapper, 0x40, task) || !control_local(read, image))
        return 0;
    if (atomic_load(&bridge.order) != key || atomic_load(&bridge.withdraw) == key
        || atomic_load(&bridge.issued) == key)
        return 3;
    if (now >= atomic_load(&bridge.order_until)) {
        atomic_store(&bridge.withdraw, key);
        return 3;
    }
    /* No launch is created here. Registration means AC6 already accepted
       its own pilot confirmation and dispatched this exact command. */
    atomic_store(&bridge.order_seen, now);
    atomic_store(&bridge.queued, key);
    if (atomic_load(&bridge.permit_order) != key)
        return 1;
    if (atomic_load(&bridge.order) != key || atomic_load(&bridge.withdraw) == key
        || atomic_exchange(&bridge.issued, key) == key)
        return 3;
    return 0;
}

static uintptr_t sortie_queue(uintptr_t wrapper, uintptr_t out) {
    unsigned result = out ? order_status(wrapper, callback_now()) : 0;
    if (result) {
        uint64_t response = result;
        memcpy((void *)out, &response, sizeof response);
        return out;
    }
    typedef uintptr_t (*Task)(uintptr_t, uintptr_t);
    return ((Task)(atomic_load(&bridge.image) + 0xa64ea0))(wrapper, out);
}
#endif
