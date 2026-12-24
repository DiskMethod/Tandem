#ifndef TANDEM_PLAYER_CONTACT_H
#define TANDEM_PLAYER_CONTACT_H
#include "network/echo.h"
#include "pilot/movement/pose_wire.h"

/* The engine update can stop during the wait it requested. A worker
   may then check whether the pose path is back, but cannot publish a
   position, health or a combat sample. Different payload length, same
   disposable queue and ordering as a real pose. */
typedef struct {
    uint32_t clock, ack, replay;
} CPoseCheck;

_Static_assert(sizeof(CPoseCheck) == 12, "motion check ABI");

typedef struct {
    TcTrail trail;
    uint32_t heard;
    uint64_t path, data, sender;
} CPoseContact;

static inline void cp_answer(CPoseContact *s, uint32_t seq, uint32_t ack, bool check,
                             uint64_t sender, uint64_t now) {
    if (!seq || (s->heard && (int32_t)(seq - s->heard) <= 0))
        return;
    s->heard = seq;
    TcReceipt r = tc_receipt(&s->trail, ack, now);
    if (r.at > s->path)
        s->path = r.at;
    /* It takes an actual two-way pair to renew permission to play.
       A worker response is enough only to wake a suspended engine. */
    if (!check && !r.probe && r.at > s->data && sender) {
        s->data = r.at;
        s->sender = sender;
    }
}
#endif
