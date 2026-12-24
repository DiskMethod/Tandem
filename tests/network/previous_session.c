/* Offline synthetic peers only. Windows and Proton exercise real CNG and
   file operations against a fresh directory under the test working path.
   On other platforms use an in-memory preference store. */
#include "network/previous.h"
#include <stdio.h>
#include <stdlib.h>
#define OK(e)                                                   \
    do {                                                        \
        if (!(e)) {                                             \
            fprintf(stderr, "previous:%d: %s\n", __LINE__, #e); \
            exit(1);                                            \
        }                                                       \
    } while (0)

enum { OWNER = 70003, OTHER_OWNER = 70005, RAVEN = 82000, VIPER = 82001 };
#ifdef _WIN32
static wchar_t root[MAX_PATH], folder[MAX_PATH];

static void sandbox(void) {
    wchar_t base[MAX_PATH];
    DWORD len = GetCurrentDirectoryW(MAX_PATH, base);
    OK(len && len + 105 < MAX_PATH);
    OK(swprintf(root, MAX_PATH, L"%ls\\wing-%lu", base, (unsigned long)GetCurrentProcessId()) > 0);
    OK(CreateDirectoryW(root, NULL) && SetEnvironmentVariableW(L"LOCALAPPDATA", root));
    OK(swprintf(folder, MAX_PATH, L"%ls\\Tandem", root) > 0);
}

static void truncate_hint(void) {
    wchar_t path[MAX_PATH];
    OK(hint_path(OWNER, false, path) && !wcsncmp(path, folder, wcslen(folder)));
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    OK(f != INVALID_HANDLE_VALUE && CloseHandle(f));
}

static void unavailable(bool blocked) {
    OK(SetEnvironmentVariableW(L"LOCALAPPDATA", blocked ? L".." : root));
}

static void cleanup(void) {
    wchar_t path[MAX_PATH];
    OK(hint_path(OWNER, false, path) && DeleteFileW(path));
    OK(hint_path(OTHER_OWNER, false, path) && DeleteFileW(path));
    OK(RemoveDirectoryW(folder) && RemoveDirectoryW(root));
}
#else
static WingHint store[2];
static bool offline;

static unsigned slot(uint64_t owner) {
    OK(owner == OWNER || owner == OTHER_OWNER);
    return owner == OWNER;
}

static bool hint_read(uint64_t owner, WingHint *hint) {
    *hint = store[slot(owner)];
    return hint->salt != 0;
}

static bool hint_write(uint64_t owner, const WingHint *hint) {
    if (offline)
        return false;
    store[slot(owner)] = *hint;
    return true;
}

static bool hint_random(uint64_t *salt) {
    static uint64_t draws = 100;
    *salt = ++draws;
    return true;
}

static bool hint_hash(uint64_t owner, uint64_t peer, uint64_t salt, uint8_t tag[32]) {
    /* Opaque stand-in. No production cryptography on this test path. */
    uint64_t data[] = {salt, owner + salt, peer + salt, salt};
    memcpy(tag, data, sizeof data);
    return true;
}

static void sandbox(void) {}

static void truncate_hint(void) {
    store[slot(OWNER)] = (WingHint){0};
}

static void unavailable(bool blocked) {
    offline = blocked;
}

static void cleanup(void) {}
#endif
static WingLink link_state;

static void handshake(uint64_t peer) {
    WingLink *l = &link_state;
    l->online = true;
    l->peer.id = peer;
    l->now = 1200;
    OK(tc_open(&l->flow, 124, true, 1100));
    TcHead hello = {.version = TC_VERSION,
                    .kind = TC_HELLO,
                    .sender = 159,
                    .serial = 1,
                    .epoch = 1,
                    .sample_ms = 400,
                    .mission = -1};
    OK(tc_take(&l->flow, &hello, sizeof hello, l->now) == TC_REFRESH);
    uint64_t old = l->previous;
    previous_confirm(l, OWNER, 77);
    OK(l->previous == old);
    hello.serial++;
    hello.echo = l->flow.local;
    OK(tc_take(&l->flow, &hello, sizeof hello, l->now) == TC_CONNECTED);
}

int main(void) {
    sandbox();
    WingLink *l = &link_state;
    previous_prepare(l, OWNER);
    OK(!l->previous && !l->match_previous);
    handshake(RAVEN);
    uint64_t room = l->flow.room;
    WingHint a, b;
    for (unsigned i = 0; i < 10; i++) {
        switch (i) {
            case 0:
                l->flow.incompatible = true;
                break;
            case 1:
                l->flow.conflict = true;
                break;
            case 2:
                l->flow.ended = true;
                break;
            case 3:
                l->flow.accepted = false;
                break;
            case 4:
                l->online = false;
                break;
            case 5:
                l->now += TC_LATE;
                break;
            case 6:
                l->peer.id = OWNER;
                break;
            default:
                break;
        }
        previous_confirm(l, i == 7 ? OTHER_OWNER : OWNER, i == 8 ? room + 1 : i == 9 ? 0 : room);
        OK(!l->previous && !hint_read(OWNER, &a));
        l->flow.incompatible = l->flow.conflict = l->flow.ended = false;
        l->online = l->flow.accepted = true;
        l->now = 1200;
        l->peer.id = RAVEN;
    }
    previous_confirm(l, OWNER, room);
    OK(l->previous == RAVEN && hint_read(OWNER, &a));
    /* No rewrite on every network tick. */
    for (unsigned i = 0; i < 1000; i++)
        previous_confirm(l, OWNER, room);
    OK(hint_read(OWNER, &b) && !memcmp(&a, &b, sizeof a));
    *l = (WingLink){0};
    previous_prepare(l, 0);
    previous_prepare(l, OWNER);
    OK(!l->previous && l->match_previous && !l->peer.id && !l->flow.local);
    for (unsigned i = 1; i <= 8192; i++)
        OK(!l->match_previous(i));
    OK(!l->match_previous(OWNER) && !l->match_previous(0) && l->match_previous(RAVEN));
    l->previous = RAVEN;
    previous_prepare(l, OTHER_OWNER);
    OK(!l->previous && !l->match_previous);
    /* Copying a valid preference between accounts is not a match. */
    OK(hint_write(OTHER_OWNER, &a));
    previous_prepare(l, 0);
    previous_prepare(l, OTHER_OWNER);
    OK(l->match_previous && !l->match_previous(RAVEN));
    previous_prepare(l, OWNER);
    OK(l->match_previous(RAVEN));
    l->previous = RAVEN;
    handshake(VIPER);
    previous_confirm(l, OWNER, l->flow.room);
    OK(l->previous == VIPER && !l->match_previous && hint_read(OWNER, &b));
    previous_prepare(l, 0);
    previous_prepare(l, OWNER);
    OK(l->match_previous && !l->match_previous(RAVEN) && l->match_previous(VIPER));
    unavailable(true);
    handshake(RAVEN);
    previous_confirm(l, OWNER, l->flow.room);
    OK(l->previous == RAVEN && !l->match_previous && tc_alive(&l->flow, l->now));
    unavailable(false);
    previous_prepare(l, 0);
    previous_prepare(l, OWNER);
    OK(l->match_previous && l->match_previous(VIPER));
    b.tag[0] ^= 1;
    OK(hint_write(OWNER, &b));
    previous_prepare(l, 0);
    previous_prepare(l, OWNER);
    OK(!l->previous && l->match_previous && !l->match_previous(VIPER));
    truncate_hint();
    previous_prepare(l, 0);
    previous_prepare(l, OWNER);
    OK(!l->previous && !l->match_previous);
    cleanup();
    puts("PASS previous: live paired rooms only, account scope, 8192 nonmatches, replacement, "
         "storage failure and corruption.");
    return 0;
}
