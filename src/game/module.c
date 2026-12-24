/* Windows x64 module entry. Verify the local installation on the worker; only game callbacks may
 * call gameplay functions. */
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "game/state.h"
#include "content/gameplay.h"
#include "game/gait.h"

static volatile LONG initialized;
static WCHAR log_path[32768], game_path[32768];
static const char image_sha[] = "e003771e5548bca91882c1d7dfe2df3de97cee05c2c989d0c0e34b036ea610d6";
static const char regulation_sha[] =
    "1ee3d3451bd524f571f606b5e3f869c230f7a14b17392e97d507ad9403013fa7";

static bool match_file(const WCHAR *path, const char *expected) {
    HANDLE input =
        CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (input == INVALID_HANDLE_VALUE)
        return false;
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    BYTE digest[32], buf[65536];
    bool valid = false;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0
        || BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) < 0)
        goto done;
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(input, buf, sizeof(buf), &n, NULL))
            goto done;
        if (!n)
            break;
        if (BCryptHashData(hash, buf, n, 0) < 0)
            goto done;
    }
    if (BCryptFinishHash(hash, digest, sizeof(digest), 0) < 0)
        goto done;
    const char digits[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(digest); i++) {
        if (expected[i * 2] != digits[digest[i] >> 4]
            || expected[i * 2 + 1] != digits[digest[i] & 15])
            goto done;
    }
    valid = true;
done:
    if (hash)
        BCryptDestroyHash(hash);
    if (algorithm)
        BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(input);
    return valid;
}

static bool read_self(uintptr_t address, void *dst, size_t bytes) {
    SIZE_T got = 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void *)address, dst, bytes, &got)
           && got == bytes;
}

/* ME3 can already be serving the selected package when the worker
   checks this path. Older loaders expose the original disk file here.
   Only these known inputs may proceed to the live table check. */
static bool regulation_matches(const WCHAR *path) {
#if TD_GAMEPLAY == 1
    if (match_file(path, "ba5b3edd57607ad4021c12281f6fc205aae207008baf0a069e9d85ae5f0aed8a"))
        return true;
#elif TD_GAMEPLAY == 2
    if (match_file(path, "382f43c2b0b90180629ed8e47a2fdb425afc912fb35768ef0cb8f0bbb46e0399"))
        return true;
#endif
    return match_file(path, regulation_sha);
}

static bool replace_name(WCHAR *path, const WCHAR *file) {
    WCHAR *name = wcsrchr(path, L'\\');
    if (!name || (size_t)(name - path) + 2 + wcslen(file) > 32768)
        return false;
    wcscpy(name + 1, file);
    return true;
}

static DWORD WINAPI sample(LPVOID param) {
    HANDLE log = (HANDLE)param;
    const char *problem = NULL;
    if (!match_file(game_path, image_sha))
        problem = "exe-mismatch-or-unreadable";
    else if (!replace_name(game_path, L"regulation.bin") || !regulation_matches(game_path))
        problem = "regulation-mismatch-or-unreadable";
    char line[1536];
    DWORD wrote;
    if (problem) {
        int size = snprintf(line, sizeof(line), "{\"schema\":1,\"error\":\"%s\"}\n", problem);
        WriteFile(log, line, (DWORD)size, &wrote, NULL);
        CloseHandle(log);
        return 1;
    }

    uintptr_t image = (uintptr_t)GetModuleHandleW(NULL);
    extern void campaign_run(uintptr_t, TandemRead, HANDLE);
    TandemRead local = read_self;
#ifdef TANDEM_GUARDED_COPY
    extern bool campaign_can_read(void);
    extern bool campaign_read(uintptr_t, void *, size_t);
    if (campaign_can_read())
        local = campaign_read;
#endif
    campaign_run(image, local, log);
    CloseHandle(log);
    return 0;
}

__declspec(dllexport) bool __cdecl tandem_init(void) {
    LONG status = InterlockedCompareExchange(&initialized, 1, 0);
    if (status != 0)
        return status == 2;
    HMODULE self;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            (LPCWSTR)&initialized, &self))
        return false;
    DWORD a = GetModuleFileNameW(self, log_path, 32768);
    DWORD b = GetModuleFileNameW(NULL, game_path, 32768);
    if (!a || !b || a >= 32768 || b >= 32768 || !replace_name(log_path, L"tandem-events.ndjson"))
        return false;
    HANDLE log = CreateFileW(log_path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    if (log == INVALID_HANDLE_VALUE)
        return false;
    HANDLE thread = CreateThread(NULL, 0, sample, log, 0, NULL);
    if (!thread) {
        CloseHandle(log);
        return false;
    }
    CloseHandle(thread);
    InterlockedExchange(&initialized, 2);
    return true;
}
