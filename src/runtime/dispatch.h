#ifndef TANDEM_CAMPAIGN_DISPATCH_H
#define TANDEM_CAMPAIGN_DISPATCH_H
#include <stdint.h>
#include <stdbool.h>
/* Pinned AC6 image, non-executable data only. The caller additionally
   verifies the game-owned table, its method and its full ABI. */
bool campaign_slot(uintptr_t image, uint32_t slot_rva, uint32_t expected_rva, void *ours,
                   bool install);
#endif
