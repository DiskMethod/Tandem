/* Account-local opaque files, not a game format reader. No code in this
   adapter opens a pre-existing file for writing, renames one or deletes one.
   Reads run on the storage worker. They re-open and recompare both streams
   before commit, with no long-lived lock on the game's writer. */
#ifndef _WIN32
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#include "library/storage/images.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <wchar.h>
typedef HANDLE Image;
#define UNOPENED INVALID_HANDLE_VALUE
#else
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
typedef int Image;
#define UNOPENED (-1)
#endif

enum { PATH_PART = 40, CHUNK = 65536, IMAGE_LIMIT = 128 * 1024 * 1024 };

enum Result { ABSENT, PRESENT, UNAVAILABLE, WRONG };

typedef struct {
    uint64_t volume, serial, bytes;
} Identity;

struct TsImages {
    TsLocation location;
    Image folder;
#ifdef _WIN32
    wchar_t *base;
    size_t length;
#endif
};

static bool valid_slot(uint32_t slot) {
    return slot > 0 && slot <= 9999;
}

static bool same_file(Identity a, Identity b) {
    return a.volume == b.volume && a.serial == b.serial && a.bytes == b.bytes;
}

static bool same_owner(const TsImages *fs, const TsShelf *shelf) {
    return fs && shelf && shelf->db && shelf->pilot.hash
           && !memcmp(fs->location.owner, shelf->pilot.owner, 32);
}

#ifdef _WIN32
static bool stop(Image h) {
    return CloseHandle(h) != 0;
}

static bool open_folder(TsImages *fs, const wchar_t *path) {
    /* Local absolute drive path. Bind the directory during the operation;
       never construct a path out of display text, peer data, or a filename
       suffix supplied by a caller. */
    if (!((path[0] >= L'A' && path[0] <= L'Z') || (path[0] >= L'a' && path[0] <= L'z'))
        || path[1] != L':' || (path[2] != L'\\' && path[2] != L'/'))
        return false;
    fs->folder =
        CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                    OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    BY_HANDLE_FILE_INFORMATION info;
    if (fs->folder == UNOPENED || !GetFileInformationByHandle(fs->folder, &info)
        || !(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
        return false;
    DWORD len =
        GetFinalPathNameByHandleW(fs->folder, NULL, 0, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!len || len > 32767 - PATH_PART)
        return false;
    fs->base = calloc(len + PATH_PART, sizeof *fs->base);
    if (!fs->base)
        return false;
    DWORD actual = GetFinalPathNameByHandleW(fs->folder, fs->base, len,
                                             FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (!actual || actual >= len)
        return false;
    fs->length = actual;
    if (fs->base[actual - 1] != L'\\')
        fs->base[fs->length++] = L'\\';
    return true;
}

static bool identify(Image h, Identity *id) {
    BY_HANDLE_FILE_INFORMATION q;
    if (GetFileType(h) != FILE_TYPE_DISK || !GetFileInformationByHandle(h, &q)
        || (q.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))
        || q.nNumberOfLinks != 1)
        return false;
    *id = (Identity){q.dwVolumeSerialNumber, ((uint64_t)q.nFileIndexHigh << 32) | q.nFileIndexLow,
                     ((uint64_t)q.nFileSizeHigh << 32) | q.nFileSizeLow};
    return id->serial != 0;
}

static enum Result access_image(const TsImages *fs, uint32_t slot, unsigned part, bool fresh,
                                Image *handle, Identity *id) {
    if (!valid_slot(slot) || part > 1)
        return WRONG;
    size_t cap = fs->length + PATH_PART;
    wchar_t *path = calloc(cap, sizeof *path);
    if (!path)
        return UNAVAILABLE;
    memcpy(path, fs->base, fs->length * sizeof *path);
    int count =
        swprintf(path + fs->length, PATH_PART, L"AC60000.tc%04u%ls", slot, part ? L".bak" : L"");
    if (count <= 0 || count >= PATH_PART) {
        free(path);
        return WRONG;
    }
    Image h = CreateFileW(
        path, fresh ? GENERIC_WRITE : GENERIC_READ,
        fresh ? 0 : FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
        fresh ? CREATE_NEW : OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    DWORD error = h == UNOPENED ? GetLastError() : 0;
    free(path);
    if (h == UNOPENED)
        return !fresh && error == ERROR_FILE_NOT_FOUND ? ABSENT : UNAVAILABLE;
    if (!identify(h, id)) {
        stop(h);
        return WRONG;
    }
    *handle = h;
    return PRESENT;
}

static bool chunk_read(Image h, void *data, size_t bytes) {
    DWORD got = 0;
    return ReadFile(h, data, (DWORD)bytes, &got, NULL) && got == bytes;
}

static bool chunk_write(Image h, const void *data, size_t bytes) {
    DWORD sent = 0;
    return WriteFile(h, data, (DWORD)bytes, &sent, NULL) && sent == bytes;
}

static bool flush(Image h) {
    return FlushFileBuffers(h) != 0;
}

static bool flush_folder(const TsImages *fs) {
    (void)fs;
    return true;
} /* read-back is still mandatory */
#else
static bool stop(Image fd) {
    return close(fd) == 0;
}

static bool open_folder(TsImages *fs, const char *path) {
    if (path[0] != '/')
        return false;
    fs->folder = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_DIRECTORY);
    return fs->folder != UNOPENED;
}

static bool identify(Image fd, Identity *id) {
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size < 0)
        return false;
    *id = (Identity){(uint64_t)st.st_dev, (uint64_t)st.st_ino, (uint64_t)st.st_size};
    return id->serial != 0;
}

static enum Result access_image(const TsImages *fs, uint32_t slot, unsigned part, bool fresh,
                                Image *handle, Identity *id) {
    if (!valid_slot(slot) || part > 1)
        return WRONG;
    char path[PATH_PART];
    int n = snprintf(path, sizeof path, "AC60000.tc%04u%s", slot, part ? ".bak" : "");
    if (n <= 0 || n >= PATH_PART)
        return WRONG;
    int flags =
        (fresh ? O_WRONLY | O_CREAT | O_EXCL : O_RDONLY) | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
    Image h = openat(fs->folder, path, flags, 0600);
    if (h == UNOPENED)
        return !fresh && errno == ENOENT ? ABSENT : UNAVAILABLE;
    if (!identify(h, id)) {
        stop(h);
        return WRONG;
    }
    *handle = h;
    return PRESENT;
}

static bool chunk_read(Image fd, void *data, size_t n) {
    size_t used = 0;
    while (used < n) {
        ssize_t result = read(fd, (uint8_t *)data + used, n - used);
        if (result < 0 && errno == EINTR)
            continue;
        if (result <= 0)
            return false;
        used += (size_t)result;
    }
    return true;
}

static bool chunk_write(Image fd, const void *data, size_t n) {
    size_t used = 0;
    while (used < n) {
        ssize_t result = write(fd, (const uint8_t *)data + used, n - used);
        if (result < 0 && errno == EINTR)
            continue;
        if (result <= 0)
            return false;
        used += (size_t)result;
    }
    return true;
}

static bool flush(Image fd) {
    return fsync(fd) == 0;
}

static bool flush_folder(const TsImages *fs) {
    return fsync(fs->folder) == 0;
}
#endif

TsImages *ts_images_open(const TsLocalChar *path, const TsLocation *where) {
    if (!path || !*path || !where || !where->sample || !where->primary_bytes || !where->backup_bytes
        || !memcmp(where->owner, (uint8_t[32]){0}, 32) || where->primary_bytes > IMAGE_LIMIT
        || where->backup_bytes > IMAGE_LIMIT)
        return NULL;
    TsImages *fs = calloc(1, sizeof *fs);
    if (!fs)
        return NULL;
    fs->location = *where;
    fs->folder = UNOPENED;
    if (!open_folder(fs, path)) {
        ts_images_close(fs);
        return NULL;
    }
    return fs;
}

void ts_images_close(TsImages *fs) {
    if (!fs)
        return;
    if (fs->folder != UNOPENED)
        stop(fs->folder);
#ifdef _WIN32
    free(fs->base);
#endif
    free(fs);
}

static size_t length(const TsImages *fs, unsigned part) {
    return part ? fs->location.backup_bytes : fs->location.primary_bytes;
}

TsImageState ts_images_state(const TsImages *fs, uint32_t slot) {
    if (!fs || !valid_slot(slot))
        return TSI_UNKNOWN;
    unsigned have = 0;
    for (unsigned i = 0; i < 2; i++) {
        Image h;
        Identity id;
        enum Result rc = access_image(fs, slot, i, false, &h, &id);
        if (rc == UNAVAILABLE)
            return TSI_UNKNOWN;
        if (rc == WRONG)
            return TSI_INCOMPLETE;
        if (rc == PRESENT) {
            if (!stop(h))
                return TSI_UNKNOWN;
            if (id.bytes != length(fs, i))
                return TSI_INCOMPLETE;
            have |= 1u << i;
        }
    }
    return have == 3   ? TSI_BOTH
           : have == 0 ? TSI_UNUSED
           : have == 1 ? TSI_PRIMARY_ONLY
                       : TSI_INCOMPLETE;
}

static bool emit_pair(void *raw, uint32_t slot, TsBytes a, TsBytes b) {
    const TsImages *fs = raw;
    const TsBytes input[2] = {a, b};
    if (ts_images_state(fs, slot) != TSI_UNUSED || !a.data || !b.data || a.bytes != length(fs, 0)
        || b.bytes != length(fs, 1))
        return false;
    /* Exclusive create in a fresh reservation only. A failed first attempt
       may leave an incomplete *unused* pair. It never becomes a live slot.
       Neither the original nor a partial destination is overwritten. */
    for (unsigned i = 0; i < 2; i++) {
        Image h;
        Identity id, end;
        if (access_image(fs, slot, i, true, &h, &id) != PRESENT)
            return false;
        bool ok = !id.bytes;
        for (size_t used = 0; ok && used < input[i].bytes;) {
            size_t n = input[i].bytes - used;
            if (n > CHUNK)
                n = CHUNK;
            ok = chunk_write(h, (const uint8_t *)input[i].data + used, n);
            used += n;
        }
        ok = ok && flush(h) && identify(h, &end) && end.serial == id.serial
             && end.volume == id.volume && end.bytes == input[i].bytes;
        if (!stop(h) || !ok)
            return false;
    }
    return flush_folder(fs);
}

bool ts_images_prepare(const TsImages *fs, const TsCold *restore, PointID ballot) {
    return restore && same_owner(fs, restore->store)
           && ts_cold_export(restore, ballot, emit_pair, (void *)fs);
}

typedef struct {
    const TsImages *files;
    uint32_t slot;
    Identity id[2];
    uint8_t *bytes[2];
    TsCapture capture;
} Window;

static bool check_file(Window *w, unsigned part, bool reread) {
    Image h;
    Identity id, end;
    size_t expected = length(w->files, part);
    if (access_image(w->files, w->slot, part, false, &h, &id) != PRESENT)
        return false;
    bool ok = id.bytes == expected && (!reread || same_file(id, w->id[part]));
    uint8_t *temp = reread ? malloc(CHUNK) : NULL;
    if (reread && !temp)
        ok = false;
    for (size_t at = 0; ok && at < expected;) {
        size_t n = expected - at;
        if (n > CHUNK)
            n = CHUNK;
        uint8_t *dest = w->bytes[part] + at;
        ok = chunk_read(h, reread ? temp : dest, n) && (!reread || !memcmp(temp, dest, n));
        at += n;
    }
    free(temp);
    ok = ok && identify(h, &end) && same_file(id, end);
    if (!reread)
        w->id[part] = id;
    return stop(h) && ok;
}

static bool signal_now(const Window *w, TsSample *obs) {
    const TsLocation *where = &w->files->location;
    return where->sample(where->context, w->slot, obs) && obs->slot == w->slot
           && !memcmp(obs->owner, where->owner, 32) && obs->generation && obs->settled && obs->idle
           && obs->valid;
}

static bool reread(void *ctx, TsSample *out) {
    Window *w = ctx;
    TsSample check = {0};
    return signal_now(w, &check) && check.generation == w->capture.before.generation
           && point_equal(check.campaign, w->capture.before.campaign)
           && !memcmp(&check.book, &w->capture.before.book, sizeof check.book)
           && check_file(w, 0, true) && check_file(w, 1, true) && signal_now(w, out);
}

static bool begin(Window *w, const TsImages *fs, TsShelf *shelf, uint32_t slot) {
    if (!same_owner(fs, shelf) || !valid_slot(slot))
        return false;
    w->files = fs;
    w->slot = slot;
    TsCapture *capture = &w->capture;
    if (!signal_now(w, &capture->before))
        return false;
    for (unsigned i = 0; i < 2; i++) {
        w->bytes[i] = malloc(length(fs, i));
        if (!w->bytes[i] || !check_file(w, i, false))
            return false;
    }
    capture->main = (TsBytes){w->bytes[0], length(fs, 0)};
    capture->backup = (TsBytes){w->bytes[1], length(fs, 1)};
    capture->after = reread;
    capture->context = w;
    return shelf->pilot.hash(capture->main.data, capture->main.bytes, capture->main_digest)
           && shelf->pilot.hash(capture->backup.data, capture->backup.bytes,
                                capture->backup_digest);
}

static bool complete(Window *w, bool ok) {
    free(w->bytes[0]);
    free(w->bytes[1]);
    return ok;
}

bool ts_images_capture(const TsImages *fs, TsShelf *shelf, TlPort *port, const TsPlan *plan,
                       TsClock clock, void *ctx, const uint8_t peer[32], const TsProof *later) {
    Window w = {0};
    TlCard card;
    if (!plan || !same_owner(fs, shelf) || !shelf->bound || !shelf->entered || !port || !clock
        || !point_equal(shelf->current, plan->key.campaign)
        || !point_equal(shelf->current, plan->witness.campaign)
        || !point_equal(shelf->pilot.session, port->session)
        || memcmp(shelf->pilot.owner, port->member, 32)
        || memcmp(&plan->key.content, &port->trusted, sizeof port->trusted)
        || memcmp(&shelf->pilot.content, &port->trusted, sizeof port->trusted)
        || !ts_shelf_read(shelf, shelf->current, &card, NULL) || card.slot != plan->witness.slot
        || (card.flags & (TL_FOREIGN | TL_MISSING | TL_EMPTY)))
        return false;
    bool ok = begin(&w, fs, shelf, plan->witness.slot);
    if (ok) {
        if (point_empty(plan->unresolved))
            ok = !later && !peer && ts_capture_return(shelf, port, plan, &w.capture, clock, ctx);
        else
            ok = ts_join_capture(shelf, port, plan, &w.capture, clock, ctx, peer, later);
    }
    return complete(&w, ok);
}

bool ts_images_verify(const TsImages *fs, const TsCold *restore, PointID ballot,
                      const TsVote *peer) {
    Window w = {0};
    TsVote status;
    uint32_t slot;
    bool ok = restore && same_owner(fs, restore->store)
              && ts_cold_status(restore, ballot, &status, &slot) && status.phase >= TSM_RESERVED
              && status.phase <= TSM_APPLIED && begin(&w, fs, restore->store, slot)
              && ts_cold_advance(restore, ballot, &w.capture, peer);
    return complete(&w, ok);
}
