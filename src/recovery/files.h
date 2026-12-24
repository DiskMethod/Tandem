#ifndef TANDEM_POINTS_FILES_H
#define TANDEM_POINTS_FILES_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <wchar.h>
#include "recovery/protocol.h"

enum { POINT_PATH = 4096 };

typedef struct {
    wchar_t root[POINT_PATH], read[POINT_PATH], write[POINT_PATH];
    PointID key;
    uint64_t user, peer;
    uint8_t owner[32], partner[32];
    bool ready;
} PointFiles;

static bool point_path(wchar_t dst[POINT_PATH], const wchar_t *root, const wchar_t *name) {
    size_t len = wcslen(root);
    if (!len || len + wcslen(name) + 2 > POINT_PATH)
        return false;
    wcscpy(dst, root);
    dst[len] = L'\\';
    wcscpy(dst + len + 1, name);
    return true;
}

static bool point_read(const wchar_t *path, void *buf, DWORD size) {
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES
        || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return false;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    LARGE_INTEGER length;
    bool ok = GetFileSizeEx(h, &length) && length.QuadPart == size
              && ReadFile(h, buf, size, &n, NULL) && n == size;
    CloseHandle(h);
    return ok;
}

static bool point_open(PointFiles *d) {
    HMODULE self;
    wchar_t beacon[POINT_PATH];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)&point_open, &self))
        return false;
    DWORD n = GetModuleFileNameW(self, d->root, POINT_PATH);
    if (!n || n >= POINT_PATH)
        return false;
    wchar_t *cut = wcsrchr(d->root, L'\\');
    if (!cut)
        return false;
    *cut = 0;
    cut = wcsrchr(d->root, L'\\');
    return cut && !_wcsicmp(cut + 1, L"Tandem Files") && point_path(beacon, d->root, L".duo-run")
           && point_path(d->read, d->root, L".duo-display")
           && point_path(d->write, d->root, L".duo-local")
           && point_read(beacon, &d->key, sizeof d->key) && !point_empty(d->key);
}

static bool point_hash(const void *data, DWORD size, uint8_t out[32]) {
    BCRYPT_ALG_HANDLE algo = NULL;
    BCRYPT_HASH_HANDLE job = NULL;
    if (BCryptOpenAlgorithmProvider(&algo, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
        return false;
    bool ok = BCryptCreateHash(algo, &job, NULL, 0, NULL, 0, 0) >= 0
              && BCryptHashData(job, (PUCHAR)data, size, 0) >= 0
              && BCryptFinishHash(job, out, 32, 0) >= 0;
    if (job)
        BCryptDestroyHash(job);
    BCryptCloseAlgorithmProvider(algo, 0);
    return ok;
}

static bool point_account(PointFiles *d, uint64_t local, uint64_t peer) {
    if (!local || !peer || local == peer || point_empty(d->key))
        return false;
    if (d->user == local && d->peer == peer)
        return true;
    char input[88];
    memcpy(input, &d->key, 16);
    bool ok = snprintf(input + 16, sizeof input - 16, "%llu", (unsigned long long)local) == 17
              && point_hash(input, 33, d->owner)
              && snprintf(input, sizeof input, "duo-pair-v1:%llu:%llu", (unsigned long long)local,
                          (unsigned long long)peer)
                     == 47
              && point_hash(input, 47, d->partner);
    SecureZeroMemory(input, sizeof input);
    d->peer = ok ? peer : 0;
    d->user = ok ? local : 0;
    return ok;
}

/* Never reopen an existing staging file with truncation. A reader that
   still has the previous sample open can simply retry the next one. */
static inline bool mailbox_write(const PointFiles *d, const void *request, DWORD size,
                                 uint64_t serial) {
    wchar_t tmp[POINT_PATH], name[80];
    DWORD attr = GetFileAttributesW(d->write);
    if (attr != INVALID_FILE_ATTRIBUTES
        && (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return false;
    if (swprintf(name, 80, L".duo-stage-%lu-%llu", (unsigned long)GetCurrentProcessId(),
                 (unsigned long long)serial)
            <= 0
        || !point_path(tmp, d->root, name))
        return false;
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    bool ok = WriteFile(h, request, size, &n, NULL) && n == size;
    CloseHandle(h);
    if (ok && MoveFileExW(tmp, d->write, MOVEFILE_REPLACE_EXISTING))
        return true;
    DeleteFileW(tmp);
    return false;
}

static inline bool point_write_request(const PointFiles *d, const PointRequest *request) {
    return mailbox_write(d, request, sizeof *request, request->serial);
}
#endif
