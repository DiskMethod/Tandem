#ifndef TANDEM_STORY_DIRECTOR_H
#define TANDEM_STORY_DIRECTOR_H

/* A native condition and an actor's life are separate clocks. Tie a
   *first*, direct main wait to the ordered lives behind its subject.
   This vocabulary covers explicit AP-zero and death counts. No floats
   estimated from AP, no OR/AND constituents, health-ratio thresholds,
   timer, asset, shield, success flag, failure, or script instruction. */
enum {
    ED_PACKET = 67,
    ED_ROWS = 3,
    ED_PENDING = 1,
    ED_CONCLUDED = 2,
    ED_SEND = 58,
    ED_FRESH = 235,
    ED_GRANT = 110
};

typedef struct {
    uint32_t life[WORLD_GROUP_BITS], frame[WORLD_GROUP_BITS], ended;
    uint8_t site, cycle, count, state;
} EdRow;

typedef struct {
    uint64_t room, host, wing, ticket, stamp;
    uint32_t table, scene, sequence;
    uint16_t mission;
    uint8_t count, version;
    EdRow row[ED_ROWS];
} EdPacket;

_Static_assert(sizeof(EdRow) == 264 && offsetof(EdPacket, row) == 56 && sizeof(EdPacket) <= 1000,
               "bounded native encounter receipts");

/* The ordinary packet remains byte-for-byte the small-group format.
   One wide observation can occupy up to three packets, sent only on
   an actual mismatch. No truncated, approximate or hashed life vector. */
enum { ED_PART = 70, ED_HISTORY = 1 + (ED_FRESH + ED_SEND - 1) / ED_SEND };

typedef struct {
    uint16_t members;
    uint8_t first, reserved[5];
    EdPacket packet;
} EdPart;

typedef struct {
    EdRow page[WORLD_GROUP_WORDS];
    uint64_t source, at, token, ticket, room;
    uint32_t sequence, scene;
    uint16_t members;
    uint8_t mask, site, state;
} EdSeries;

_Static_assert(offsetof(EdPart, packet) == 8 && sizeof(EdPart) <= 1000 && WORLD_GROUP_WORDS == 8
                   && WORLD_COHORT == 256,
               "director group pages");

typedef struct {
    EdRow value;
    uint64_t at, source;
    uint8_t series; /* one-based ring slot, zero is an ordinary observation */
    bool pair;
} EdObservation;

typedef struct {
    EdObservation heard[MOMENT_LIMIT];
    /* At most one group per publication. Keep more slots than the entire
       freshness window. Older history never creates a permission. */
    EdSeries recent[ED_HISTORY];
    unsigned next;
    uint64_t observed[MOMENT_LIMIT], requested[MOMENT_LIMIT], published, source;
    uint32_t sent, received;
    unsigned cursor;
} EdBoard;

static inline uint32_t ed_mask(unsigned n) {
    return n == 32 ? UINT32_MAX : n && n < 32 ? (UINT32_C(1) << n) - 1u : 0;
}

/* A different, strictly live condition. Single named actor, exact
   positive ratio, count of one. No death, compound or remaining test. */
static inline bool ed_level(const MomentRule *rule) {
    return rule && !rule->lead && !rule->guard && rule->kind == MOMENT_HEALTH
           && rule->subject >= 200 && rule->subject < 5000 && (rule->test == 3 || rule->test == 5)
           && rule->operand > 0 && rule->operand < 0x3f800000u && rule->value == 0x3f800000u;
}

static inline bool ed_direct(const MomentRule *rule) {
    if (!rule || rule->lead || rule->guard || rule->operand || rule->subject < 200
        || rule->subject >= 8000 || (rule->test & 64))
        return false;
    if (rule->kind == MOMENT_DEAD) {
        if (rule->test != 1 && rule->test != 33 && rule->test != 0 && rule->test != 40)
            return false;
    } else if (rule->kind == MOMENT_HEALTH || rule->kind == MOMENT_POINTS) {
        if (rule->test != 0 && rule->test != 5 && rule->test != 32 && rule->test != 37
            && rule->test != 2 && rule->test != 42)
            return false;
    } else
        return false;
    if (!rule->value)
        return rule->kind == MOMENT_DEAD ? !(rule->test & 1) : (rule->test & 7) == 2;
    /* Count is a positive exactly representable integer, not a ratio. */
    if (rule->value < 0x3f800000u || rule->value > 0x43800000u)
        return false;
    unsigned shift = 150u - (rule->value >> 23);
    return !(rule->value & ((1u << shift) - 1u));
}

/* Count only already-validated member bits. The count is *derived*
   here, never supplied as a substitute for the ordered life vector. */
static inline bool ed_result(const MomentRule *rule, unsigned state, unsigned size,
                             unsigned number) {
    if (!ed_direct(rule) || !size || size > WORLD_COHORT || number > size)
        return false;
    unsigned wanted =
        !rule->value ? 0 : ((rule->value & 0x7fffffu) | 0x800000u) >> (150u - (rule->value >> 23));
    if (wanted > size)
        return false;
    bool remaining = rule->kind == MOMENT_DEAD ? !(rule->test & 1) : (rule->test & 7) == 2;
    if (state == ED_PENDING)
        return number < (remaining ? size - wanted : wanted);
    if (state != ED_CONCLUDED || number != size)
        return false;
    if (remaining)
        number = size - number;
    switch (rule->test >> 3) {
        case 0:
            return number == wanted;
        case 4:
            return number >= wanted;
        case 5:
            return number <= wanted;
        default:
            return false;
    }
}
#endif
