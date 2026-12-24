#ifndef TANDEM_GAIT_H
#define TANDEM_GAIT_H
#include "game/guest_abi.h"

/* The engine accepts row ordinals, NOT the IDs shown in the pose log.
   Only the measured ground run and settled rest may be requested. */
enum { GAIT_STEPS = 32, GAIT_DELTA = 250, GROUND_IDLE_ROW = 1, GROUND_RUN_ROW = 25 };

enum GraphCheck { GRAPH_MISSING, GRAPH_LAYOUT, GRAPH_ROWS, GRAPH_PARAMETER, GRAPH_OK };

typedef struct {
    uintptr_t actor, act, priv, view, data;
    int32_t ordinal, state, kind, pending;
    float parameter;
    enum GraphCheck check;
    uint32_t version, count;
    bool graph;
} GroundState;

bool ground_read(uintptr_t image, TandemRead read, uintptr_t actor, GroundState *out);
bool ground_rest(const GroundState *pose);
bool ground_moving(const GroundState *pose);
#endif
