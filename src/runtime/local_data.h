#ifndef TANDEM_LOCAL_DATA_H
#define TANDEM_LOCAL_DATA_H
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>
#include <stdbool.h>

/* Caller must still prove the live owner and field. Proton can describe
   initialized executable *data* as WRITECOPY even after a local store.
   No change of page protection. Never accept code or a guarded page. */
static inline bool campaign_local_data(uintptr_t p, size_t n) {
    MEMORY_BASIC_INFORMATION m;
    if (p < 65536 || !n || n > UINTPTR_MAX - p
        || VirtualQuery((const void *)p, &m, sizeof m) != sizeof m || m.State != MEM_COMMIT
        || (m.Protect != PAGE_READWRITE && !(m.Protect == PAGE_WRITECOPY && m.Type == MEM_IMAGE)))
        return false;
    uintptr_t start = (uintptr_t)m.BaseAddress;
    return start <= p && n <= m.RegionSize && p - start <= m.RegionSize - n;
}
#endif
#endif
