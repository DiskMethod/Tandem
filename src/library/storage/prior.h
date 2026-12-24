#ifndef TANDEM_PRIOR_H
#define TANDEM_PRIOR_H
#include "library/storage/shelf.h"

/* Tandem campaign metadata only. No other save formats are accepted. */
typedef struct {
    TsBytes primary, spare;
    uint32_t slot;
    uint8_t mate[32], pair[32];
    bool settled; /* no pending return, cold repair, or writer */
} TsPrior;

typedef enum {
    TSP_NONE,
    TSP_PENDING,
    TSP_DAMAGED,
    TSP_UNRELATED,
    TSP_SPARE,
    TSP_CONFLICT,
    TSP_READY
} TsPriorStatus;

TsPriorStatus ts_prior_read(TsShelf *, const TsPrior *, TsExisting *);
#endif
