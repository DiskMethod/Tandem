#ifndef TANDEM_STATION_RECALL_H
#define TANDEM_STATION_RECALL_H

/* The planner and shooter can agree on a new target while attack history still refers to the
 * previous one. Do not mistake that history for current attention. */
enum { OT_HISTORY = 0x37b0540, OT_REMEMBER = 0x5fcf80, OT_PLAN_RETURN = 0x7060c4 };

typedef struct {
    uintptr_t system, owner, record;
    uint64_t lost, choice;
} OTRecall;

typedef struct {
    uintptr_t table;
    uint16_t lane;
    uint8_t active, pad[5];
    uintptr_t next, previous;
    uint32_t state[2], type;
    uint8_t skip[0x80 - 0x2c];
    uintptr_t target;
    uint64_t id;
} OTHistory;

_Static_assert(offsetof(OTHistory, target) == 0x80 && offsetof(OTHistory, id) == 0x88,
               "retained character target");

static inline bool ot_record(TandemRead read, const OTRecall *q, uint64_t expected) {
    uintptr_t entry, owner, again, head[2];
    OTHistory h;
    return q->lost && q->choice && q->choice != q->lost && (uint32_t)q->lost != UINT32_MAX
           && (uint32_t)q->choice != UINT32_MAX && GET(q->system, 0, head)
           && head[0] == w_image + WB_SYSTEM && head[1] == q->owner && GET(q->system, 0x50, entry)
           && entry == q->record && valid(entry) && GET(entry, 0, h)
           && h.table == w_image + OT_HISTORY && h.lane == 0 && h.active == 1 && !h.previous
           && !h.next && h.type == 1 && h.target == w_image + WB_ACTOR && h.id == expected
           && GET(entry, 0x210, owner) && owner == q->owner && GET(q->system, 0x50, again)
           && again == entry;
}

/* Only on the owning planner turn after validating the actor, current selection, both pilots and
 * knockout generation. */
enum { OT_SKIP = 0, OT_APPLIED = 1, OT_CHANGED = 2 };

typedef void (*OTRemember)(uintptr_t, uint64_t);

static inline unsigned ot_refresh(TandemRead read, const OTRecall *q) {
    if (!ot_record(read, q, q->lost))
        return OT_SKIP;
    ((OTRemember)(w_image + OT_REMEMBER))(q->system, q->choice);
    return ot_record(read, q, q->choice) ? OT_APPLIED : OT_CHANGED;
}
#endif
