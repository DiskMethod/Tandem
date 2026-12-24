#ifndef TANDEM_AC6_CHANNEL_H
#define TANDEM_AC6_CHANNEL_H
#include "ui/ac6/commands.h"
#include <stdatomic.h>

/* Game side. No waits, heap, callbacks or I/O while the channel is held.
   Never send a game pointer across this boundary. */
typedef struct {
    _Atomic(uint64_t) owner, menu_at, toast_at, contact_at, accepted_notice;
    _Atomic(uint64_t) title_at, garage_at, activation;
    _Atomic(unsigned) foyers;
    _Atomic(unsigned) mounted[AC_SCREENS], opened, submitted, back, pages, dropped, refused;
    _Atomic(unsigned) toasts, yielded, seen;
    _Atomic(unsigned) contacts, directions, occupied, contact_slot;
    _Atomic(unsigned) watching;
} AcCounters;

extern AcCounters ac_meter;
bool ac_frame(AcFrame *out);
bool ac_prompt_active(uint64_t key, uint64_t now);
bool ac_contact_sample(AcAlly *ally, uint64_t *context);
bool ac_post(const AcRequest *input);
#endif
