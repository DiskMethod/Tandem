#ifndef TANDEM_ECHO_H
#define TANDEM_ECHO_H
#include <stdint.h>
#include <stdbool.h>

/* Local egress proof. An arriving packet can be new in sequence order
   and still have spent seconds in a queue. A reply can prove contact
   only as recently as the local packet it actually observed. No clock
   comparison between machines and no credit for duplicates or holes. */
enum { TC_RECEIPTS = 256 };

typedef struct {
    uint64_t at;
    uint32_t serial;
    bool probe;
} TcReceipt;

typedef struct {
    TcReceipt slots[TC_RECEIPTS];
} TcTrail;

static inline void tc_stamp(TcTrail *t, uint32_t serial, uint64_t at, bool probe) {
    if (serial && at)
        t->slots[serial % TC_RECEIPTS] = (TcReceipt){at, serial, probe};
}

static inline TcReceipt tc_receipt(const TcTrail *t, uint32_t serial, uint64_t now) {
    const TcReceipt *r = &t->slots[serial % TC_RECEIPTS];
    return serial && r->serial == serial && r->at <= now ? *r : (TcReceipt){0};
}
#endif
