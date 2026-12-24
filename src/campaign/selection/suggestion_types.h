#ifndef TANDEM_SUGGESTION_H
#define TANDEM_SUGGESTION_H

enum { NOMINATE = 66 };

typedef struct {
    uint64_t room, from, to, visit, cleared, locked, available;
    uint32_t cycle, chapter, seq;
    uint16_t id;
    uint8_t mode, reply;
} NominationWire;

_Static_assert(sizeof(NominationWire) == 72, "advisory nomination");

typedef struct {
    NominationWire message;
    uint64_t tx, created, shown, host_visit, list;
    uint32_t newest;
    bool ack, reply, withdraw;
    char title[160];
} Nomination;

static bool suggestion_receive(const Campaign *, const void *, size_t);

/* Never sent. Only a physical activation in this pilot's own live list
   can create this. A nomination, an ACK and the cursor cannot set it. */
typedef struct {
    Journal book;
    uint64_t visit, mask, room, epoch, other;
    uint32_t ticket;
    uint16_t id;
    uint8_t mode;
} LocalChoice;
#endif
