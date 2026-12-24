#ifndef TANDEM_BOARDING_POLICY_H
#define TANDEM_BOARDING_POLICY_H

#include <stdbool.h>
#include <stdint.h>

/* These values travel in one byte. They describe what this pilot observed,
   not instructions for the partner's game. Never reuse a departure receipt
   for the next ride, even on a map with two identical-looking elevators. */
enum BoardingStage {
    BOARDING_ABSENT = 0,
    BOARDING_PRESENT = 1,
    BOARDING_BOTH_PRESENT = 2,
    BOARDING_DEPARTED = 3
};

/* Zero denotes "no interaction" on the wire. Input zero is a real site. */
static inline unsigned boarding_site_id(unsigned input_index) {
    return input_index + 1;
}

static inline unsigned boarding_observe(bool present, bool partner_at_same_site) {
    if (!present)
        return BOARDING_ABSENT;
    return partner_at_same_site ? BOARDING_BOTH_PRESENT : BOARDING_PRESENT;
}

/* A disabled pilot cannot walk back to the switch or try the trip alone.
   Let that script consume its grant first. A readiness ACK only says the
   event was polled recently; it can unload before the next poll. */
static inline bool boarding_partner_ready(unsigned peer_stage, bool peer_down) {
    return peer_down ? peer_stage == BOARDING_DEPARTED : peer_stage >= BOARDING_BOTH_PRESENT;
}

/* A lift can close the instant the condition fires. Require one more
   confirmed local observation there. A launch pad can already be playing
   its film on the first machine by the time the second sees the receipt. */
static inline bool boarding_can_depart(unsigned current, unsigned peer_stage, bool lift,
                                       bool confirmed_last_update) {
    return current == BOARDING_BOTH_PRESENT && peer_stage >= BOARDING_BOTH_PRESENT
           && (!lift || confirmed_last_update);
}

#endif
