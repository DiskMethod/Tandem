#ifndef STATION_ENCOUNTER_H
#define STATION_ENCOUNTER_H
/* A receipt means "I am still polling this exact, unpassed occurrence".
   Absence is UNKNOWN, not a negative. The sparse deny mask occupies only
   the otherwise illegal level bits of the typed actor tests. Its one
   placement is selected by the pinned rules, never by an incoming ID.
   The top 28 bits also qualify the host's positive history while
   the same live controller is observed. Never truncate a lifetime.
   This is not an additional packet, permission, failure or retry vote. */
_Static_assert(MAX_INPUTS == 164 && sizeof(((StoryFrame *)0)->level) == 24,
               "review the encounter receipt when the input catalog changes");

enum {
    EP_LIFE_SHIFT = MAX_INPUTS % 64,
    EP_MAX_LIFE = (1u << (64 - EP_LIFE_SHIFT)) - 1u,
    EP_REPEAT = 205,
    EP_RX = 360,
    EP_ROUND = 600,
    EP_FALLBACK = 12000
};

static inline unsigned ep_owner(const StoryFrame *frame) {
    return (unsigned)(frame->level[MAX_INPUTS / 64] >> EP_LIFE_SHIFT);
}

static inline bool ep_level(const StoryFrame *frame, unsigned i) {
    return i < MAX_INPUTS && !!(frame->level[i / 64] & (UINT64_C(1) << (i % 64)));
}

static inline bool ep_rule(const InputRule *rule) {
    return rule && (rule->kind == BOSS_EFFECT || rule->kind == BOSS_SHIELD) && rule->object
           && !phase_member(rule) && !story_phrase(rule);
}

static bool ep_airborne(const StoryFrame *frame) {
    return frame->live && frame->focus && frame->mode && frame->epoch && frame->saw_epoch
           && frame->duo.state == DUO_FLYING && frame->duo.echo && !frame->menu_mode && !frame->film
           && !frame->pause && !frame->retry && !frame->defeat && !frame->handoff && !frame->pending
           && !frame->plan.kind && !hall_retiring(&frame->hall);
}

static bool ep_shape(const StoryFrame *frame, const InputRule *rule, unsigned i, uint32_t *object) {
    if (!frame->host || !ep_airborne(frame) || !ep_owner(frame) || frame->hit[i] == 255
        || !ep_rule(rule) || (*object && *object != rule->object))
        return false;
    *object = rule->object;
    return true;
}

typedef struct {
    uint64_t first, last;
    uint32_t seq, life;
    bool confirmed, reported;
} EpEvidence;

/* A genuine one-frame host success can land on exactly the turn in
   which AC6 is rebuilding its actor list. Hold THE OBSERVATION, not
   the game, until we see the same living controller again. */
enum { EP_BRIEF = 255 };

typedef struct {
    uint64_t observed;
    uint32_t life;
    uint8_t ordinal;
} EpPulse;

typedef struct {
    uint64_t verified;
    uint32_t life, subject, published, sender;
    EpPulse pending[MAX_INPUTS];
} EpLedger;
#endif
