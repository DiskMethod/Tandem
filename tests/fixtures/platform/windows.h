/* Single-threaded adapter tests only. Never include in the module. */
#ifdef _WIN32
#error "Use the real Windows headers"
#endif
#include <stdio.h>
#include <wchar.h>
#include <stdint.h>
typedef void *HMODULE;
typedef int32_t LONG;
typedef void (*FARPROC)(void);

static inline HMODULE GetModuleHandleW(const wchar_t *lib) {
    (void)lib;
    __builtin_trap();
}

static inline FARPROC GetProcAddress(HMODULE h, const char *s) {
    (void)h;
    (void)s;
    __builtin_trap();
}

static inline LONG InterlockedCompareExchange(volatile LONG *p, LONG a, LONG b) {
    LONG v = *p;
    if (v == b)
        *p = a;
    return v;
}

static inline LONG InterlockedExchange(volatile LONG *p, LONG x) {
    LONG v = *p;
    *p = x;
    return v;
}

typedef int SRWLOCK;
#define SRWLOCK_INIT 0

static inline int TryAcquireSRWLockExclusive(SRWLOCK *lock) {
    if (*lock)
        return 0;
    *lock = 1;
    return 1;
}

static inline void ReleaseSRWLockExclusive(SRWLOCK *lock) {
    if (!*lock)
        __builtin_trap();
    *lock = 0;
}
