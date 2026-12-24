#ifndef TANDEM_READER_H
#define TANDEM_READER_H
#include "game/state.h"

static inline bool valid(uintptr_t p) {
    return p >= 65536 && p < UINT64_C(0x800000000000);
}

static inline bool field(TandemRead read, uintptr_t obj, size_t off, void *out, size_t n) {
    return valid(obj) && off <= UINT32_MAX && valid(obj + off + n - 1) && read(obj + off, out, n);
}

#define GET(obj, off, dest) field(read, (obj), (off), &(dest), sizeof(dest))

/* Bounded read-only lookup. A failed or torn read remains UNKNOWN. */
int tandem_flag(uintptr_t image, TandemRead read, uint32_t id);

bool actor_position(uintptr_t image, TandemRead read, uintptr_t actor, uintptr_t *body,
                    int32_t result[3]);
WorldSample world_sample(uintptr_t image, TandemRead read, uintptr_t flow,
                         const TandemIdentity *self, BodyIdentity *out);
StepSample step_sample(uintptr_t image, TandemRead read, uintptr_t flow, const TandemIdentity *self,
                       const BodyIdentity *body, const WorldSample *world, enum SelectionGate gate);
#endif
