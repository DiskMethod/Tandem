#ifndef TANDEM_AC6_REGISTRY_H
#define TANDEM_AC6_REGISTRY_H
#include "game/character.h"

/* Resolve a single map bucket, never a party or network handle. The ordinary key is (number, 0,
 * -1). Direct and group lookups use different indices. A slot can be empty; revalidate its occupant
 * separately. */
typedef struct {
    uintptr_t left, parent, right;
    uint8_t color, nil, pad[6];
    uint32_t number, owner;
    int16_t qualifier;
    uint8_t gap[6];
    uintptr_t slot;
} Ac6Node;

typedef struct {
    uintptr_t sentinel;
    uint64_t count;
} Ac6Index;

typedef struct {
    uintptr_t address, parent;
} Ac6Edge;

typedef enum { AC6_UNKNOWN, AC6_MISSING, AC6_REPEATED, AC6_REGISTERED } Ac6Status;

typedef enum { AC6_DIRECT, AC6_GROUP } Ac6Lane;

typedef struct {
    uintptr_t node, slot; /* Tokens for this comparison only. Never dereference later. */
    Ac6Status status;
} Ac6Registration;

_Static_assert(sizeof(Ac6Node) == 0x38 && offsetof(Ac6Node, number) == 0x20
                   && offsetof(Ac6Node, qualifier) == 0x28 && offsetof(Ac6Node, slot) == 0x30,
               "local registration node");

static inline int ac6_compare(const Ac6Node *row, uint32_t number) {
    if (row->number != number)
        return row->number < number ? -1 : 1;
    if (row->owner)
        return 1;
    return row->qualifier == -1 ? 0 : row->qualifier < -1 ? -1 : 1;
}

static inline bool ac6_address(uintptr_t p) {
    return valid(p) && !(p & 7u);
}

/* Never collapse a group into its first entry. A group query requires a
   specific slot; a direct query returns the registered slot, if any.
   Traverse only possible branches, require exactly one match. The tree
   has at most eight memberships per seat in the supported map format.
   Empty, incomplete and ambiguous answers grant no authority. */
static inline Ac6Registration ac6_registration(TandemRead read, uintptr_t bucket, uint32_t number,
                                               Ac6Lane lane, uintptr_t member) {
    const Ac6Registration unknown = {0};
    Ac6Index t, again;
    unsigned offset = lane == AC6_DIRECT ? 0x30 : 0x48;
    unsigned limit = lane == AC6_DIRECT ? AC6_ACTOR_SEATS : 8 * AC6_ACTOR_SEATS;
    if (!read || !ac6_address(bucket) || !number || number == UINT32_MAX
        || (lane != AC6_GROUP && lane != AC6_DIRECT)
        || (lane == AC6_GROUP ? !ac6_address(member) : member != 0) || !GET(bucket, offset, t)
        || !ac6_address(t.sentinel) || t.count > limit)
        return unknown;

    struct {
        uintptr_t left, root, right;
        uint8_t color, nil;
    } head;

    if (!GET(t.sentinel, 0, head) || head.nil != 1 || (head.root == t.sentinel) != (t.count == 0))
        return unknown;
    Ac6Edge todo[32] = {{head.root, t.sentinel}};
    Ac6Registration hit = {.status = AC6_MISSING};
    unsigned left = t.count ? 1 : 0, visited = 0;
    while (left) {
        Ac6Edge e = todo[--left];
        Ac6Node row;
        if (++visited > t.count || !ac6_address(e.address) || !GET(e.address, 0, row) || row.nil
            || row.parent != e.parent || row.color > 1
            || (row.left == row.right && row.left != t.sentinel))
            return unknown;
        int cmp = ac6_compare(&row, number);
        if (!cmp && (lane == AC6_DIRECT || row.slot == member)) {
            if (!ac6_address(row.slot))
                return unknown;
            if (hit.status != AC6_MISSING)
                hit = (Ac6Registration){.status = AC6_REPEATED};
            else
                hit = (Ac6Registration){e.address, row.slot, AC6_REGISTERED};
        }
        if (cmp <= 0 && row.right != t.sentinel) {
            if (left == sizeof(todo) / sizeof(*todo))
                return unknown;
            todo[left++] = (Ac6Edge){row.right, e.address};
        }
        if (cmp >= 0 && row.left != t.sentinel) {
            if (left == sizeof(todo) / sizeof(*todo))
                return unknown;
            todo[left++] = (Ac6Edge){row.left, e.address};
        }
    }
    Ac6Node confirm;
    uintptr_t root;
    if ((hit.node
         && (!GET(hit.node, 0, confirm) || confirm.nil || confirm.slot != hit.slot
             || ac6_compare(&confirm, number)))
        || !GET(t.sentinel, 8, root) || root != head.root || !GET(bucket, offset, again)
        || t.sentinel != again.sentinel || t.count != again.count)
        return unknown;
    return hit;
}
#endif
