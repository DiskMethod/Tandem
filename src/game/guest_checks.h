#ifndef TANDEM_GUEST_ENTRY_CHECK_H
#define TANDEM_GUEST_ENTRY_CHECK_H
#include "game/state.h"

/* Fixed result categories only. Never record addresses, code, IDs, or
   memory dumps. A preflight observation conveys no permission to dispatch. */
enum Comparison { NOT_READ, MATCHED, DIFFERENT };

enum { GUEST_ENTRY_COUNT = 12 };

typedef struct {
    uint32_t unreadable, changed;
    enum Comparison image;
} GuestEntryCheck;

#endif
