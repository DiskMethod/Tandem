#ifndef TANDEM_SUPPLY_POLICY_H
#define TANDEM_SUPPLY_POLICY_H

#include <stdbool.h>
#include <stdint.h>

/* One two-bit field per station, not a single party-wide ready flag.
   The remaining bits must be zero. A consumed request is not proof of
   inventory delivery; the local game reports that separately. */
enum {
    STATIONS = 3,
    SUPPLY_BITS = 2,
    SUPPLY_MASK = (1u << SUPPLY_BITS) - 1u,
    SUPPLY_USED_BITS = STATIONS * SUPPLY_BITS
};

enum SupplyStage { SUPPLY_ABSENT = 0, SUPPLY_PRESSED = 1, SUPPLY_OFFERED = 2, SUPPLY_CONSUMED = 3 };

_Static_assert(SUPPLY_USED_BITS <= 8, "station stages must fit in the story byte");

static inline enum SupplyStage supply_stage(uint8_t packed, unsigned station_index) {
    return (enum SupplyStage)((packed >> (station_index * SUPPLY_BITS)) & SUPPLY_MASK);
}

static inline uint8_t supply_bits(enum SupplyStage stage, unsigned station_index) {
    return (uint8_t)((unsigned)stage << (station_index * SUPPLY_BITS));
}

static inline bool supply_stages_valid(uint8_t packed, unsigned available_sites) {
    if (packed >> SUPPLY_USED_BITS)
        return false;
    for (unsigned i = 0; i < STATIONS; i++)
        if (supply_stage(packed, i) != SUPPLY_ABSENT && !(available_sites & (1u << i)))
            return false;
    return true;
}

/* An offer can persist across a peer entering the refill movie, but only
   for the same local handle. The caller rechecks the handle, press and
   attempt before consulting this rule. */
typedef struct {
    enum SupplyStage previous, peer;
    bool pressed;        // Our own press is still valid.
    bool polling;        // The local game is still checking this station.
    bool paired;         // Both living pilots can make a new offer.
    bool may_finish;     // This pilot may complete an already accepted offer.
    bool offered_before; // The same local handle previously made an offer.
} SupplyEvidence;

typedef struct {
    enum SupplyStage stage;
    bool finishing;
    bool grant;
} SupplyDecision;

static inline SupplyDecision supply_decide(SupplyEvidence seen) {
    bool finishing = seen.may_finish && seen.peer == SUPPLY_CONSUMED && seen.offered_before;
    bool peer_waiting = seen.peer == SUPPLY_PRESSED || seen.peer == SUPPLY_OFFERED;
    bool ready = seen.pressed && seen.polling && (finishing || (seen.paired && peer_waiting));
    bool agreed = seen.previous == SUPPLY_OFFERED && seen.peer == SUPPLY_OFFERED;
    return (SupplyDecision){
        .stage = ready          ? SUPPLY_OFFERED
                 : seen.pressed ? SUPPLY_PRESSED
                                : SUPPLY_ABSENT,
        .finishing = finishing,
        .grant = ready && seen.offered_before && (finishing || agreed),
    };
}

#endif
