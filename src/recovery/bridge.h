#ifndef TANDEM_POINTS_BRIDGE_H
#define TANDEM_POINTS_BRIDGE_H
#include "runtime/context.h"

/* Peer receipts and game state stay in memory during the locked update. */
bool points_receive(const Campaign *campaign, const void *bytes, size_t size);
void points_sample(Campaign *campaign, uint64_t owner, uint64_t partner);
bool points_ready(const Campaign *campaign, const PointBook *book, bool listed);
bool points_input(const Campaign *campaign, unsigned input);

/* Outside the game lock, campaign_run reads the worker's .duo-display reply
   and publishes the next request to .duo-local. Neither file contains a save image. */
void points_io(void);
#endif
