#ifndef TANDEM_FLIGHT_SLOT_H
#define TANDEM_FLIGHT_SLOT_H
#include "runtime/context.h"
bool seat_update(Campaign *campaign, uintptr_t step, const TandemContinuity *live, bool spawn,
                 bool leave);
bool seat_ready(const Campaign *campaign);
bool campaign_cell(uintptr_t image, TandemRead read, const TandemIdentity *self, uint32_t *id,
                   float *center);
const char *seat_status(void);
uint64_t seat_age(const Campaign *campaign);
#endif
