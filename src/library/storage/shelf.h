#ifndef TANDEM_SHELF_H
#define TANDEM_SHELF_H
#include "library/port.h"
#include <sqlite3.h>

/* Campaign domain, not a loader. One serialized worker; the caller owns an
   application-private DB handle. No process commands, Steam access, INI,
   path or ability to write a game save in this API. */
typedef enum { TSLOT_UNKNOWN, TSLOT_UNUSED, TSLOT_VALID, TSLOT_INVALID } TsSlot;

typedef TsSlot (*TsInspect)(void *, uint32_t);
typedef bool (*TsHash)(const void *, size_t, uint8_t out[32]);

typedef struct {
    uint8_t owner[32], local[32]; /* durable roster member; ephemeral request identity */
    PointID session;
    TDContentStamp content;
    TsInspect slot;
    void *context;
    TsHash hash;
} TsAccount;

typedef struct {
    sqlite3 *db;
    TsAccount pilot;
    PointID current;
    uint64_t serial;
    TlRequest request;
    TlResponse reply;
    bool bound, entered;
} TsShelf;

typedef struct {
    TlCard card;
    uint8_t owner[32], gameplay[32];
    PointBook book;
    int64_t recency;
} TsExisting;

bool ts_shelf_open(TsShelf *, sqlite3 *, const TsAccount *);
bool ts_shelf_connect(const TsShelf *, const TDSelection *, TlPort *);
bool ts_shelf_service(TsShelf *, TlPort *);
bool ts_shelf_request(TsShelf *, const TlRequest *, TlResponse *);
/* Only normalized, verified, already-linked v1/v2 metadata. Never guesses
   the owner or claims a slot from the local game by its existence. */
bool ts_shelf_import(TsShelf *, const TsExisting *, size_t);
bool ts_shelf_read(TsShelf *, PointID, TlCard *, PointBook *);

/* Isolated durable point API. Only the small public receipt is comparable.
   Do not publish a C struct as a packet; see the data-only notice in pump.h.
   Every byte stream is local, after local game-format and owner checks. */
typedef struct {
    PointID campaign, receipt, previous;
    TDContentStamp content;
    PointBook book;
    uint32_t mission;
} TsReceipt;

typedef enum { TPOINT_NONE, TPOINT_STORED, TPOINT_WITNESSED, TPOINT_JOINT } TsPhase;

typedef struct {
    TsReceipt key;
    TsPhase phase;
} TsProof;

typedef struct {
    uint32_t slot;
    uint64_t generation;
    uint8_t owner[32];
    PointBook book;
    PointID campaign;
    bool idle, settled, valid;
} TsSample;

typedef bool (*TsObserve)(void *, TsSample *);

typedef struct {
    const void *data;
    size_t bytes;
} TsBytes;

typedef struct {
    TsBytes main, backup;
    uint8_t main_digest[32], backup_digest[32];
    TsSample before;
    TsObserve after;
    void *context;
} TsCapture;

typedef bool (*TsVisitor)(void *, TsBytes, TsBytes);
/* One locally staged point per campaign. No evictions until joint proof. */
bool ts_stage(TsShelf *, const TsReceipt *, const TsCapture *);
bool ts_proof(TsShelf *, PointID, TsProof *);
bool ts_witness(TsShelf *, const uint8_t peer_member[32], const TsProof *);
bool ts_history(TsShelf *, PointID out[POINT_LIMIT], size_t *);
/* Only present rows verified by this account AND the member currently
   paired to this run. No vote or replacement permission is implied. */
bool ts_shared_display(TsShelf *, const uint8_t peer[32], const PointID offered[POINT_LIMIT],
                       PointDisplay *, unsigned *bad_copies);
bool ts_inspect_copy(TsShelf *, PointID, TsVisitor, void *);

/* Only the storage worker calls these. No frame callback does SQL or
   reads save bytes. PLANNED is not STORED, and STORED is not JOINT. */
typedef enum { TS_WAIT, TS_DEFER, TS_ALREADY, TS_PLANNED, TS_NEED_PEER_COPY } TsDecision;

typedef struct {
    TsReceipt key;
    TlReturn witness;
    PointID unresolved;
} TsPlan;

typedef uint64_t (*TsClock)(void *);
TsDecision ts_plan_capture(TsShelf *, TlPort *, uint64_t, TsPlan *);
bool ts_capture_return(TsShelf *, TlPort *, const TsPlan *, const TsCapture *, TsClock, void *);
bool ts_join_capture(TsShelf *, TlPort *, const TsPlan *, const TsCapture *, TsClock, void *,
                     const uint8_t peer[32], const TsProof *);
#endif
