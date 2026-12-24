#ifndef TANDEM_POSE_H
#define TANDEM_POSE_H
#include "game/state.h"

/* Local diagnostic only. One selected animation and a summary of the
   observed layer IDs, not bone transforms or proof of visible walking. */
typedef struct {
    int32_t layer, clip;
    uint32_t active, fingerprint;
    bool timed;
    float playback; /* meaningful only when timed; native clock units */
} PoseSample;

bool pose_sample(uintptr_t image, TandemRead read, uintptr_t actor, PoseSample *out);
/* A failed pose_sample alone does NOT mean there are no active layers. */
bool pose_empty(uintptr_t image, TandemRead read, uintptr_t actor);
#endif
