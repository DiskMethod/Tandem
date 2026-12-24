#ifndef TANDEM_STATION_WIRE_H
#define TANDEM_STATION_WIRE_H
#include "world/controller/motion/stride.h"
/* No game handles or class images cross this boundary. The nominal target is
   a ROLE (or a live placement + generation), plus its *own* relative offset.
   Two distinct goals: retained in-progress attack, then ordinary selection.
   An explicit clear is data. Missing data is not a clear. */
#include "world/controller/directory.h"

enum { OD_DRIVE = 42, OD_CAP = 4, OD_LAG = 145, OD_TTL = 190, OD_EMPTY = 0, OD_CHARACTER = 2 };

typedef struct {
    uint64_t role;
    uint32_t life;
    float offset[3];
} ODGoal;

typedef struct {
    int32_t point[3];
    int16_t angle[3];
    uint16_t placement;
} ODLocation;

/* An ordinary target is not a firing solution. AC6 reads two different
   identity lanes plus the look, cast and predicted points independently.
   An absent endpoint cannot promote some other character to target. */
typedef struct {
    int32_t mm[3];
} ODPoint;

enum {
    OD_CAST = 1,
    OD_LOOK = 2,
    OD_PREDICT = 4,
    OD_DIRECTION = 8,
    OD_LOCK = 16,
    OD_OVERRIDE = 32,
    OD_AIM_UNKNOWN = 64,
    OD_COMMAND_UNKNOWN = 128,
    OD_MODE_UNKNOWN = 256,
    OD_LOOK_CLEAR = 512,
    OD_PREDICT_CLEAR = 1024
};

/* An unreadable aim slot, an explicit withdrawal and a target at the
   origin are three different states. */
static inline bool od_aim_fields(uint32_t flags) {
    return flags < 2048 && (flags & (OD_LOOK | OD_LOOK_CLEAR)) != (OD_LOOK | OD_LOOK_CLEAR)
           && (flags & (OD_PREDICT | OD_PREDICT_CLEAR)) != (OD_PREDICT | OD_PREDICT_CLEAR)
           && (flags & (OD_OVERRIDE | OD_MODE_UNKNOWN)) != (OD_OVERRIDE | OD_MODE_UNKNOWN);
}

typedef struct {
    uint64_t trigger;
    uint32_t life, flags;
    ODPoint aim[4], offset;
    uint8_t family, reserved;
    uint16_t spare;
} ODExecution;

/* A witness of an already playing, locally identifiable transition.
   The fingerprint is a comparison key, never an instruction. A missing
   witness withdraws time guidance, not ownership or the action itself. */
typedef struct {
    uint32_t motion, stamp, entry;
    uint16_t ms;
    uint8_t lane, spare;
} OFWitness;

static inline bool of_syntax(OFWitness x) {
    if (!x.motion)
        return !x.stamp && !x.entry && !x.ms && !x.lane && !x.spare;
    return x.stamp && x.entry >= 2 && x.ms > 0 && x.ms <= 1350 && x.lane >= W_MOUNTS
           && x.lane < W_LANES && !x.spare;
}

/* Full precision even when a turn and a weapon share the datagram.
   Empty means no independent body transition was observed for this turn. */
typedef struct {
    WRow row;
    float parameter;
} ODOrder;

/* Internal goal identities are full placement keys. */
typedef struct {
    uint64_t key;
    uint32_t life, body;
    ODLocation pose;
    uint32_t held_life;
    ODGoal lane[2];
    uint64_t held;
    ODExecution aim;
    ODStride stride;
    OFWitness clock;
    WPart arms[W_MOUNTS];
    ODOrder order;
} ODDrive;

/* The local controller keeps complete actor keys. Transport uses
   the immutable placement directory to encode ONLY references inside
   that actor's own route. Literals 0,1,2 remain empty and pilot roles.
   This is not an AC6 handle, game ordinal or a recipient's pointer.
   Keep the subject's full key, all lifetimes, offsets, aim points and
   the entire WPart. Narrow only bounded references and the validated
   flag word, freeing 12 bytes for the current body and aim parameter.
   Four simultaneous rows still fit the original 992-byte frame. */
typedef struct {
    uint64_t key;
    uint32_t life, body;
    ODLocation pose;
    uint32_t held_life;

    struct {
        uint32_t life;
        float offset[3];
    } lane[2];

    uint16_t goal[2], held, trigger;

    struct {
        uint32_t life;
        uint16_t flags;
        uint8_t family, reserved;
        ODPoint aim[4], offset;
    } aim;

    ODOrder order;
    ODStride stride;
    OFWitness clock;
    WPart arms[W_MOUNTS];
} ODRecord;

/* Two bytes per row, packed AFTER the occupied records (not capacity).
   A distance names the full publication starting this command interval.
   Even four such rows stay in the ordinary datagram budget. */
typedef struct {
    WHeader h;
    ODRecord rows[OD_CAP];
    uint16_t back[OD_CAP];
} ODMail;

enum { OD_WIDTH = sizeof(ODRecord) + sizeof(uint16_t) };

_Static_assert(sizeof(ODGoal) == 24 && sizeof(ODLocation) == 20 && sizeof(OFWitness) == 16
                   && sizeof(ODDrive) == 272 && sizeof(ODOrder) == 12 && W_MAX < 65532
                   && sizeof(ODRecord) == 240 && offsetof(ODRecord, arms) == 192
                   && sizeof(ODMail) == 1000,
               "direction record");

static inline uint16_t od_fold(uint64_t role) {
    if (role <= W_PARTNER)
        return (uint16_t)role;
    int k = w_find(role);
    return k < 0 ? UINT16_MAX : (uint16_t)(3u + (unsigned)k);
}

static inline bool od_unfold(ORMap map, uint32_t code, uint64_t *role) {
    if (code <= W_PARTNER) {
        *role = code;
        return true;
    }
    if (code < 3 || or_seat(map, code - 3) < 0)
        return false;
    *role = w_slots[code - 3];
    return true;
}

/* Expanding and packing stay pure: a bad trigger cannot partially
   install a valid arm in a different row of the same message. */
static inline ODRecord od_pack(const ODDrive *a) {
    ODRecord b = {
        .key = a->key,
        .life = a->life,
        .body = a->body,
        .pose = a->pose,
        .held_life = a->held_life,
        .held = od_fold(a->held),
        .trigger = od_fold(a->aim.trigger),
        .order = a->order,
        .aim = {.life = a->aim.life,
                .flags = (uint16_t)a->aim.flags,
                .offset = a->aim.offset,
                .family = a->aim.family,
                .reserved = !!(a->aim.reserved || a->aim.spare || a->aim.flags > UINT16_MAX)},
        .stride = a->stride,
        .clock = a->clock};
    for (unsigned j = 0; j < 2; j++) {
        b.goal[j] = od_fold(a->lane[j].role);
        b.lane[j].life = a->lane[j].life;
        memcpy(b.lane[j].offset, a->lane[j].offset, sizeof b.lane[j].offset);
    }
    memcpy(b.aim.aim, a->aim.aim, sizeof b.aim.aim);
    memcpy(b.arms, a->arms, sizeof b.arms);
    return b;
}

static inline bool od_unpack(ORMap map, const ODRecord *a, ODDrive *to) {
    ODDrive b = {.key = a->key,
                 .life = a->life,
                 .body = a->body,
                 .pose = a->pose,
                 .held_life = a->held_life,
                 .aim = {.life = a->aim.life,
                         .flags = a->aim.flags,
                         .offset = a->aim.offset,
                         .family = a->aim.family,
                         .reserved = a->aim.reserved},
                 .order = a->order,
                 .stride = a->stride,
                 .clock = a->clock};
    if (!od_unfold(map, a->held, &b.held) || !od_unfold(map, a->trigger, &b.aim.trigger))
        return false;
    for (unsigned j = 0; j < 2; j++) {
        if (!od_unfold(map, a->goal[j], &b.lane[j].role))
            return false;
        b.lane[j].life = a->lane[j].life;
        memcpy(b.lane[j].offset, a->lane[j].offset, sizeof b.lane[j].offset);
    }
    memcpy(b.aim.aim, a->aim.aim, sizeof b.aim.aim);
    memcpy(b.arms, a->arms, sizeof b.arms);
    *to = b;
    return true;
}

static inline bool od_subject(unsigned i, uint64_t role, uint32_t life) {
    if (role <= 2)
        return life == 0;
    if (!life || role == w_slots[i])
        return false;
    return w_find(role) >= 0;
}

static inline bool od_valid(const ODDrive *drive, unsigned i) {
    if (i >= W_MAX || !w_slots[i] || drive->key != w_slots[i] || !drive->life || !drive->body
        || drive->pose.placement > 8191 || (drive->pose.placement & 1)
        || !od_subject(i, drive->held, drive->held_life) || !od_good_stride(&drive->stride)
        || !of_syntax(drive->clock) || !w_row_ok(drive->order.row)
        || !(fabsf(drive->order.parameter) <= (drive->order.row.rows ? 3.141593f : 0.f)))
        return false;
    for (unsigned j = 0; j < 3; j++)
        if (drive->pose.point[j] < -200000000 || drive->pose.point[j] > 200000000
            || drive->pose.angle[j] < -31416 || drive->pose.angle[j] > 31416)
            return false;
    for (unsigned n = 0; n < 2; n++) {
        const ODGoal *p = drive->lane + n;
        if (!od_subject(i, p->role, p->life))
            return false;
        for (unsigned j = 0; j < 3; j++)
            if (!(fabsf(p->offset[j]) <= (p->role ? 200.f : 0.f)))
                return false;
    }
    for (unsigned j = 0; j < W_MOUNTS; j++) {
        const WPart *v = drive->arms + j;
        if (!w_row_ok(v->row) || !!v->entries != !!v->row.rows)
            return false;
    }
    const ODExecution *v = &drive->aim;
    if (!od_aim_fields(v->flags) || v->reserved || v->spare || v->family != (unsigned)or_ac(i)
        || (v->family && drive->clock.motion) || !od_subject(i, v->trigger, v->life)
        || ((drive->held || v->trigger) && !(v->flags & OD_LOCK)))
        return false;
    for (unsigned k = 0; k < 4; k++)
        for (unsigned j = 0; j < 3; j++) {
            int32_t x = v->aim[k].mm[j];
            if (!(v->flags & (1u << k)) && x)
                return false;
            if (x < -200000000 || x > 200000000)
                return false;
            if ((v->flags & (1u << k)) && llabs((long long)x - drive->pose.point[j]) > 20000000)
                return false;
        }
    for (unsigned j = 0; j < 3; j++) {
        int32_t x = v->offset.mm[j];
        if (x < -200000 || x > 200000 || (!drive->held && x))
            return false;
    }
    return true;
}

typedef struct {
    ODDrive data;
    uint64_t seen, last_sample;
    uint32_t sequence, lag, frame;
} ODInbox;

/* Validate in full, then install. Duplicate keys and malformed coalesced rows
   cannot update a subset of the controller set. Do not refresh on replay.
   Each receiver has independent sequence and age. w_session and WHeader
   are checked before this function in the common world dispatcher. */
static inline bool od_decode(ODInbox *inbox, int32_t mission, const WHeader *header,
                             const uint8_t *src, size_t size, uint64_t now, uint32_t lag,
                             uint64_t sample) {
    if (!src || !now || !sample || !header->count || header->count > OD_CAP || !header->serial
        || header->unused || size != header->count * OD_WIDTH)
        return false;
    ORMap map = or_map(mission);
    if (!map.count)
        return false;
    int slot[OD_CAP];
    ODDrive rows[OD_CAP];
    uint16_t back[OD_CAP];
    memcpy(back, src + header->count * sizeof(ODRecord), sizeof(*back) * header->count);
    for (unsigned k = 0; k < header->count; k++) {
        if (!back[k] || back[k] >= header->serial)
            return false;
        ODRecord packed;
        memcpy(&packed, src + k * sizeof(packed), sizeof packed);
        if (!od_unpack(map, &packed, rows + k))
            return false;
        const ODDrive *drive = &rows[k];
        int i = w_find(drive->key);
        if (i < 0)
            return false;
        int found = or_seat(map, (unsigned)i);
        if (found < 0 || !od_valid(drive, (unsigned)i)
            || !or_accept(map, (unsigned)i, drive->lane[0].role)
            || !or_accept(map, (unsigned)i, drive->lane[1].role)
            || !or_accept(map, (unsigned)i, drive->held)
            || !or_accept(map, (unsigned)i, drive->aim.trigger))
            return false;
        for (unsigned j = 0; j < k; j++)
            if (slot[j] == found)
                return false;
        slot[k] = found;
    }
    for (unsigned k = 0; k < header->count; k++) {
        ODInbox *r = &inbox[slot[k]];
        if (header->serial <= r->sequence || sample < r->last_sample || rows[k].life < r->data.life)
            continue;
        /* Record even stale serials to reject an older out-of-order delta;
           a late packet cannot extend a previously issued lease. */
        r->sequence = header->serial;
        r->last_sample = sample;
        r->frame = header->serial - back[k];
        r->data = rows[k];
        r->lag = lag;
        r->seen = lag <= OD_LAG ? now : 0;
    }
    return true;
}
#endif
