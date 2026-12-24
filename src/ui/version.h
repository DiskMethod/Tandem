#ifndef TANDEM_RELEASE_STAMP_H
#define TANDEM_RELEASE_STAMP_H
#include <stdint.h>
/* The module uses its source fingerprint; local fixtures have no release identity. */
#ifndef TANDEM_VERSION
#define TANDEM_VERSION "dev"
#define TANDEM_LABEL "Tandem " TANDEM_VERSION
#else
#define TANDEM_LABEL "Tandem v" TANDEM_VERSION
#endif
#ifndef TANDEM_BUILD
#define TANDEM_BUILD "local"
#endif

/* Diagnostics store ten hex digits as a number. An unstamped test has no identifier. */
static inline int64_t tandem_source(void) {
    if (sizeof(TANDEM_BUILD) != 11)
        return -1;
    int64_t n = 0;
    for (unsigned i = 0; i + 1 < sizeof(TANDEM_BUILD); i++) {
        char c = TANDEM_BUILD[i];
        if (c >= '0' && c <= '9')
            n = n * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f')
            n = n * 16 + (c - 'a' + 10);
        else
            return -1;
    }
    return n;
}
#endif
