#ifndef TANDEM_FIELD_GEOMETRY_BRIDGE_H
#define TANDEM_FIELD_GEOMETRY_BRIDGE_H
#include "runtime/context.h"

/* Valid only during the original interpreter step. No script or asset pointer crosses the link. */
typedef struct {
    uintptr_t script, record;
    uint32_t bytes, padding;
    uintptr_t parameters;
    uint32_t pc, unused;
    uintptr_t asset, instruction, args;
    int32_t step;
} GeometryCursor;

_Static_assert(offsetof(GeometryCursor, pc) == 0x20 && offsetof(GeometryCursor, step) == 0x40,
               "EMEVD cursor");

typedef struct {
    GeometryCursor cursor;
    TandemRead read;
    uintptr_t image;
    uint64_t ticket;
    uint32_t event, cell, proof;
    uint16_t slot, first;
    unsigned start, end;
    uint8_t mask[32];
} GeometryVisit;

bool field_geometry_enter(GeometryVisit *v, TandemRead read, uintptr_t image, unsigned map,
                          uintptr_t event);
void field_geometry_leave(const GeometryVisit *v, uintptr_t event, bool exclusive);
#endif
