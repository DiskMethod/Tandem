#ifndef TANDEM_STORY_SCORE_H
#define TANDEM_STORY_SCORE_H

/* A score entry joins ONE locally compiled condition to ONE actor's
   publication history. No ID selected by a remote message is passed to
   AC6. In particular there is no AP, operand, effect ID, action, group,
   result, side effect or program counter in this channel. */
enum {
    SC_PACKET = 68,
    SC_ROWS = 24,
    SC_SEND = 48,
    SC_FRESH = 265,
    SC_HOLD = 118,
    SC_ABOVE = 1,
    SC_CROSS,
    SC_EFFECT,
    SC_PHASE,
    SC_ORDER,
    SC_PHASES = MOMENT_LIMIT,
    SC_ORDERS = SC_PHASES + MAX_INPUTS,
    SC_SITES = SC_ORDERS + WAVE_LIMIT
};

typedef struct {
    uint32_t life, frame, phase, seen;
    uint16_t site;                            /* receipt index, not an operand offset */
    uint8_t cycle, kind, fields, reserved[3]; /* required observation classes, never values */
} ScoreRow;

typedef struct {
    uint64_t room, host, wing, ticket, stamp;
    uint32_t table, scene, sequence;
    uint16_t mission;
    uint8_t count, version;
    ScoreRow row[SC_ROWS];
} ScorePacket;

_Static_assert(sizeof(ScoreRow) == 24 && offsetof(ScorePacket, row) == 56
                   && sizeof(ScorePacket) <= 1000 && MOMENT_LIMIT <= 256 && WAVE_LIMIT < 65536
                   && MAX_INPUTS <= 256,
               "actor cuts");

typedef struct {
    ScoreRow value;
    uint64_t at, stamp;
    uint32_t paired; /* freeze the second frame, never chase a moving target */
} ScoreReceipt;

typedef struct {
    ScoreRow value;
    uint64_t at, sent, after;
    uint32_t body;
    uint16_t entity, placement;
    unsigned copies;
} ScorePost;

typedef struct {
    uint64_t seen, above, first, poll;
    uint32_t life, body, before, edge, after;
    bool low;
} ScoreCrossing;

typedef struct {
    ScoreReceipt peer[SC_SITES];
    ScorePost offer[SC_SITES];
    ScoreCrossing crossing[MOMENT_LIMIT];

    struct {
        uint64_t since;
        uint8_t n;
    } wait[MAX_INPUTS];

    uint64_t turn, source, valid, diagnostic;
    uint32_t sent, received;
    unsigned cursor, credits, delayed, eligible, passes, missed, waves;
} ScoreBook;

enum ScoreDecision { SC_STOCK, SC_DEFER, SCORE_RECOVER_LEVEL };

static inline unsigned sc_slot(unsigned kind, unsigned site) {
    return site + (kind == SC_ORDER ? SC_ORDERS : kind == SC_PHASE ? SC_PHASES : 0);
}

static inline bool sc_effect(const MomentRule *rule) {
    return rule && rule->kind == MOMENT_EFFECT && rule->test == 1 && !rule->guard && !rule->lead
           && rule->subject >= 200 && rule->subject < 5000 && rule->operand
           && rule->operand != UINT32_MAX && rule->value == 0x3f800000u;
}

static inline bool sc_order(const WaveRule *r) {
    /* A stream/show order can be the prerequisite for a living body.
       Do not require its consequence before admitting the prerequisite. */
    return r && (r->verb == WO_AI || r->verb == WO_PATROL || r->verb == WO_POINT);
}

static inline bool sc_covers(const WorldStep *v, const ScoreRow *r) {
    return v->life && v->life == r->life && v->incarnation && r->frame && v->frame >= r->frame
           && v->ap && v->ap <= v->maximum
           && world_phase_covers(v->phase, v->fields, r->phase, r->fields);
}

static inline bool sc_match(const ScoreRow *a, const ScoreRow *b) {
    return a->life == b->life && a->frame == b->frame && a->phase == b->phase
           && a->fields == b->fields && a->kind == b->kind && a->cycle == b->cycle
           && a->site == b->site;
}

/* Only the same positive-AP side change in our own game counts.
   The crossing must be from a witnessed high, into a live low,
   with a subsequent advancing actor frame. Repair, body replacement
   or an observation gap clears the crossing. */
static inline bool sc_sample(ScoreCrossing *x, const MomentRule *rule, const WorldStep *v,
                             uint64_t now) {
    if (!ed_level(rule) || !v->frame || !v->life || !v->incarnation || !v->ap || v->ap > v->maximum
        || !now) {
        *x = (ScoreCrossing){0};
        return false;
    }
    if (x->life != v->life || x->body != v->incarnation || !x->seen || now < x->seen
        || now - x->seen > 390 || v->frame < x->after || v->frame < x->before)
        *x = (ScoreCrossing){.life = v->life, .body = v->incarnation};
    x->seen = now;
    float limit;
    memcpy(&limit, &rule->operand, sizeof limit);
    float ap = (float)v->ap / (float)v->maximum;
    x->low = rule->test == 3 ? ap < limit : ap <= limit;
    if (!x->low) {
        x->first = x->edge = x->after = 0;
        x->above = now;
        x->before = v->frame;
        return false;
    }
    if (!x->above || now < x->above || (!x->first && now - x->above > 550) || v->frame <= x->before)
        return false;
    if (!x->first) {
        x->first = now;
        x->edge = v->frame;
    }
    x->after = v->frame;
    return v->frame > x->edge && now >= x->first && now - x->first >= 34 && now - x->first <= 1700;
}
#endif
