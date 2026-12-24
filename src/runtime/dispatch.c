#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "runtime/dispatch.h"

static SRWLOCK edits = SRWLOCK_INIT;

/* The pinned executable maps .data as write-copy on Proton and as
   read/write after the first store on Windows. The runtime protection
   label can include execute even though the PE section is data. Check
   the actual PE section and the exact table/entry, not a permissive
   page mask. There is no store to executable instructions. */
static bool registered(uint32_t slot, uint32_t method) {
    static const uint32_t entries[][2] = {
        {0x38342d0, 0x949110},  {0x37dcbe8, 0x71b2f0},  {0x37db830, 0x714ed0},
        {0x37dcbd8, 0x71bcf0},  {0x3833c88, 0x94b1a0},  {0x3833c80, 0x94b190},
        {0x38a9f70, 0xb6c330},  {0x38a9920, 0xb73040},  {0x38a9928, 0xb73090},
        {0x4f2f380, 0x1707510}, {0x4e09f20, 0x6f1980},  {0x4e17d60, 0x11ed480},
        {0x4e17d90, 0x11ed250}, {0x4e19c10, 0x126e930}, {0x4e1a088, 0x127d390},
        {0x4e14a20, 0xc66010},  {0x3a5cf58, 0x126c0a0}, {0x4f2edf0, 0x16f3310},
        {0x4f2edc0, 0x16f3920}, {0x39c4da8, 0x1029980}, {0x3e3b498, 0x22dbb60},
        {0x3815e38, 0x86fa60},  {0x3816560, 0x8889c0},  {0x38a9a90, 0x740cf0},
        {0x38755f0, 0xa7df40},  {0x387bf28, 0xa93f20},  {0x3877548, 0xa84fd0},
        {0x3878b38, 0xa89d60},  {0x387c1a8, 0xa94710},  {0x3b84110, 0x179f7d0},
        {0x3b82e18, 0x1799fe0}, {0x39c4e08, 0xd3dde0},  {0x3905d98, 0xd3e480},
        {0x3920748, 0xd3e480},  {0x37e06d8, 0x721480},  {0x37aa470, 0x5e3be0},
        {0x39c2498, 0x1020760}, {0x39c2570, 0x1021560}, {0x3871ab8, 0xa64ea0},
        {0x390c110, 0xd56c60},  {0x39c4ef0, 0x102a670}, {0x3879f08, 0xa8d520},
        {0x3876728, 0xa81f80},  {0x3875ea0, 0xa801b0},  {0x3878e58, 0xa8a880},
        {0x3876348, 0xa81410},  {0x3876520, 0xa819d0},  {0x3875f88, 0xa807e0},
        {0x387a8e8, 0xa8f1f0},  {0x387b960, 0xa92ab0},  {0x387b3c8, 0xa91a40},
        {0x3877030, 0xa83e80},  {0x387cfd8, 0xa97be0},  {0x3875d20, 0xa7fb70},
        {0x3833ce8, 0x756930},  {0x381c2e8, 0x8a8030},  {0x381c2e0, 0x8a80f0},
        {0x3834028, 0x9481e0},  {0x38a9cc8, 0xb684d0},  {0x3834018, 0x947190},
        {0x38a9cb8, 0xb65710},  {0x37aa648, 0x5e1730},  {0x37af178, 0x60aa70},
        {0x38a99c8, 0xb71850},  {0x37db840, 0x714e20},  {0x37db978, 0x713fa0},
        {0x37db980, 0x713fb0},  {0x38f2e70, 0xcd1a20},  {0x390c2c0, 0xd56dd0},
        {0x3918388, 0xd86060},  {0x3905d00, 0xd3c550},  {0x39206b0, 0xd9b670},
        {0x3905d18, 0xd3dee0},  {0x39206c8, 0xd3dee0},  {0x3905dc8, 0xd3dd80},
        {0x3920778, 0xd3dd80},  {0x3905dd0, 0xd3c5c0},  {0x3920780, 0xd3c5c0},
        {0x3905df8, 0xd3dde0},  {0x39207a8, 0xd3dde0},  {0x3905d08, 0xd3e330},
        {0x39206b8, 0xd9c670},  {0x39c0b98, 0x101b8b0}, {0x39f1818, 0x10bfeb0},
        {0x39b16a8, 0xfe45a0}};
    for (unsigned i = 0; i < sizeof(entries) / sizeof(entries[0]); i++)
        if (entries[i][0] == slot && entries[i][1] == method)
            return true;
    return false;
}

static bool section(uintptr_t image, uint32_t slot) {
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)image;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 64 || dos->e_lfanew > 2048)
        return false;
    const IMAGE_NT_HEADERS64 *nt = (const IMAGE_NT_HEADERS64 *)(image + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64
        || nt->FileHeader.NumberOfSections < 3 || nt->FileHeader.NumberOfSections > 32)
        return false;
    const IMAGE_SECTION_HEADER *p = IMAGE_FIRST_SECTION(nt);
    for (unsigned j = 1; j <= 2; j++) {
        const IMAGE_SECTION_HEADER *s = &p[j];
        if (s->VirtualAddress != (j == 1 ? 0x3704000u : 0x4caa000u)
            || (s->Characteristics & (IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE))
            || !(s->Characteristics & IMAGE_SCN_CNT_INITIALIZED_DATA))
            return false;
        if (slot >= s->VirtualAddress && slot + 8 <= s->VirtualAddress + s->Misc.VirtualSize)
            return true;
    }
    return false;
}

static bool exchange(uintptr_t image, uint32_t slot, uint32_t original, void *local, bool install) {
    if (!local || image != (uintptr_t)GetModuleHandleW(NULL) || slot % 8
        || !registered(slot, original) || !section(image, slot) || original < 0x1000
        || original > 0x3700000)
        return false;
    void *volatile *p = (void *volatile *)(image + slot);
    MEMORY_BASIC_INFORMATION data, target, plugin;
    if (VirtualQuery((void *)p, &data, sizeof(data)) != sizeof(data)
        || VirtualQuery((void *)(image + original), &target, sizeof(target)) != sizeof(target)
        || VirtualQuery(local, &plugin, sizeof(plugin)) != sizeof(plugin)
        || data.State != MEM_COMMIT || target.State != MEM_COMMIT || plugin.State != MEM_COMMIT
        || data.AllocationBase != (void *)image || target.AllocationBase != (void *)image
        || plugin.AllocationBase == (void *)image || data.Type != MEM_IMAGE
        || (data.Protect != PAGE_READONLY && data.Protect != PAGE_READWRITE
            && data.Protect != PAGE_WRITECOPY && data.Protect != PAGE_EXECUTE_READ
            && !(data.AllocationProtect == PAGE_EXECUTE_WRITECOPY
                 && (data.Protect == PAGE_EXECUTE_READWRITE
                     || data.Protect == PAGE_EXECUTE_WRITECOPY)))
        || !(target.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY | PAGE_EXECUTE_READWRITE))
        || !(plugin.Protect
             & (PAGE_EXECUTE_READ | PAGE_EXECUTE_WRITECOPY | PAGE_EXECUTE_READWRITE)))
        return false;
    void *before = install ? (void *)(image + original) : local;
    void *after = install ? local : (void *)(image + original);
    if (*p != before)
        return false;
    DWORD old = 0;
    if ((data.Protect == PAGE_READONLY || data.Protect == PAGE_EXECUTE_READ)
        && !VirtualProtect((void *)p, sizeof(*p), PAGE_READWRITE, &old))
        return false;
    bool ok = InterlockedCompareExchangePointer(p, after, before) == before;
    if (old) {
        DWORD ignored;
        if (!VirtualProtect((void *)p, sizeof(*p), old, &ignored)) {
            if (ok)
                InterlockedCompareExchangePointer(p, before, after);
            VirtualProtect((void *)p, sizeof(*p), old, &ignored);
            return false;
        }
    }
    return ok;
}

bool campaign_slot(uintptr_t image, uint32_t slot, uint32_t original, void *local, bool install) {
    AcquireSRWLockExclusive(&edits);
    bool changed = exchange(image, slot, original, local, install);
    ReleaseSRWLockExclusive(&edits);
    return changed;
}
