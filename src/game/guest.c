/* Local AC6 guest assembly and seat operations. This does not manage network sessions. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "game/guest_abi.h"
#include "game/reader.h"
#include "game/guest_checks.h"
#include <string.h>

/* Only an exact zero-to-one claim can detect a racing owner. Require the adjacent state to be
 * clear. Never repair or overwrite a conflicting slot. */
static bool writable(uintptr_t address, size_t length) {
    MEMORY_BASIC_INFORMATION region;
    return VirtualQuery((const void *)address, &region, sizeof(region)) == sizeof(region)
           && region.State == MEM_COMMIT && region.Protect == PAGE_READWRITE
           && address + length <= (uintptr_t)region.BaseAddress + region.RegionSize;
}

static bool claim_first(const GuestSeat *seat) {
    if (!writable(seat->flags, 16) || !writable(seat->slot, GUEST_STRIDE))
        return false;
    uint8_t expected = 0;
    return __atomic_compare_exchange_n((uint8_t *)(seat->flags + seat->index), &expected, 1, false,
                                       __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

static bool number_one(const GuestSeat *seat) {
    return writable(seat->slot, GUEST_STRIDE)
           && InterlockedCompareExchange((volatile LONG *)(seat->slot + 8), 1, -1) == -1;
}

/* The initializer checks the files on disk. Also verify the loaded entries before binding. */
static const struct {
    uint32_t rva;
    uint64_t a, b;
} starts[] = {{GUEST_STEP_UPDATE, 0xc74830ec83485740ULL, 0x48fffffffe282444ULL},
              {0x47c7b0, 0x3304987251058b48ULL, 0x90c18b18508b48c9ULL},
              {0x47ecc0, 0x058b4821770ff983ULL, 0x48d1634804984d3cULL},
              {0x47c9a0, 0xc1634816770ff983ULL, 0x48049870590d8b48ULL},
              {0x1595940, 0xc74840ec83485641ULL, 0x48fffffffe202444ULL},
              {0x480380, 0x5541544157565540ULL, 0x246c8d4857415641ULL},
              {0x480250, 0x000124840fd28548ULL, 0x50ec834857565500ULL},
              {0x759bd0, 0x6c894808245c8948ULL, 0x5718247489481024ULL},
              {0x127d7e0, 0xec83485756555340ULL, 0x03b22760058b4878ULL},
              {0x47c380, 0x770ff98328ec8348ULL, 0x04987678058b4854ULL},
              {0x745960, 0x8b4820ec83485340ULL, 0x00000080898b48d9ULL},
              {0x7eac80, 0x74894808245c8948ULL, 0x4920ec8348571024ULL}};

static void guest_check_entries(uintptr_t image, TandemRead read, GuestEntryCheck *result) {
    _Static_assert(sizeof(starts) / sizeof(*starts) == GUEST_ENTRY_COUNT, "signature labels");
    uintptr_t expected_image = (uintptr_t)GetModuleHandleW(NULL);
    if (image != expected_image) {
        result->image = DIFFERENT;
        return;
    }
    result->image = MATCHED;
    for (unsigned i = 0; i < GUEST_ENTRY_COUNT; ++i) {
        uint64_t pair[2];
        if (!GET(image, starts[i].rva, pair))
            result->unreadable |= 1u << i;
        else if (pair[0] != starts[i].a || pair[1] != starts[i].b)
            result->changed |= 1u << i;
    }
}

bool guest_bind(uintptr_t image, TandemRead read, GuestABI *out) {
    GuestEntryCheck guard = {0};
    guest_check_entries(image, read, &guard);
    if (guard.image != MATCHED || guard.unreadable || guard.changed)
        return false;
    *out = (GuestABI){
        .lookup = (void (*)(AssemblyRow *, uint32_t))(image + 0x1595940),
        .first_free = (int32_t (*)(void))(image + 0x47c7b0),
        .reserve = claim_first,
        .record = (uintptr_t (*)(uint32_t))(image + 0x47c9a0),
        .equip = (void (*)(uintptr_t, uintptr_t, const AssemblyRow *, uint8_t))(image + 0x480380),
        .adjust = (void (*)(uintptr_t, uintptr_t, const AssemblyRow *))(image + 0x480250),
        .number_one = number_one,
        .describe = (PlayerArgs * (*)(PlayerArgs *, uintptr_t, const uint64_t *))(image + 0x759bd0),
        .place = (uintptr_t (*)(uintptr_t, const PlayerArgs *, const LocalInfo *, const uint32_t *,
                                uint8_t))(image + 0x127d7e0),
        .release = (void (*)(uint32_t))(image + 0x47c380),
        .position_guest = (void (*)(uintptr_t, const float *))(image + 0x745960),
        .ground_state = (void (*)(uintptr_t, int32_t, const float *))(image + 0x7eac80)};
    return true;
}
