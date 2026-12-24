#ifndef TANDEM_STORY_CAPTURE_H
#define TANDEM_STORY_CAPTURE_H
#include "recovery/protocol.h"

/* Comparable outcome observations only; never serialise this object.
   Local catalog numbers, memory addresses, timestamps and arbitrary save
   names are deliberately outside the co-op outcome. */
typedef struct {
    PointBook book;
    uint64_t room, host_epoch, wing_epoch, passage;
    uint32_t receipt, mission, from_cycle;
    bool rollover;
} StoryCapture;

static inline bool story_same_capture(const StoryCapture *a, const StoryCapture *b) {
    return a->room == b->room && a->host_epoch == b->host_epoch && a->wing_epoch == b->wing_epoch
           && a->passage == b->passage && a->receipt == b->receipt && a->mission == b->mission
           && a->from_cycle == b->from_cycle && a->rollover == b->rollover
           && !memcmp(&a->book, &b->book, sizeof a->book);
}
#endif
