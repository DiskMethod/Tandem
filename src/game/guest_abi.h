#ifndef TANDEM_GUEST_ABI_H
#define TANDEM_GUEST_ABI_H
/* Local game structures used to construct the second pilot. */
#include "game/seat_binding.h"

typedef struct {
    uint32_t id, pad;
    uintptr_t row;
    uint32_t version, tail;
} AssemblyRow;

typedef struct {
    uint32_t number, kind;
    uintptr_t profile;
    uint64_t key;
    uintptr_t settings;
    uint32_t extra[8];
} PlayerArgs;

typedef struct {
    uintptr_t refs[2];
    uint64_t key;
    uintptr_t type, text, length;
    uint32_t extra, flags;
    uint16_t inline_text[68];
    uintptr_t retained[2];
} LocalInfo;

_Static_assert(sizeof(uintptr_t) == 8 && sizeof(AssemblyRow) == 24
                   && offsetof(AssemblyRow, row) == 8,
               "x64 PARAM record required");
_Static_assert(sizeof(PlayerArgs) == 64 && offsetof(PlayerArgs, settings) == 0x18,
               "constructor ABI");
_Static_assert(sizeof(LocalInfo) == 0xd0 && offsetof(LocalInfo, type) == 0x18
                   && offsetof(LocalInfo, inline_text) == 0x38
                   && offsetof(LocalInfo, retained) == 0xc0,
               "local player info ABI");

/* The Windows implementation binds only fixed routines from the verified
   image. The only other implementation belongs to the offline test binary. */
typedef struct {
    void (*lookup)(AssemblyRow *, uint32_t);
    int32_t (*first_free)(void);
    bool (*reserve)(const GuestSeat *);
    uintptr_t (*record)(uint32_t);
    void (*equip)(uintptr_t, uintptr_t, const AssemblyRow *, uint8_t);
    void (*adjust)(uintptr_t, uintptr_t, const AssemblyRow *);
    bool (*number_one)(const GuestSeat *);
    PlayerArgs *(*describe)(PlayerArgs *, uintptr_t, const uint64_t *);
    uintptr_t (*place)(uintptr_t, const PlayerArgs *, const LocalInfo *, const uint32_t *, uint8_t);
    void (*release)(uint32_t);
    void (*position_guest)(uintptr_t, const float *);
    void (*ground_state)(uintptr_t, int32_t, const float *);
} GuestABI;

bool guest_bind(uintptr_t image, TandemRead read, GuestABI *out);
#endif
