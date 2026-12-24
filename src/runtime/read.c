#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>
#include "runtime/read.h"

/* Re-reading graph cells is intentional: the retail owner can be torn
   down between a list scan and the matching lookup. Don't cache pages
   or time-based permissions. The Win64 exception scope contains only
   copies of known-length local fields, never AC6 or graphics calls. */
__declspec(noinline) bool campaign_read(uintptr_t location, void *out, size_t n) {
    const uintptr_t ceiling = UINT64_C(0x800000000000);
    if (location < 65536 || location >= ceiling || !out || n == 0 || n > ceiling - location
        || n > (8u << 20))
        return false;
    __try {
        const void *p = (const void *)location;
        switch (n) {
            case 1:
                memcpy(out, p, 1);
                break;
            case 2:
                memcpy(out, p, 2);
                break;
            case 4:
                memcpy(out, p, 4);
                break;
            case 8:
                memcpy(out, p, 8);
                break;
            case 12:
                memcpy(out, p, 12);
                break;
            case 16:
                memcpy(out, p, 16);
                break;
            default:
                memcpy(out, p, n);
                break;
        }
        return true;
    } __except ((GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION
                 || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR)
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        return false;
    }
}

bool campaign_can_read(void) {
    /* A compiler accepting __try can still discard the exception range
       around inline scalar loads. Require an actual Windows exception
       handler on this exact function, otherwise use the OS reader. */
    DWORD64 base = 0;
    PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry((DWORD64)(uintptr_t)campaign_read, &base, NULL);
    if (!fn || !base || !fn->UnwindData || (fn->UnwindData & 3))
        return false;
    const uint8_t *unwind = (const uint8_t *)(uintptr_t)(base + fn->UnwindData);
    if (!((unwind[0] >> 3) & UNW_FLAG_EHANDLER))
        return false;
    uint64_t seed = 0x127d3903815e38ULL, confirm = 0;
    return campaign_read((uintptr_t)&seed, &confirm, 8) && confirm == seed;
}
