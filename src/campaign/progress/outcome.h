#ifndef TANDEM_STORY_OUTCOME_H
#define TANDEM_STORY_OUTCOME_H

/* ESD observations describe requests made by this copy, never permission
   to set a bit. E.g. 221(-1,1,1) still goes through a replay/writer guard.
   The per-attempt stamp is for correlation only, never a progress witness. */
enum {
    ESD_BEGIN = 1,
    ESD_END = 2,
    ESD_CLEAR = 4,
    ESD_OFFER = 8,
    ESD_RESULTS = 16,
    ESD_OTHER = 32,
    ESD_FOLLOW = 64,
    ESD_CYCLE = 128
};

typedef struct {
    uint32_t stamp;
    uint16_t id;
    uint8_t mode, edges;
} OutcomeWire;

_Static_assert(sizeof(OutcomeWire) == 8, "outcome ABI");

enum { NEXT_NONE, NEXT_CHAIN, NEXT_CYCLE };

enum { PROMPT_NONE, PROMPT_OPEN, PROMPT_TAKEN, PROMPT_REQUEST };

typedef struct {
    uint64_t token, epoch, when, chain_at;
    uint64_t expected, required, settled, fresh_claims;
    /* Local, admitted itinerary. Unlike fresh_claims, this cannot span
       two independent garage selections, even in one session. */
    uint64_t chain_claims;
    uint16_t chain_leg;
    uint32_t origin, chapter, expected_cycle, from_cycle, from_chapter, claim_cycle;
    uint32_t verified_turn; /* local clear seen in its original journal, not a new-cycle bit */
    uint16_t source, finish_seen;
    uint8_t path, losses;
    unsigned last;
    bool warned, chain_warned, rolled, entered_uncleared;
} OutcomeWork;

static bool outcome_valid(const OutcomeWire *r) {
    if (!r->stamp)
        return !r->id && !r->mode && !r->edges;
    const Contract *x = contract(r->id);
    if (!x || (r->mode != MODE_STORY && r->mode != MODE_REPLAY))
        return false;
    const SequenceArea *s = sequence_area(&areas[x->area]);
    if (!s)
        return false;
    if ((r->edges & ESD_FOLLOW)
        && (r->mode != MODE_STORY || !x->follow || s->successor != x->follow))
        return false;
    if ((r->edges & ESD_CYCLE) && (!s->ending || r->mode != MODE_STORY))
        return false;
    return true;
}

static bool outcome_code(uint32_t op) {
    return op == 218 || op == 219 || op == 221 || op == 225 || op == 253 || op == 254;
}

static bool mission_source(TandemRead read, uintptr_t image, uint16_t id, uintptr_t owner,
                           bool query) {
    const Area *area = story_map(id);
    const SequenceArea *s = sequence_area(area);
    uintptr_t mgr;
    uint32_t map, script, subject, source, mission;
    /* Require two independent mission fields and a matching owner. A door or NPC command on the
     * same map is not a mission result. */
    return s && read && story_ptr(read, owner, 0, image + (query ? 0x3b82e10 : 0x3b84108))
           && GET(owner, 8, mgr) && story_ptr(read, mgr, query ? 0x40 : 0x48, owner)
           && GET(mgr, 0x50, source) && source == s->script && GET(mgr, 0x54, subject)
           && subject == id && GET(mgr, 0x74, map) && map_key(area, map)
           && GET(owner, query ? 0x10 : 0x18, script) && script == source
           && GET(owner, query ? 0x14 : 0x1c, mission) && mission == id
           && story_ptr(read, owner, 8, mgr);
}

static bool outcome_source(TandemRead read, uintptr_t image, uint16_t id, uintptr_t owner) {
    return mission_source(read, image, id, owner, false);
}

static uint8_t outcome_edge(uint64_t token, const StoryTalkCall *call) {
    if (!token || call->query)
        return 0;
    const Contract *x = contract((uint16_t)token);
    if (!x)
        return 0;
    const SequenceArea *s = sequence_area(&areas[x->area]);
    unsigned mode = (token >> 16) & 255;
    switch (call->code) {
        case 218:
            return !call->argc ? ESD_BEGIN : 0;
        case 219:
            return !call->argc ? ESD_END : 0;
        case 221:
            if (call->argc != 3 || call->known != 7 || call->arg[0] != -1 || call->arg[2] != 1)
                return 0;
            return call->arg[1] == 1 ? ESD_CLEAR : call->arg[1] == 0 ? ESD_OFFER : 0;
        case 225:
            if (call->argc != 3 || !(call->known & 1))
                return 0;
            return call->arg[0] == 0 ? ESD_RESULTS : call->arg[0] == 1 ? ESD_OTHER : 0;
        case 253:
            return mode == MODE_STORY && s && x->follow && s->successor == x->follow
                           && call->argc == 1 && call->known == 1 && call->arg[0] == x->follow
                       ? ESD_FOLLOW
                       : 0;
        case 254:
            return mode == MODE_STORY && s && s->ending && !call->argc ? ESD_CYCLE : 0;
        default:
            return 0;
    }
}

static void outcome_record(uint64_t token, uint8_t edge) {
    if (!token || !edge || callback_now() >= atomic_load(&bridge.outcome_until))
        return;
    uint64_t v = atomic_load(&bridge.outcome);
    while ((v >> 8) == token && !(v & edge)) {
        if (atomic_compare_exchange_weak(&bridge.outcome, &v, v | edge))
            return;
    }
}

/* 2147483642:2 in all 53 mission ESDs. These are observations of
   inputs to the result machine, not a conclusion about what killed an
   AC. In particular, 119 writes a PARENT slot; f202 reads the current
   slot. Seeing one does not prove the other. Keep this local and
   separate from the outcome ABI, 221/225, and progression decisions. */
enum {
    PATH_AP = 1,
    PATH_STATUS = 2,
    PATH_READ_FAIL = 4,
    PATH_CALL_FAIL = 8,
    PATH_READ_WIN = 16,
    PATH_CALL_WIN = 32,
    PATH_BLOCK = 64,
    PATH_FLAG = 128
};

static bool result_candidate(int32_t value) {
    return value == 1 || value == 10 || value == 11;
}

#include "content/tables/campaign/loss.inc"

/* A condition read near a route to 119(11) is not a command or cause.
   Several branches are compound; pilots may also complete the mission.
   Record the first affirmative observation per input and attempt only. */
static const uint16_t *loss_flags(uint16_t id) {
    const Area *area = story_map(id);
    if (area)
        for (unsigned i = 0; i < sizeof loss_inputs / sizeof *loss_inputs; i++)
            if (loss_inputs[i][0] == area->mst)
                return loss_inputs[i] + 1;
    return NULL;
}

static void loss_record(uint64_t token, int32_t key) {
    if (!token || key <= 0 || key >= 10000 || callback_now() >= atomic_load(&bridge.outcome_until)
        || (atomic_load(&bridge.outcome) >> 8) != token)
        return;
    const uint16_t *ids = loss_flags((uint16_t)token);
    if (ids)
        for (unsigned n = 0; n < 4 && ids[n]; n++)
            if (ids[n] == key) {
                uint64_t raw = atomic_load(&bridge.loss_reads), bit = 1u << n;
                while (raw >> 8 == token && !(raw & bit))
                    if (atomic_compare_exchange_weak(&bridge.loss_reads, &raw, raw | bit))
                        break;
                return;
            }
}

static uint8_t path_bit(const StoryTalkCall *call, int32_t value) {
    if (!call->query) {
        if (call->code != 119 || call->argc != 1 || call->known != 1)
            return 0;
        return call->arg[0] == 11 ? PATH_CALL_FAIL : call->arg[0] == 10 ? PATH_CALL_WIN : 0;
    }
    if (!call->argc && !call->known) {
        if (call->code == 202)
            return value == 11 ? PATH_READ_FAIL : value == 10 ? PATH_READ_WIN : 0;
        return call->code == 27 && value == 1 ? PATH_AP : 0;
    }
    if (value != 1 || call->argc != 1 || call->known != 1)
        return 0;
    if (call->code == 319 && call->arg[0] == 116)
        return PATH_STATUS;
    if (call->code == 15)
        return call->arg[0] == 8019 ? PATH_BLOCK : call->arg[0] == 5051 ? PATH_FLAG : 0;
    return 0;
}

static void path_record(uint64_t token, uint8_t edge) {
    if (!token || !edge || callback_now() >= atomic_load(&bridge.outcome_until)
        || (atomic_load(&bridge.outcome) >> 8) != token)
        return;
    uint64_t v = atomic_load(&bridge.result_path);
    while ((v >> 8) == token && !(v & edge)) {
        if (atomic_compare_exchange_weak(&bridge.result_path, &v, v | edge))
            return;
    }
}

static void inspect_result(TandemRead read, uintptr_t image, uint64_t token, uintptr_t owner,
                           uintptr_t args, int query, int32_t value) {
    if (query != 27 && query != 202 && query != 319 && query != 15)
        return;
    if (query == 202 ? value != 11 && value != 10 : value != 1)
        return;
    StoryTalkCall call = {.code = (uint32_t)query, .query = 1};
    if (!talk_args(read, image, args, &call))
        return;
    uint8_t bit = path_bit(&call, value);
    if (bit && !(atomic_load(&bridge.result_path) & bit)
        && mission_source(read, image, (uint16_t)token, owner, true))
        path_record(token, bit);
}
#endif
