/* Synthetic paired library. Two independent, simulated storage workers. No OS save access from this
 * process. */
#ifndef TANDEM_LIBRARY_FIXTURE
#error test only
#endif
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
typedef struct {
    wchar_t root[4], read[4], write[4];
    bool ready;
    PointID key;
    uint8_t owner[32], partner[32];
    TlResponse response;
} PointFiles;

static bool point_open(PointFiles *f) {
    f->key.b[0] = 88;
    return true;
}

static bool point_path(wchar_t *p, const wchar_t *home, const wchar_t *name) {
    (void)p;
    (void)home;
    (void)name;
    return true;
}

static bool point_hash(const void *p, unsigned n, uint8_t hash[32]) {
#ifdef __APPLE__
    return CC_SHA256(p, n, hash) != NULL;
#else
    return SHA256(p, n, hash) != NULL;
#endif
}

static bool point_account(PointFiles *f, uint64_t id, uint64_t mate) {
    char buf[56] = {0};
    return snprintf(buf, sizeof buf, "duo-pair-v1:%llu:%llu", (unsigned long long)id,
                    (unsigned long long)mate)
               == 47
           && point_hash(buf, 47, f->partner);
}

static bool mailbox_write(PointFiles *f, const void *req, unsigned n, uint64_t serial) {
    if (n != sizeof(TlRequest) || fwrite(req, n, 1, stdout) != 1 || fflush(stdout) != 0
        || fread(&f->response, sizeof(TlResponse), 1, stdin) != 1 || f->response.serial != serial)
        abort();
    return true;
}

static bool point_read(const wchar_t *p, void *out, size_t n) {
    if (n != sizeof(TlResponse))
        abort();
    const PointFiles *f = (const PointFiles *)((const char *)p - offsetof(PointFiles, read));
    memcpy(out, &f->response, n);
    return true;
}
