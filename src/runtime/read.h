#ifndef TANDEM_CAMPAIGN_READ_H
#define TANDEM_CAMPAIGN_READ_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
/* The observer already has a checked ReadProcessMemory implementation.
   One startup self-check chooses between the fast local path and that
   fallback; the caller never passes an external process handle. */
bool campaign_read(uintptr_t location, void *out, size_t len);
bool campaign_can_read(void);
#endif
