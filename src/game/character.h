#ifndef TANDEM_AC6_CHARACTER_H
#define TANDEM_AC6_CHARACTER_H

#include "game/reader.h"
#include "content/overhauls/common/layout.h"
#include <stddef.h>

/* Read-only AC6 adapter, PC 1.9. No story, transport, campaign, protected
   lease or player policy. A registration names a physical slot. A handle
   identifies its current occupant. Neither says the body is simulated. */
enum { AC6_ACTOR_LOOKUP = 0xaf80d0, AC6_ACTOR_SEATS = TD_MAP_SEATS };

typedef uintptr_t (*Ac6Lookup)(const uint32_t *, uintptr_t, uint32_t *);

typedef struct {
    uintptr_t table;
    uint64_t id;
    uintptr_t slot;
} Ac6Head;

typedef struct {
    uintptr_t actor;
    uint8_t status, want, flags, pad[5];
} Ac6Slot;

_Static_assert(sizeof(Ac6Slot) == 16 && offsetof(Ac6Slot, flags) == 10 && sizeof(Ac6Head) == 24,
               "AC6 character directory");

typedef enum {
    AC6_UNCERTAIN,
    AC6_VACANT,
    AC6_DORMANT,
    AC6_PRELOADED,
    AC6_ARRIVING,
    AC6_LEAVING,
    AC6_DISABLED,
    AC6_RESIDENT
} Ac6Residency;

/* Requested and actual residency are separate. Only state four is fully resident; it proves neither
 * visibility nor AI activity. */
static inline Ac6Residency ac6_residency(const Ac6Slot *s) {
    if (!s || s->status > 5 || s->want > 5 || (s->actor && !valid(s->actor)))
        return AC6_UNCERTAIN;
    if (!s->actor)
        return s->want == 2 || s->want == 4 ? AC6_ARRIVING : AC6_VACANT;
    if (s->want & 1)
        return AC6_UNCERTAIN;
    if (s->status == 5 || s->want < s->status)
        return AC6_LEAVING;
    if (s->want != s->status)
        return AC6_ARRIVING;
    if (!s->status)
        return AC6_DORMANT;
    if (s->status == 2)
        return AC6_PRELOADED;
    return s->flags & 3 ? AC6_DISABLED : AC6_RESIDENT;
}

static inline bool ac6_streamable(const Ac6Slot *s) {
    Ac6Residency state = ac6_residency(s);
    return state == AC6_DORMANT || state == AC6_PRELOADED;
}

static inline bool ac6_simulating(const Ac6Slot *s, int32_t ap, uint8_t ended, uint8_t retiring) {
    return ap > 0 && !(ended & 0x27) && !(retiring & 0x40) && ac6_residency(s) == AC6_RESIDENT;
}

/* +366 notification, +365 removal and zero AP are different signals.
   Even a confirmed local ending is not a controller or mission result. */
static inline bool ac6_ending(int32_t ap, uint8_t ended) {
    return ap == 0 && (ended & 7);
}

static inline bool ac6_group_operand(uint32_t number) {
    uint32_t local = number % 10000u;
    return local >= 5000 && local < 8000;
}

static inline bool ac6_ordinary_key(const uint32_t *key) {
    return key && key[0] && !key[1] && key[2] == UINT16_MAX;
}

static inline bool ac6_same_actor(TandemRead read, uintptr_t actor, uintptr_t slot, uint64_t id) {
    Ac6Head head;
    uintptr_t current;
    return read && id && (uint32_t)id != UINT32_MAX && valid(slot) && GET(actor, 0, head)
           && head.slot == slot && head.id == id && GET(slot, 0, current) && current == actor;
}

/* Caller supplies an already verified build and an engine-thread lookup.
   No cached addresses, remote input, fallback actor or memory writes. */
static inline bool ac6_named_actor(TandemRead read, Ac6Lookup lookup, const uint32_t *key,
                                   uintptr_t actor, uintptr_t slot, uint64_t id) {
    return lookup && ac6_ordinary_key(key) && valid(actor) && valid(slot)
           && lookup(key, 0, NULL) == actor && ac6_same_actor(read, actor, slot, id);
}
#endif
