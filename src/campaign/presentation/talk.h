#ifndef TANDEM_STORY_TALK_H
#define TANDEM_STORY_TALK_H

#include "game/map_directory.h"
#include "campaign/interactions/wing_access.h"
#include "campaign/interactions/supply_policy.h"
#include "field/access.h"

/* Local ESD assembly handlers. The call summary and any borrowed object
   identity are valid for this callback only. No pointers to game objects
   are handed to a peer or retained as action arguments. */
static _Atomic(StoryTalkHandler) talk_after;
static _Atomic(StoryButtonHandler) button, button_pending;

void story_talk_handler(StoryTalkHandler after) {
    atomic_store(&talk_after, after);
}

void story_button_handler(StoryButtonHandler admit) {
    atomic_store(&button, admit);
}

void story_button_probe(StoryButtonHandler pending) {
    atomic_store(&button_pending, pending);
}

enum { SUPPLY_BUTTON = 10000050u };

enum { TALK_KEEP = 0, TALK_ACCEPT = 1, TALK_BLOCK = 2 };

typedef struct {
    _Atomic(uint64_t) observed, when, handle, requested, started, finished, original;
    _Atomic(uint64_t) permit, armed, until, solo, single, held, offered;
} SupplyWatch;

static SupplyWatch station[STATIONS];

static uint32_t station_id(const Area *area, uint32_t script) {
    if (!area)
        return 0;
    for (unsigned i = 0; i < sizeof supply_sites / sizeof *supply_sites; i++) {
        const SupplySite *s = &supply_sites[i];
        if (s->mst == area->mst && s->script == script)
            return s->ordinal;
    }
    return 0;
}

static unsigned supply_mask(const Area *area) {
    unsigned result = 0;
    if (area)
        for (unsigned i = 0; i < sizeof supply_sites / sizeof *supply_sites; i++) {
            const SupplySite *s = &supply_sites[i];
            if (s->mst == area->mst)
                result |= 1u << (s->ordinal - 1);
        }
    return result;
}

/* Restrict lookup to static geometry. The high word selects the cell; the low 20 bits are a local
 * slot, never a peer key. */
static uintptr_t local_geometry(TandemRead read, uintptr_t image, uint64_t handle,
                                uint32_t *model) {
    uintptr_t manager, head, node;
    unsigned type = ((uint32_t)handle >> 28), index = (uint32_t)handle & 0xfffffu;
    uint32_t cell = (uint32_t)(handle >> 32);
    if ((type != 6 && type != 8) || index >= 20000 || !GET(image, 0x4e142c8, manager)
        || !GET(manager, 0x20, head) || !GET(head, 8, node))
        return 0;
    for (unsigned i = 0; i < 48 && node != head; i++) {
        uint8_t end;
        uint32_t key;
        if (!GET(node, 0x19, end) || end || !GET(node, 0x20, key))
            return 0;
        if (key != cell) {
            if (!GET(node, key < cell ? 0x10 : 0, node))
                return 0;
            continue;
        }
        uintptr_t area, list, tail, obj;
        uint8_t ready;
        uint32_t id;
        if (!GET(node, 0x28, area) || !GET(area, 0x1a0, ready) || !ready || !GET(area, 0x1e8, list)
            || !GET(area, 0x1f0, tail) || !valid(list) || tail <= list || (tail - list) % 8
            || (tail - list) / 8 > 20000 || index >= (tail - list) / 8
            || !GET(list, 8u * index, obj) || !story_ptr(read, obj, 8, handle)
            || !GET(obj, 0x20, id) || id == UINT32_MAX || !story_ptr(read, area, 0x1e8, list)
            || !story_ptr(read, list, 8u * index, obj)
            || !story_ptr(read, image, 0x4e142c8, manager))
            return 0;
        *model = id % 1000000u;
        return obj;
    }
    return 0;
}

#ifndef STORY_TEST
static uintptr_t talk_actor(uintptr_t image, uintptr_t owner) {
    return ((uintptr_t (*)(uintptr_t))(image + 0x1784870))(owner + 0x20);
}

static bool controller_active(uintptr_t image, uintptr_t target, uintptr_t gauge) {
    if (((uint8_t (*)(uintptr_t))(image + 0x73fd30))(target))
        return false;
    return ((uint8_t (*)(uintptr_t))(image + 0x8a8100))(gauge) != 0;
}
#else
static uintptr_t talk_actor(uintptr_t image, uintptr_t owner);
static bool controller_active(uintptr_t image, uintptr_t target, uintptr_t gauge);
#endif

/* Command and query refer to the same manager and talk ID but use different actor lookups. */
static uintptr_t talk_source(TandemRead read, uintptr_t image, const Area *area, uintptr_t owner,
                             StoryTalkCall *call) {
    if (!area || !read)
        return 0;
    bool query = call->query != 0;
    uintptr_t mgr, local;
    uint32_t id, map, script;
    uint64_t h;
    if (!story_ptr(read, owner, 0, image + (query ? 0x3b82e10 : 0x3b84108)) || !GET(owner, 8, mgr)
        || !story_ptr(read, mgr, query ? 0x40 : 0x48, owner) || !GET(mgr, 0x50, id)
        || !GET(owner, query ? 0x10 : 0x18, script) || id != script || !GET(mgr, 0x74, map)
        || !map_key(area, map) || !story_ptr(read, owner, 0x20, image + 0x3b7d8a8)
        || !GET(owner, 0x28, h) || !story_ptr(read, mgr, 0x60, h) || (uint32_t)h == UINT32_MAX)
        return 0;
    call->map = map;
    call->script = script;
    call->handle = h;
    call->ordinal = ((uint32_t)h & 0xfffffu) + 1;
    if (((uint32_t)h >> 28) == 1) {
        uintptr_t modules, slot;
        local = talk_actor(image, owner);
        if (!valid(local) || !story_ptr(read, local, 0, image + ENEMY_TYPE)
            || !story_ptr(read, local, 8, h) || !GET(local, 0x10, slot)
            || !story_ptr(read, slot, 0, local) || !GET(local, 0x320, modules)
            || !GET(local, 0x8c, call->model) || !call->model || call->model > 9999)
            return 0;
        int32_t placement = enemy_placement(read, local, modules, call->model);
        if (placement <= 0)
            return 0;
        call->placement = (uint32_t)placement;
        /* Read only the stored enemy ID; no virtual call is needed. */
        if (!GET(local, 0x380, call->entity))
            return 0;
        /* Keep the original rejection on unknown talk scripts. An alias
           requires the complete binding, not just a plausible model. */
        if (call->placement / 10000 != call->model) {
            unsigned id = call->entity < 10000 ? call->entity : local_id(area, call->entity);
            if (!access_owner_known(area->mst, id, call->placement, call->model))
                return 0;
        }
        if (!story_ptr(read, slot, 0, local) || !story_ptr(read, local, 8, h))
            return 0;
    } else {
        local = local_geometry(read, image, h, &call->model);
        if (!local || (h >> 32) != map)
            return 0;
        unsigned at = station_id(area, script);
        if (at) {
            if (call->model != 840900)
                return 0;
            call->ordinal = at;
        }
    }
    return story_ptr(read, owner, 0x28, h) && story_ptr(read, mgr, 0x60, h) ? local : 0;
}

/* The request must pass local reach and visibility checks and be both current and selected by AC6.
 * A matching button ID alone is not a press. */
static bool button_range(TandemRead read, uintptr_t image, uintptr_t target,
                         const StoryTalkCall *call) {
    uintptr_t owner;
    uint8_t disabled;
    unsigned kind = ((uint32_t)call->handle >> 28) == 1 ? 1 : 3;
    if (!call->button || call->button > INT32_MAX || !story_ptr(read, target, 8, call->handle)
        || !GET(image, 0x4e178a8, owner) || !GET(owner, 0x3d, disabled) || disabled)
        return false;
    for (unsigned list = 8; list <= 16; list += 8) {
        uintptr_t head, node;
        if (!GET(owner, list, head))
            return false;
        node = head;
        for (unsigned n = 0; node && n < 64; n++) {
            struct {
                uint64_t next;
                uint32_t type, id;
                uint64_t handle;
                uint32_t kind, pad;
            } row;

            if (!GET(node, 0, row))
                return false;
            if (row.type == 14 && row.id == call->button && row.handle == call->handle
                && row.kind == kind) {
                uint8_t flags;
                return GET(node, 0x30, flags) && (flags & 0x27) == 6
                       && story_ptr(read, node, 0x10, call->handle)
                       && story_ptr(read, owner, list, head)
                       && story_ptr(read, image, 0x4e178a8, owner);
            }
            node = row.next;
        }
        if (node)
            return false;
    }
    return false;
}

/* A resupply interaction is the consent of *one* pilot. f56 has
   already checked distance, selection and input on this PC. Do not
   inspect a button row to decide whether that interaction still counts.
   A second local press cannot stand in for a press from the partner. */
static unsigned station_button(TandemRead read, uintptr_t target, const StoryTalkCall *call,
                               SupplyWatch *s, uint64_t token, uint64_t now) {
    if (atomic_load(&bridge.active) != token || !story_ptr(read, target, 8, call->handle))
        return TALK_BLOCK;
    bool same = atomic_load(&s->observed) == token && atomic_load(&s->handle) == call->handle;
    if (!same) {
        atomic_store(&s->original, 0);
        atomic_store(&s->permit, 0);
        atomic_store(&s->held, 0);
        atomic_store(&s->offered, 0);
    }
    atomic_store(&s->handle, call->handle);
    atomic_store(&s->when, now);
    atomic_store(&s->observed, token);
    if (atomic_load(&s->requested) == token || atomic_load(&s->finished) == token)
        return TALK_BLOCK;
    bool press = atomic_exchange(&s->held, call->positive ? token : 0) != token && call->positive;
    bool available = atomic_load(&s->armed) == token && now < atomic_load(&s->until);
    /* A brief missing partner probe may delay the launch but cannot
       erase an actual native press. The engine-thread vote clears on
       KO, departure, handle replacement or a new attempt. */
    if (press)
        atomic_store(&s->original, token);
    if (!available || atomic_load(&s->original) != token)
        return TALK_BLOCK;
    bool alone = atomic_load(&s->solo) == token;
    if (!alone
        && (!same || atomic_load(&s->permit) != call->handle
            || atomic_load(&s->offered) != call->handle))
        return TALK_BLOCK;
    if (atomic_load(&bridge.active) != token || !story_ptr(read, target, 8, call->handle)
        || atomic_load(&s->handle) != call->handle
        || atomic_exchange(&s->requested, token) == token)
        return TALK_BLOCK;
    if (alone)
        atomic_store(&s->single, token);
    return TALK_ACCEPT;
}

static unsigned share_talk_input(TandemRead read, uintptr_t image, const Area *area, uint64_t token,
                                 uintptr_t target, StoryTalkCall *call, uint64_t now) {
    if (!call->query || !target || atomic_load(&bridge.active) != token)
        return false;
    if (call->code == 56 && (call->argc != 1 || call->known != 1 || call->arg[0] <= 0))
        return false;
    if ((call->code == 325 || call->code == 332) && call->argc)
        return false;
    uintptr_t gauge = 0;
    if (call->code == 56)
        call->button = (uint32_t)call->arg[0];
    else if (call->code == 325) {
        /* Resolve the actual Access owner, not an operand supplied by the script. */
        uintptr_t modules, data, parts, definition;
        if (((uint32_t)call->handle >> 28) != 1 || !GET(target, 0x320, modules)
            || !GET(modules, 0x1b0, gauge) || !story_ptr(read, gauge, 0, image + 0x381c2f8)
            || !story_ptr(read, gauge, 8, target)
            || !story_ptr(read, gauge, 0x10, image + 0x381c2c8)
            || !story_ptr(read, gauge, 0x18, target) || !story_ptr(read, gauge, 0x28, gauge + 0x10)
            || !GET(modules, 0, data) || !GET(data, 0x28, parts) || !GET(parts, 0x68, definition)
            || !GET(definition, 0, call->button) || !call->button || call->button > INT32_MAX)
            return false;
    }
    StoryTalkHandler after = atomic_load(&talk_after);
    if (after)
        after(call); /* the original's result, never a mirrored press */
    if (call->code == 325 || call->code == 332)
        track_scan(token, call, now);
    unsigned i = station_id(area, call->script);
    if (i && i <= STATIONS && call->code == 56 && call->arg[0] == SUPPLY_BUTTON
        && call->model == 840900 && call->ordinal == i) {
        return station_button(read, target, call, &station[i - 1], token, now);
    }
    StoryButtonHandler admit = atomic_load(&button);
    if (!admit || call->positive || ((uint32_t)call->handle >> 28) != 1 || !call->placement)
        return false;
    if (call->code != 56 && call->code != 325)
        return false;
    StoryButtonHandler pending = atomic_load(&button_pending);
    if (pending && !pending(call))
        return false;
    bool eligible = false;
    uint64_t guest = 0;
    if (call->code == 325 && (call->script == 510 || call->script == 515)) {
        /* A requested hold advances only if the object's own cached test succeeds. That does not
         * require a second local press. */
        int32_t left, maximum;
        eligible = GET(gauge, 0x30, left) && GET(gauge, 0x38, maximum) && left > 0
                   && left <= maximum
                   && (partner_eligible(read, image, token, target, call->handle, gauge,
                                        call->button, now, &guest, NULL)
                       || (atomic_load(&scan.no_primary) != token
                           && controller_active(image, target, gauge)));
    } else if (call->code == 56
               && ((call->script >= 511 && call->script <= 514) || call->script == 910))
        eligible = button_range(read, image, target, call);
    if (!eligible || !admit(call) || atomic_load(&bridge.active) != token
        || !story_ptr(read, target, 8, call->handle))
        return false;
    if (guest)
        begin_scan(token, call, guest, now);
    return true;
}

static void observe_talk_command(const Area *area, uint64_t token, const StoryTalkCall *call) {
    if (atomic_load(&bridge.active) != token)
        return;
    StoryTalkHandler after = atomic_load(&talk_after);
    if (after)
        after(call);
    if (call->code == 249 || call->code == 251)
        track_scan(token, call, callback_now());
    unsigned i = station_id(area, call->script);
    if (!i || i > STATIONS || call->model != 840900 || call->ordinal != i)
        return;
    SupplyWatch *s = &station[i - 1];
    if (atomic_load(&s->observed) != token || atomic_load(&s->handle) != call->handle
        || atomic_load(&s->requested) != token)
        return;
    /* Scripts 560 and 564 both address the first native refill. They
       need separate co-op acknowledgments when both exist in one area. */
    uint32_t refill = call->script == 564 ? 0 : call->script - 560;
    if (call->code == 215 && call->argc == 2 && call->known == 3 && (uint32_t)call->arg[0] == refill
        && call->arg[1] == 5320)
        atomic_store(&s->started, token);
    if (call->code == 239 && !call->argc && atomic_load(&s->started) == token)
        atomic_store(&s->finished, token);
}

#include "campaign/events/milestone_reader.h"
#include "campaign/presentation/radio_reader.h"

/* Confirm the dialog actually appeared. A matching binary-choice request only indicates that it was
 * queued. */
static bool binary_question(TandemRead read, uintptr_t image, uintptr_t args) {
    uintptr_t count = talk_method(read, image, args, 24);
    int32_t first, last;
    return count && ((int32_t (*)(uintptr_t))count)(args) == 6
           && talk_integer(read, image, args, 1, false, &first) && first == 13
           && talk_integer(read, image, args, 5, false, &last) && last == 2;
}

static void question_requested(TandemRead read, uintptr_t image, uintptr_t owner, uint64_t token,
                               uint64_t attempt) {
    uintptr_t context, task;
    uint32_t kind;
    const Area *area = bridge_area(token);
    if (area && area->choice && area == story_map((uint16_t)attempt)
        && outcome_source(read, image, (uint16_t)attempt, owner) && GET(owner, 0x10, context)
        && GET(context, 0xc0, task) && GET(task, 0x18, kind) && kind == 15
        && story_ptr(read, context, 0xc0, task) && story_ptr(read, owner, 0x10, context)
        && (atomic_load(&bridge.outcome) >> 8) == attempt && atomic_load(&bridge.active) == token
        && callback_now() < atomic_load(&bridge.expires) && atomic_load(&bridge.taken) != token)
        atomic_store(&bridge.question, token);
}

static void story_command(uintptr_t owner, uintptr_t args, uintptr_t context) {
    uintptr_t image = atomic_load(&bridge.image);
    TandemRead read = atomic_load(&bridge.read);
    uint64_t token;
    StoryTalkCall call = {0};
    const Area *area = NULL;
    bool observed = false, question = false;
    uint64_t outcome = atomic_load(&bridge.outcome) >> 8;
    if (outcome && callback_now() >= atomic_load(&bridge.outcome_until))
        outcome = 0;
    uint8_t edge = 0, path = 0;
    MilestoneIntent intent = {0};
    OpeningIntent opening = {0};
    RadioIntent speech = {0};
    RadioOrder follow = {0};
    bool live = bridge_alive(&token) && (area = bridge_area(token));
    if (!live && atomic_load(&bridge.radio.node.scope))
        radio_retire(); /* no unobserved commands through a preserved wait */
    if (live || outcome) {
        uintptr_t method = talk_method(read, image, args, 16);
        if (method)
            call.code = ((uint32_t (*)(uintptr_t))method)(args);
        if (live && outcome
            && (call.code == 1 || call.code == 8 || call.code == 9 || call.code == 80)
            && sequence_area(area) && area == story_map((uint16_t)outcome)
            && outcome_source(read, image, (uint16_t)outcome, owner)) {
            radio_retire();
            if (call.code == 1 && talk_args(read, image, args, &call))
                speech = radio_begin(read, area, token, owner, &call);
        }
        if (live && area->choice && outcome && call.code == 17
            && outcome_source(read, image, (uint16_t)outcome, owner))
            question = binary_question(read, image, args);
        if (outcome && outcome_code(call.code)
            && outcome_source(read, image, (uint16_t)outcome, owner)
            && talk_args(read, image, args, &call))
            edge = outcome_edge(outcome, &call);
        if (outcome && call.code == 119 && outcome_source(read, image, (uint16_t)outcome, owner)
            && talk_args(read, image, args, &call))
            path = path_bit(&call, 0);
        if (live && outcome && (call.code == 214 || call.code == 215)
            && outcome_source(read, image, (uint16_t)outcome, owner)
            && talk_args(read, image, args, &call)) {
            intent = milestone_start(read, area, token, owner, &call);
            if (call.code == 214 && area == story_map((uint16_t)outcome)) {
                opening = opening_intent(read, area, token, owner, &call);
                follow = radio_order(read, area, owner, token, &call);
            }
        }
        if (live
            && (call.code == 215 || call.code == 239 || call.code == 249 || call.code == 251
                || call.code == 63 || call.code == 238 || call.code == 103)
            && talk_source(read, image, area, owner, &call) && talk_args(read, image, args, &call))
            observed = true;
    }
    typedef void (*Command)(uintptr_t, uintptr_t, uintptr_t);
    ((Command)(image + 0x179f7d0))(owner, args, context);
    if (speech.token)
        radio_registered(read, image, area, owner, &speech);
    if (question)
        question_requested(read, image, owner, token, outcome);
    if (intent.token)
        milestone_registered(read, area, owner, &intent);
    if (opening.token)
        opening_appended(read, area, owner, opening);
    if (follow.scope)
        radio_queued(read, area, owner, follow);
    if (edge)
        outcome_record(outcome, edge);
    if (path)
        path_record(outcome, path);
    if (observed)
        observe_talk_command(area, token, &call);
}

#endif
