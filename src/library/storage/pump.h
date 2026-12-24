#ifndef TANDEM_CAMPAIGN_PUMP_H
#define TANDEM_CAMPAIGN_PUMP_H
#include "library/storage/images.h"

/* Application data for an already admitted two-member campaign. Proposal
   only: not a new live Steam channel or a packet silently grafted onto the
   old point protocol. No seat, slot, local identity or save bytes here. */
enum { TS_NOTICE_SIZE = 156 };

typedef struct {
    uint8_t bytes[TS_NOTICE_SIZE];
} TsNotice;

bool ts_notice_encode(const TsProof *, TsNotice *);
bool ts_notice_decode(const void *, size_t, TsProof *);

typedef enum {
    TS_WORK_IDLE,
    TS_WORK_RETRY,
    TS_WORK_RECONCILE,
    TS_WORK_DAMAGED,
    TS_WORK_CONFIRMED
} TsWork;

typedef struct {
    TsWork result;
    TsNotice notice;
    bool available; /* current statement; transport owns heartbeat rate */
    bool service;   /* serviced a title request this turn */
} TsOutput;

typedef struct {
    PointID campaign, created, announced;
    uint8_t mate[32];
    TsProof latest, preceding;
    uint64_t window, completed, retry;
    unsigned failures;
    bool damaged;
} TsRound;

typedef struct {
    TsShelf *store;
    TlPort *port;
    const TsImages *local;
    TsClock clock;
    void *time_context;
    TsRound round;
} TsPump;

/* Single storage worker. 'member' is supplied from the verified connection,
   not a field read from the notice. Null means no admitted partner. The
   owner must invalidate the pump if the account, release or port changes. */
bool ts_pump_open(TsPump *, TsShelf *, TlPort *, const TsImages *, TsClock, void *);
bool ts_pump(TsPump *, const uint8_t member[32], const void *statement, size_t length, TsOutput *);
#endif
