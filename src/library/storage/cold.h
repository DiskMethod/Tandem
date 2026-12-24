#ifndef TANDEM_COLD_H
#define TANDEM_COLD_H
#include "library/storage/shelf.h"

/* Domain model only. The adapter must independently establish quiet,
   authenticated member identity and both pilots' explicit choices.
   Neither a title transition nor a disconnected peer implies consent.
   TsCold and slot numbers are LOCAL; never transmit either. */
typedef struct {
    TsShelf *store;
    PointID campaign;
    uint8_t peer[32];
    bool (*quiet)(void *);
    void *context;
} TsCold;

typedef enum {
    TSM_CHOSEN = 0,
    TSM_RESERVED = 1,
    TSM_VERIFIED = 2,
    TSM_APPLIED = 3,
    TSM_FINISHED = 4,
    TSM_WITHDRAWN = 5
} TsMovePhase;

typedef struct {
    TsReceipt proposal; /* receipt = fresh shared ballot; previous = chosen shared point */
    TsMovePhase phase;
    uint8_t voter[32]; /* LOCAL adapter label for the origin, not trusted from any packet */
} TsVote;

typedef bool (*TsShadow)(void *, uint32_t destination, TsBytes main, TsBytes backup);
bool ts_cold_history(const TsCold *, PointID out[POINT_LIMIT], size_t *);
bool ts_cold_display(const TsCold *, const PointID other[POINT_LIMIT], PointDisplay *,
                     unsigned *damaged);
bool ts_cold_choose(const TsCold *, PointID target, PointID ballot, bool confirmed, TsVote *);
bool ts_cold_reserve(const TsCold *, const TsVote *local, const TsVote *peer);
bool ts_cold_status(const TsCold *, PointID ballot, TsVote *out, uint32_t *local_slot);
bool ts_cold_export(const TsCold *, PointID ballot, TsShadow, void *);
/* Read back the local proposed destination at each step. No destructive
   writer; changes to the catalog commit only with the verified local pair. */
bool ts_cold_advance(const TsCold *, PointID ballot, const TsCapture *readback, const TsVote *peer);
bool ts_cold_withdraw(const TsCold *, PointID ballot, const TsVote *peer);
#endif
