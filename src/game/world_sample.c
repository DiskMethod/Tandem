/* Read the current world and pilot body without retaining stale observations. */
#include "game/reader.h"
#include <string.h>

enum { PLAYERS = 9, DIR_LIMIT = 0x146 };

typedef struct {
    uintptr_t directory, end, rows, occupants[PLAYERS], physics;
    uint64_t local, handle;
    uint32_t key, slot;
} Slots;

typedef struct {
    uintptr_t roster;
    uint64_t id[PLAYERS];
    uint32_t role[PLAYERS];
} Rows;

static bool span(uintptr_t first, uintptr_t end, unsigned stride, unsigned required) {
    return valid(first) && valid(end) && end >= first && (end - first) % stride == 0
           && (end - first) / stride >= required && (end - first) / stride <= DIR_LIMIT;
}

/* Only count tag occupancy here. In particular a row can survive slot
   loss. Validation of actual associations belongs to candidate_position. */
static enum RosterCount rows_view(TandemRead read, uintptr_t flow, const TandemIdentity *self,
                                  Rows *r) {
    uintptr_t local, root;
    if (!GET(self->actor, 8, local) || !GET(flow, 0xe88, r->roster))
        return ROWS_UNKNOWN;
    unsigned home = 0, guest = 0;
    for (unsigned i = 0; i < PLAYERS; ++i) {
        size_t off = 0x20 + 0x20 * i;
        if (!GET(r->roster, off, r->id[i]))
            return ROWS_UNKNOWN;
        if ((uint32_t)r->id[i] == UINT32_MAX)
            continue;
        if (!GET(r->roster, off + 8, r->role[i]))
            return ROWS_UNKNOWN;
        if (r->role[i] == 0 && r->id[i] == local)
            ++home;
        else if (r->role[i] == 1 && r->id[i] != local)
            ++guest;
        else
            return ROWS_OTHER;
    }
    if (!GET(flow, 0xe88, root) || root != r->roster)
        return ROWS_UNKNOWN;
    if (!home && !guest)
        return ROWS_EMPTY;
    if (home != 1 || guest > 1)
        return ROWS_OTHER;
    return guest ? ROWS_PAIR : ROWS_SOLO;
}

static enum Occupancy slots_view(uintptr_t image, TandemRead read, const TandemIdentity *self,
                                 Slots *s) {
    uintptr_t m = self->manager, bucket = m + 0x6538, verify;
    uint32_t count;
    uint8_t marker;
    if (!GET(image, AC6_CHARS_RVA, verify) || verify != m || !GET(m, 0xa5a0, verify)
        || verify != self->actor || !GET(bucket, 0, verify)
        || verify != image + AC6_PLAYER_BUCKET_TYPE || !GET(bucket, 0x10, count) || count != PLAYERS
        || !GET(bucket, 8, s->key) || s->key > 255 || !GET(m, 0xa588, s->directory)
        || !GET(m, 0xa590, s->end) || !span(s->directory, s->end, 8, s->key + 1)
        || !GET(s->directory, 8 * s->key, verify) || verify != bucket || !GET(bucket, 0x18, s->rows)
        || !GET(s->rows, 0, s->occupants[0]) || s->occupants[0] != self->actor
        || !GET(self->actor, 0x10, verify) || verify != s->rows || !GET(self->actor, 8, s->local)
        || s->local != (UINT64_C(0xffffffff10000000) | (uint64_t)s->key << 20)
        || !GET(self->actor, 0x365, marker))
        return SLOTS_UNKNOWN;
    if (marker & 0x40)
        return SLOTS_RETIRING;
    unsigned occupied = 0;
    for (unsigned i = 1; i < PLAYERS; ++i) {
        if (!GET(s->rows, i * 16, s->occupants[i]))
            return SLOTS_UNKNOWN;
        if (!s->occupants[i])
            continue;
        if (s->occupants[i] == self->actor || !valid(s->occupants[i]))
            return SLOTS_UNKNOWN;
        ++occupied;
        s->slot = i;
    }
    if (occupied == 0)
        return SLOTS_SOLO;
    if (occupied > 1)
        return SLOTS_MULTIPLE;
    uintptr_t actor = s->occupants[s->slot];
    int32_t discarded[3]; /* Never publish an unassociated position. */
    if (!GET(actor, 0x10, verify) || verify != s->rows + s->slot * 16 || !GET(actor, 8, s->handle)
        || s->handle != (s->local | s->slot) || !GET(actor, 0x365, marker))
        return SLOTS_UNKNOWN;
    if (marker & 0x40)
        return SLOTS_RETIRING;
    if (!actor_position(image, read, actor, &s->physics, discarded) || !s->physics
        || s->physics == self->physics)
        return SLOTS_UNKNOWN;
    return SLOTS_PAIR;
}

/* These scratch nodes are allocated per bucket in sorted-directory order,
   not key order and not dense occupancy order. Never walk arbitrary nodes. */
typedef struct {
    uintptr_t directory, dir_end, blocks, end, block;
    uintptr_t head[3], tail[3], actor[2], next[2];
    uint32_t count, ordinal, counter;
} Work;

static bool work_view(TandemRead read, uintptr_t m, const Slots *s, Work *w) {
    if (!GET(m, 0xa5b8, w->counter) || !GET(m, 0xa558, w->count) || !w->count
        || w->count > DIR_LIMIT || !GET(m, 0xa568, w->directory) || !GET(m, 0xa570, w->dir_end)
        || !span(w->directory, w->dir_end, 0x18, w->count) || !GET(m, 0xa778, w->blocks)
        || !GET(m, 0xa780, w->end) || !span(w->blocks, w->end, 8, w->count))
        return false;
    uint32_t lo = 0, hi = w->count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2, key;
        if (!GET(w->directory, mid * 0x18 + 8, key))
            return false;
        if (key < s->key)
            lo = mid + 1;
        else
            hi = mid;
    }
    uintptr_t bucket;
    uint32_t key;
    w->ordinal = lo;
    if (lo == w->count || !GET(w->directory, lo * 0x18, bucket) || bucket != m + 0x6538
        || !GET(w->directory, lo * 0x18 + 8, key) || key != s->key
        || (lo + 1 < w->count && (!GET(w->directory, (lo + 1) * 0x18 + 8, key) || key <= s->key))
        || !GET(w->blocks, lo * 8, w->block) || !valid(w->block))
        return false;
    for (unsigned i = 0; i < 3; ++i) {
        if (!GET(m, 0xa740 + 16 * i, w->head[i]) || !GET(m, 0xa748 + 16 * i, w->tail[i])
            || ((!w->head[i]) != (!w->tail[i]))
            || (w->head[i] && (!valid(w->head[i]) || !valid(w->tail[i]))))
            return false;
    }
    for (unsigned i = 0; i < (s->slot ? 2u : 1u); ++i) {
        uintptr_t node = w->block + (i ? s->slot * 0x18 : 0);
        if (!GET(node, 0, w->actor[i]) || !GET(node, 0x10, w->next[i])
            || w->actor[i] != s->occupants[i ? s->slot : 0]
            || (w->next[i] && (!valid(w->next[i]) || w->next[i] == node)))
            return false;
    }
    uint32_t end;
    return GET(m, 0xa5b8, end) && end == w->counter;
}

static bool endpoints(const Work *w, const Slots *s, WorldSample *result) {
    uintptr_t node[] = {w->block, w->block + s->slot * 0x18};

    enum WorkList list[2] = {0};

    /* An edge into this bucket must refer to a populated, aligned node.
       An unrelated bucket's pointer is never followed. */
    for (unsigned j = 0; j < 3; ++j) {
        uintptr_t links[] = {w->head[j], w->tail[j], w->next[0], w->next[1]};
        for (unsigned k = 0; k < 4; ++k) {
            uintptr_t p = links[k];
            if (p >= w->block && p - w->block < 0x18 * PLAYERS && p != node[0] && p != node[1])
                return false;
        }
        if (!w->head[j])
            continue;
        if (w->head[j] == w->next[0] || w->head[j] == w->next[1])
            return false;
        for (unsigned k = 0; k < j; ++k)
            if (w->head[j] == w->head[k] || w->head[j] == w->tail[k] || w->tail[j] == w->head[k]
                || w->tail[j] == w->tail[k])
                return false;
    }
    if (s->slot && w->next[0] == node[1] && w->next[1] == node[0])
        return false;
    for (unsigned i = 0; i < (s->slot ? 2u : 1u); ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            bool head = w->head[j] == node[i], tail = w->tail[j] == node[i];
            bool edge = s->slot && w->head[j] == node[1 - i] && w->next[1 - i] == node[i];
            if (!head && !tail && !edge)
                continue;
            if (list[i] || tail != (w->next[i] == 0))
                return false;
            list[i] = (enum WorkList)(PASS_MAIN + j);
        }
    }
    if (s->slot && list[0] && list[1] && list[0] != list[1]
        && (w->next[0] == node[1] || w->next[1] == node[0]))
        return false;
    result->primary = list[0];
    result->second = list[1];
    if (list[0] || list[1])
        result->cycle = (uint64_t)w->counter + 1;
    return true;
}

WorldSample world_sample(uintptr_t image, TandemRead read, uintptr_t flow,
                         const TandemIdentity *self, BodyIdentity *out) {
    WorldSample w = {0};
    Slots a, b;
    Rows ra, rb;
    Work first, last;
    /* Equal snapshots compare only integral fields and zeroed padding. */
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    memset(&ra, 0, sizeof(ra));
    memset(&rb, 0, sizeof(rb));
    memset(&first, 0, sizeof(first));
    memset(&last, 0, sizeof(last));
    enum Occupancy slots = slots_view(image, read, self, &a);
    enum RosterCount rows = rows_view(read, flow, self, &ra);
    bool stable_work =
        (slots == SLOTS_PAIR || slots == SLOTS_SOLO) && work_view(read, self->manager, &a, &first)
        && work_view(read, self->manager, &a, &last) && !memcmp(&first, &last, sizeof(first));
    uintptr_t root;
    if (rows == rows_view(read, flow, self, &rb) && !memcmp(&ra, &rb, sizeof(ra))
        && GET(image, AC6_FLOW_RVA, root) && root == flow)
        w.roster = rows;
    if (slots != slots_view(image, read, self, &b) || memcmp(&a, &b, sizeof(a)))
        return w;
    w.slots = slots;
    if (slots == SLOTS_PAIR)
        *out = (BodyIdentity){a.rows, a.occupants[a.slot], a.physics, a.handle};
    /* Block release can clear the pointer without changing the counter. */
    uintptr_t current, block;
    uint32_t counter;
    if (stable_work && GET(self->manager, 0xa778, current) && current == first.blocks
        && GET(current, first.ordinal * 8, block) && block == first.block
        && GET(self->manager, 0xa5b8, counter) && counter == first.counter)
        endpoints(&first, &a, &w);
    return w;
}
