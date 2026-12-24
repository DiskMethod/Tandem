/* Single-threaded adapter tests only. Never include in the module. */
#ifdef _WIN32
#error "Use the real Windows headers"
#endif
#define BCRYPT_USE_SYSTEM_PREFERRED_RNG 0
typedef unsigned char *PUCHAR;

static inline int BCryptGenRandom(void *p, PUCHAR out, int n, int mode) {
    static unsigned count;
    (void)p;
    (void)mode;
    for (int i = 0; i < n; i++)
        out[i] = (unsigned char)++count;
    return 0;
}
