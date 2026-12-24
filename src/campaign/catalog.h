#ifndef TANDEM_STORY_CONTENT_H
#define TANDEM_STORY_CONTENT_H

#include "campaign/campaign.h"
#include "content/profile.h"
#include "content/mechanics.h"

/* These numbers refer only to this catalog, never a target address.
   Wire indices are qualified by STORY_TABLE plus the exact MissionParam ID. */
typedef struct {
    uint16_t id;
    uint8_t area, chapter, group, alt;
    uint16_t follow;
} Contract;

typedef struct {
    uint16_t mst, input, n_input, marker, n_marker, flag, n_flag, choice;
} Area;

enum InputKind {
    REGION = 1,
    RANGE_INPUT = 2,
    ACCESS_INT = 3,
    ACCESS_RATIO = 4,
    FILM_END = 5,
    ACCESS_DONE = 6,
    TARGET_INPUT = 7,
    BOSS_EFFECT = 8,
    BOSS_SHIELD = 9,
    BOSS_HEALTH = 10,
    WAVE_REGION = 11,
    WAVE_COUNT = 12,
    ASSET_BUTTON = 13,
    MAP_RIDE = 14
};

static inline bool story_encounter(unsigned kind) {
    return kind >= BOSS_EFFECT && kind <= WAVE_COUNT;
}

static inline bool story_level(unsigned kind) {
    return kind == REGION || kind == RANGE_INPUT || kind == TARGET_INPUT;
}

static inline bool story_access(unsigned kind) {
    return kind == ACCESS_INT || kind == ACCESS_RATIO || kind == ACCESS_DONE;
}

typedef struct {
    uint16_t event;
    uint8_t slot, kind, test, witness;
    /* Direct action prompts refer to a full physical-map entity, often
       outside the script map. No raw entity or button is sent on the wire. */
    uint32_t object, threshold;
} InputRule;

/* The eligibility proof is structural, not based on an event name.
   first is the position row followed by count-1 alternative locks. */
typedef struct {
    uint16_t mst, event;
    uint8_t first, count, group, either;
} PilotPhrase;

typedef struct {
    uint16_t mst, event;
    uint8_t slot, first, other, channel; /* local member indices, not instructions */
    uint32_t duration;
} PhaseChord;

/* Small witness values index local conditions. The reserved top values
   describe special handling; they do not name another input or actor. */
enum InputWitness {
    STAGE_BEGIN = 249,
    STAGE_ENGAGE = 250,
    WITNESS_OCCUPANCY = 251,
    WITNESS_PHASE = 252,
    WITNESS_PHRASE = 253,
    WITNESS_BOUNDARY = 254,
    WITNESS_TRAVEL = 255
};

static inline bool phase_member(const InputRule *rule) {
    return rule->witness == WITNESS_PHASE;
}

static inline bool story_phrase(const InputRule *rule) {
    return rule->witness == WITNESS_PHRASE;
}

static inline bool story_occupancy(const InputRule *rule) {
    return rule->kind == REGION && rule->witness == WITNESS_OCCUPANCY;
}

enum { SG_POLL = 1, SG_SOURCE = 2, SG_READY = 4, SG_DONE = 8 };

static inline bool story_unlock(const InputRule *rule) {
    return rule->kind == ACCESS_RATIO
           && (rule->witness == STAGE_BEGIN || rule->witness == STAGE_ENGAGE);
}

typedef struct {
    uint16_t mst, event, lead, finish;
    StagedGroup actors;
} OpeningRule;

typedef struct {
    uint16_t mst, input, signal;
} VisitRule;

static inline bool story_boundary(const InputRule *rule) {
    return rule->kind == REGION && (rule->witness == WITNESS_BOUNDARY || story_occupancy(rule));
}

typedef struct {
    uint16_t event, id;
} Marker;

typedef struct {
    uint16_t mission, opponent;
} Match;

typedef struct {
    uint16_t mst, script, ordinal;
} SupplySite;

/* Local condition identities; only ordinals are exchanged. 'test'
   packs both comparisons (bits 0..2 and 3..5) and count/ratio (bit 6).
   Guards are actor keys, with separate pulse-armor / AP-object witnesses. */
typedef struct {
    uint16_t first, count, limit;
} MomentSpan;

typedef struct {
    uint16_t event;
    uint8_t slot, kind, test;
    uint32_t subject, operand, value;
    uint16_t guard;
    uint8_t lead;
} MomentRule;

enum {
    MOMENT_CLOCK = 1,
    MOMENT_DELAY,
    MOMENT_HEALTH,
    MOMENT_POINTS,
    MOMENT_DEAD,
    MOMENT_EFFECT,
    MOMENT_SHIELD,
    MOMENT_REGION,
    MOMENT_RANGE,
    MOMENT_BREAK,
    MOMENT_GROUP,
    MOMENT_RESIDENT,
    MOMENT_LIMIT = 192
};

enum {
    MOMENT_WAYPOINT = 1,
    MOMENT_ALERT = 2,
    MOMENT_PULSE = 4,
    MOMENT_DEADLINE = 8,
    MOMENT_CODA = 16,
    MOMENT_STRIKE = 32,
    MOMENT_PAIR = 64,
    MOMENT_TIMED_WAVE = 128,
    CODA_TRACKS = 24,
    MOMENT_GUARD_ID = 0x3fff,
    MOMENT_GUARD_AP = 0x4000,
    MOMENT_GUARD_SHIELD = 0x8000
};

#include "content/tables/campaign/catalog.inc"
#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/openings.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/openings.inc"
#else
#define td_openings openings
#endif
/* The same player-region operation also drives doors and encounters.
   Classify the *resolved event and slot*, not an entire region or map. */
static const uint64_t local_exposures[] = {
#include "content/tables/campaign/exposure.inc"
};
_Static_assert(sizeof local_exposures / sizeof *local_exposures
                   == (sizeof sensors / sizeof *sensors + 63) / 64,
               "region policy length");

static inline bool personal_exposure(const Area *area, unsigned i) {
    if (!area || i >= area->n_input)
        return false;
    unsigned n = area->input + i;
    return !!(local_exposures[n / 64] & (UINT64_C(1) << (n % 64)));
}

/* A verified one-shot group on the same physical trigger. The game's
   wall controller depends on just the marker, not the combat start. */
typedef struct {
    uint16_t mst, region, marker, start, companion;
} OpenField;

static const OpenField open_fields[] = {
#include "content/tables/campaign/open_field.inc"
};

enum { JOINT_FIELD, FIRST_CROSSING, LAST_CROSSING };

static inline unsigned field_crossing(const Area *area, const InputRule *rule) {
    if (!area || !rule || rule->slot || rule->witness != WITNESS_BOUNDARY || !story_boundary(rule))
        return JOINT_FIELD;
    for (unsigned i = 0; i < sizeof open_fields / sizeof *open_fields; i++) {
        const OpenField *f = open_fields + i;
        if (f->mst != area->mst || f->region != rule->object)
            continue;
        if (f->marker == rule->event)
            return LAST_CROSSING;
        if (f->start == rule->event || f->companion == rule->event)
            return FIRST_CROSSING;
    }
    return JOINT_FIELD;
}

static inline const VisitRule *visit_for(const Area *area) {
    if (area)
        for (unsigned k = 0; k < sizeof visits / sizeof *visits; k++) {
            const VisitRule *v = &visits[k];
            if (v->mst == area->mst && v->input < area->n_input
                && story_occupancy(sensors + area->input + v->input))
                return v;
        }
    return NULL;
}

static inline const OpeningRule *opening_for(const Area *area) {
    if (area)
        for (unsigned k = 0; k < sizeof td_openings / sizeof *td_openings; k++) {
            const OpeningRule *o = &td_openings[k];
            if (o->mst == area->mst && o->lead < area->n_input && o->finish < area->n_input)
                return o;
        }
    return NULL;
}

static inline bool phase_actor(const MomentRule *rule) {
    return rule->lead == MOMENT_STRIKE || rule->lead == MOMENT_PAIR;
}

static inline const PhaseChord *phase_chord(const Area *area, const MomentRule *rule) {
    if (!area || rule->kind != MOMENT_GROUP
        || (!phase_actor(rule) && rule->lead != MOMENT_TIMED_WAVE))
        return NULL;
    for (unsigned i = 0; i < sizeof phase_chords / sizeof *phase_chords; i++) {
        const PhaseChord *g = phase_chords + i;
        if (g->mst == area->mst && g->event == rule->event && g->slot == rule->slot)
            return g;
    }
    return NULL;
}

typedef struct {
    uint16_t mst, sensor, event, actor, lock; /* sensor is global; lock is a local sibling event */
} LiftGate;

#include "content/tables/campaign/lifts.inc"

typedef struct {
    uint16_t mst, sensor, event, actor;
    uint32_t placement;
    uint8_t single;
} DoorSite;

#if TD_GAMEPLAY == 2
#include "content/overhauls/inferno/doors.inc"
#else
#include "content/tables/campaign/doors.inc"
#endif

enum { DOOR_SITES = sizeof doors / sizeof *doors };

static inline const DoorSite *single_door(const Area *area, const InputRule *rule) {
    if (!area || !rule || !story_access(rule->kind) || rule->threshold || rule->witness)
        return NULL;
    for (unsigned j = 0; j < DOOR_SITES; j++) {
        const DoorSite *d = doors + j;
        if (d->single && d->mst == area->mst && d->sensor >= area->input
            && d->sensor < area->input + area->n_input && sensors + d->sensor == rule
            && d->actor == rule->object && d->event == rule->event)
            return d;
    }
    return NULL;
}

static inline const LiftGate *story_lift(const InputRule *rule) {
    if (rule->kind != ACCESS_INT || rule->slot || rule->test || rule->threshold)
        return NULL;
    for (unsigned j = 0; j < sizeof lifts / sizeof *lifts; j++) {
        const LiftGate *g = lifts + j;
        if (g->sensor < sizeof sensors / sizeof *sensors && rule == sensors + g->sensor
            && rule->event == g->event && rule->object == g->actor)
            return g;
    }
    return NULL;
}

/* A button normally shares one activation. A moving cabin also requires
   boarding. Identify the specific control and asset, not the whole map. */
typedef struct {
    uint16_t mst, sensor, event;
    uint32_t button, asset, cell;
    int32_t x, y, z, inside;
} AssetCabin;

#include "content/tables/campaign/cabins.inc"

static inline const AssetCabin *story_cabin(const InputRule *rule) {
    if (rule->kind != ASSET_BUTTON || rule->slot || rule->test || rule->witness)
        return NULL;
    for (unsigned i = 0; i < sizeof asset_cabins / sizeof *asset_cabins; i++) {
        const AssetCabin *cabin = asset_cabins + i;
        if (cabin->sensor < sizeof sensors / sizeof *sensors && rule == sensors + cabin->sensor
            && rule->event == cabin->event && rule->object == cabin->asset
            && rule->threshold == cabin->button)
            return cabin;
    }
    return NULL;
}

static inline bool lift_input(const InputRule *rule) {
    return rule->kind == MAP_RIDE || story_lift(rule) != NULL || story_cabin(rule) != NULL;
}

static inline bool story_travel(const InputRule *rule) {
    return (rule->kind == ACCESS_DONE && rule->witness == WITNESS_TRAVEL) || lift_input(rule);
}

/* Physical-map event and control share their full map prefix. Not
   interchangeable with the same low event number in a mission script. */
static inline uint32_t ride_cell(const InputRule *rule) {
    uint32_t map = rule->object / 10000u;
    return ((map / 100u) << 24) | ((map % 100u) << 16);
}

static inline int lift_lock(const Area *area, const InputRule *q) {
    if (q->kind != ACCESS_RATIO || q->slot || q->test != 1 || q->threshold != 0x3f800000)
        return -1;
    for (unsigned j = 0; j < sizeof lifts / sizeof *lifts; j++) {
        const LiftGate *g = lifts + j;
        if (area->mst == g->mst && q->event == g->lock && q->object == g->actor
            && g->sensor >= area->input && g->sensor < area->input + area->n_input
            && story_lift(sensors + g->sensor) == g)
            return g->sensor - area->input;
    }
    return -1;
}

typedef struct {
    uint16_t mst, controller, component;
    uint8_t arm, gate, echo, aux;
    uint16_t opened, passed;
    uint8_t sensor, left, right;
} Passage;

#if TD_GAMEPLAY == 2
#include "content/overhauls/inferno/transit.inc"
#else
#include "content/tables/campaign/transit.inc"
#endif

static inline const Passage *passage_for(const Area *area) {
    if (area)
        for (unsigned k = 0; k < sizeof passages / sizeof *passages; k++)
            if (passages[k].mst == area->mst)
                return passages + k;
    return NULL;
}

static inline bool passage_site(const Passage *r, unsigned site) {
    return r && (site == r->gate || site == r->echo || site == r->aux);
}

static inline const PilotPhrase *phrase_rule(const Area *area, unsigned event) {
    for (unsigned j = 0; j < sizeof(pilot_phrases) / sizeof(*pilot_phrases); j++)
        if (pilot_phrases[j].mst == area->mst && pilot_phrases[j].event == event)
            return pilot_phrases + j;
    return NULL;
}

typedef struct {
    uint32_t script;
    uint16_t mst, successor;
    uint8_t first, count, ending;
} SequenceArea;

typedef struct {
    uint16_t first, count;
} MilestoneSpan;

typedef struct {
    uint16_t event;
    uint8_t slot, command, conjunction;
} MilestoneRule;

#include "content/tables/campaign/sequence.inc"

typedef struct {
    uint16_t mst, first, count;
} RadioSpan;

typedef struct {
    uint32_t line;
    uint16_t event;
} RadioRule;

#include "content/tables/campaign/radio.inc"

typedef struct {
    uint32_t mission, before, after;
    uint8_t start_group, end_group;
} ReelSpec;

#include "content/tables/campaign/reels.inc"
#ifndef TD_EVENT_LAYOUT
#define TD_EVENT_LAYOUT 0u
#endif
#define STORY_SCHEMA \
    (STORY_TABLE ^ SEQUENCE_TABLE ^ WAVE_TABLE ^ REEL_TABLE ^ RADIO_TABLE ^ TD_EVENT_LAYOUT)

enum {
    CONTRACTS = sizeof contracts / sizeof *contracts,
    AREAS = sizeof areas / sizeof *areas,
    MAX_INPUTS = 164,
    FLAG_WORDS = 2,
    RADIO_LIMIT = 48
};

_Static_assert(CONTRACTS == TD_COUNT_CONTRACTS && CONTRACTS < 64 && AREAS == TD_COUNT_AREAS,
               "unexpected catalog");
_Static_assert(sizeof reel_specs / sizeof *reel_specs == CONTRACTS, "movie catalog");
_Static_assert(sizeof moment_spans / sizeof *moment_spans == AREAS, "incomplete scene index");
_Static_assert(sizeof sequence_areas / sizeof *sequence_areas == AREAS,
               "incomplete sequence index");
_Static_assert(sizeof common_films / sizeof *common_films == TD_COUNT_COMMON_FILMS,
               "unexpected common movie count");
_Static_assert(sizeof milestone_spans / sizeof *milestone_spans == AREAS, "incomplete ESD gates");
_Static_assert(sizeof milestones / sizeof *milestones == TD_COUNT_MILESTONES,
               "unexpected ESD gate count");
_Static_assert(sizeof radio_spans / sizeof *radio_spans == AREAS
                   && sizeof radio_rules / sizeof *radio_rules == TD_COUNT_RADIO_RULES,
               "unexpected radio handoffs");
_Static_assert(sizeof arena_matches / sizeof *arena_matches == TD_COUNT_ARENA_MATCHES,
               "unexpected NPC Arena");
#define ALL_CONTRACTS TD_PROGRESS_MASK

/* Adjacent members of a single native OR share one rendezvous. */
static inline unsigned boundary_key(const Area *area, unsigned i) {
    const InputRule *rule = &sensors[area->input + i];
    while (i && story_boundary(rule - 1) && rule[-1].event == rule->event
           && rule[-1].slot == rule->slot) {
        --i;
        --rule;
    }
    return i;
}

static inline bool arena_opponent(int32_t mission, uint16_t opponent) {
    for (unsigned i = 0; i < sizeof arena_matches / sizeof *arena_matches; i++)
        if (arena_matches[i].mission == mission && arena_matches[i].opponent == opponent)
            return true;
    return false;
}

static inline const Contract *contract(int32_t id) {
    unsigned a = 0, b = CONTRACTS;
    while (a < b) {
        unsigned m = (a + b) / 2;
        if (id == contracts[m].id)
            return &contracts[m];
        if (id < contracts[m].id)
            b = m;
        else
            a = m + 1;
    }
    return NULL;
}

static inline const Area *story_map(int32_t id) {
    const Contract *x = contract(id);
    return x ? &areas[x->area] : NULL;
}

static inline uint64_t bit_for(int32_t id) {
    return td_progress_bit(id);
}

static inline uint32_t story_map_base(const Area *area) {
    return (210000u + area->mst) * 10000u;
}

static inline bool map_key(const Area *area, uint32_t key) {
    return area && (key >> 24) == 1 && ((key >> 16) & 255) == (unsigned)area->mst / 100
           && ((key >> 8) & 255) == (unsigned)area->mst % 100;
}

static inline bool story_marker(const Area *area, uint16_t marker) {
    if (area)
        for (unsigned i = 0; i < area->n_marker; i++)
            if (markers[area->marker + i].id == marker)
                return true;
    return false;
}

/* Common slots occupy the unused tail of the specific area's input array.
   Never index another map's sensors by appending a common event ordinal. */
static inline const SequenceArea *sequence_area(const Area *area) {
    if (!area)
        return NULL;
    const SequenceArea *s = &sequence_areas[area - areas];
    return area->mst == s->mst && area->n_input + s->count <= MAX_INPUTS ? s : NULL;
}

static inline const InputRule *story_rule(const Area *area, unsigned i) {
    if (!area)
        return NULL;
    if (i < area->n_input)
        return &sensors[area->input + i];
    const SequenceArea *s = sequence_area(area);
    i -= area->n_input;
    return s && i < s->count ? &common_films[s->first + i] : NULL;
}

static inline int rule_index(const Area *area, const InputRule *q) {
    unsigned lo = 0, hi = area->n_input;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (sensors[area->input + mid].event < q->event)
            lo = mid + 1;
        else
            hi = mid;
    }
    for (; lo < area->n_input; lo++) {
        const InputRule *rule = &sensors[area->input + lo];
        if (rule->event != q->event)
            break;
        if (rule->slot == q->slot && rule->kind == q->kind && rule->test == q->test
            && rule->object == q->object && rule->threshold == q->threshold)
            return (int)lo;
    }
    if (q->kind == FILM_END && !q->test && !q->object && !q->threshold) {
        const SequenceArea *s = sequence_area(area);
        if (s)
            for (unsigned i = 0; i < s->count; i++) {
                const InputRule *r = &common_films[s->first + i];
                if (r->event == q->event && r->slot == q->slot)
                    return area->n_input + (int)i;
            }
    }
    return -1;
}

static inline uint64_t group_mask(const Contract *c) {
    uint64_t mask = 0;
    if (c && c->group)
        for (unsigned i = 0; i < CONTRACTS; i++)
            if (contracts[i].group == c->group)
                mask |= bit_for(contracts[i].id);
    return mask;
}
#endif
