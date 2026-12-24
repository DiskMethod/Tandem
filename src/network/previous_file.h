#ifndef TANDEM_PREVIOUS_FILE_H
#define TANDEM_PREVIOUS_FILE_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <wchar.h>

static bool hint_random(uint64_t *salt) {
    return BCryptGenRandom(NULL, (PUCHAR)salt, sizeof *salt, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

static bool hint_hash(uint64_t owner, uint64_t peer, uint64_t salt, uint8_t tag[32]) {
    /* Reuse one provider for the life of the worker, not one per friend. */
    static BCRYPT_ALG_HANDLE provider;
    if (!provider && BCryptOpenAlgorithmProvider(&provider, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
        return false;
    BCRYPT_HASH_HANDLE hash = NULL;
    uint64_t data[3] = {owner, peer, salt};
    bool ok = BCryptCreateHash(provider, &hash, NULL, 0, NULL, 0, 0) >= 0
              && BCryptHashData(hash, (PUCHAR)data, sizeof data, 0) >= 0
              && BCryptFinishHash(hash, tag, 32, 0) >= 0;
    if (hash)
        BCryptDestroyHash(hash);
    return ok;
}

static bool hint_path(uint64_t owner, bool create, wchar_t path[MAX_PATH]) {
    wchar_t root[MAX_PATH], folder[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", root, MAX_PATH);
    /* Some Proton prefixes expose USERPROFILE but not LOCALAPPDATA. */
    const wchar_t *suffix = L"";
    if (!n) {
        n = GetEnvironmentVariableW(L"USERPROFILE", root, MAX_PATH);
        suffix = L"\\AppData\\Local";
    }
    if (n < 3 || n >= MAX_PATH || root[1] != L':' || root[2] != L'\\'
        || n + wcslen(suffix) + 80 >= MAX_PATH
        || swprintf(folder, MAX_PATH, L"%ls%ls\\Tandem", root, suffix) <= 0)
        return false;
    if (create && !CreateDirectoryW(folder, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    DWORD attrs = GetFileAttributesW(folder);
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)
        || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    uint8_t tag[32];
    if (!hint_hash(owner, 0, 0, tag))
        return false;
    unsigned long long account;
    memcpy(&account, tag, sizeof account);
    if (swprintf(path, MAX_PATH, L"%ls\\ac6-wingman-v1-%016llx.bin", folder, account) <= 0)
        return false;
    attrs = GetFileAttributesW(path);
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return create && GetLastError() == ERROR_FILE_NOT_FOUND;
    return !(attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
}

static bool hint_read(uint64_t owner, WingHint *hint) {
    wchar_t path[MAX_PATH];
    if (!hint_path(owner, false, path))
        return false;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size;
    DWORD n = 0;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart == sizeof *hint
              && ReadFile(f, hint, sizeof *hint, &n, NULL) && n == sizeof *hint;
    CloseHandle(f);
    return ok;
}

static bool hint_write(uint64_t owner, const WingHint *hint) {
    wchar_t path[MAX_PATH], tmp[MAX_PATH];
    if (!hint_path(owner, true, path)
        || swprintf(tmp, MAX_PATH, L"%ls.%016llx.tmp", path, (unsigned long long)hint->salt) <= 0)
        return false;
    HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                           FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    DWORD n = 0;
    bool ok = WriteFile(f, hint, sizeof *hint, &n, NULL) && n == sizeof *hint;
    CloseHandle(f);
    if (ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING))
        return true;
    DeleteFileW(tmp);
    return false;
}
#endif
