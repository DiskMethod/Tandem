#ifndef TANDEM_STORY_RETAIL_H
#define TANDEM_STORY_RETAIL_H

#include "campaign/catalog.h"
#include "game/vital.h"
#include "game/character.h"
#include <string.h>

enum {
    STORY_MGR = 0x4e17078,
    STORY_LIST = 0x39c4d08,
    STORY_CONTEXT = 0x3960628,
    STORY_ITEM = 0x38e4a80,
    STORY_ROW_CLICK = 0x39c4ee0,
    STORY_ACTIVATE = 0xd3dde0,
    STORY_MOVE = 0xc766e0,
    STORY_RELOAD_CP = 0xb003e0,
    STORY_RELOAD_START = 0xb00660,
    STORY_DIALOG = 0x4e15530,
    STORY_MOVIE = 0x4e17a80,
    STORY_GARAGE = 0x3905cf8,
    STORY_GARAGE_XML = 0x39206a8,
    STORY_GARAGE_UPDATE = 0xd3e480
};

enum { CP_UNKNOWN = 0, CP_EMPTY = 1, CP_SAVED = 2 };

typedef struct {
    uint64_t available, cleared, locked;
    uint32_t chapter, cycle;
} Journal;

typedef struct {
    uint64_t mask, instance;
    uint16_t current, index[CONTRACTS];
    uint8_t mode;
} Menu;

static inline bool story_ptr(TandemRead read, uintptr_t p, uint32_t off, uintptr_t expected) {
    uintptr_t q;
    return GET(p, off, q) && q == expected;
}

#ifdef STORY_TEST
static uintptr_t resolve_entity(uintptr_t image, const uint32_t key[3]);
#else
static uintptr_t resolve_entity(uintptr_t image, const uint32_t key[3]) {
    return ((Ac6Lookup)(image + AC6_ACTOR_LOOKUP))(key, 0, NULL);
}
#endif

/* Only use this resolver inside a local targeting predicate for an authored individual target.
 * Never accept a remote actor handle. */
static bool target_live(TandemRead read, uintptr_t image, const Area *area, const InputRule *rule) {
    uint64_t sig;
    if (!rule->object || ac6_group_operand(rule->object) || !GET(image, AC6_ACTOR_LOOKUP, sig)
        || sig != UINT64_C(0x56415618245c8948))
        return false;
    uint32_t key[3] = {story_map_base(area) + rule->object, 0, UINT16_MAX};
    uintptr_t actor = resolve_entity(image, key), slot;
    Vital hp;
    return valid(actor) && GET(actor, 0x10, slot) && story_ptr(read, slot, 0, actor)
           && vital_read(image, read, actor, 0x3833bb8, &hp) && hp.current > 0
           && story_ptr(read, actor, 0x10, slot) && story_ptr(read, slot, 0, actor);
}

/* The cycle counter saturates at 9999. Store the value plus one so zero means unknown, not the
 * first run. A title or profile change invalidates the sample. */
static unsigned story_cycle(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t profile;
    uint32_t cycle, again;
    return read && GET(campaign->image, AC6_PROFILES_RVA, profile) && GET(profile, 0x170, cycle)
                   && cycle <= 9999 && GET(profile, 0x170, again) && again == cycle
                   && story_ptr(read, campaign->image, AC6_PROFILES_RVA, profile)
               ? cycle + 1
               : 0;
}

/* Story eligibility requires the first bit and excludes the next two. The live journal is not proof
 * of durable progress or currency. */
static bool read_journal(const Campaign *campaign, Journal *out) {
    typedef struct {
        uint32_t state;
        int32_t id;
    } Entry;

    typedef struct {
        uintptr_t data;
        uint32_t count, chapter;
    } Header;

    Entry entries[512], again[512];
    Header h, check;
    TandemRead read = campaign->read;
    uintptr_t p;
    unsigned cycle = story_cycle(campaign);
    if (!read || !GET(campaign->image, STORY_MGR, p) || !GET(p, 0, h) || !h.count || h.count > 512
        || !valid(h.data))
        return false;
    size_t bytes = sizeof(Entry) * h.count;
    if (!field(read, h.data, 0, entries, bytes) || !field(read, h.data, 0, again, bytes)
        || memcmp(entries, again, bytes) || !GET(p, 0, check) || memcmp(&h, &check, sizeof h)
        || !story_ptr(read, campaign->image, STORY_MGR, p))
        return false;
    Journal j = {.chapter = h.chapter, .cycle = cycle == story_cycle(campaign) ? cycle : 0};
    uint64_t seen = 0;
    for (unsigned i = 0; i < h.count; i++) {
        uint64_t bit = bit_for(entries[i].id);
        if (!bit)
            continue;
        if (seen & bit)
            return false;
        seen |= bit;
        uint32_t s = entries[i].state;
        if ((s & 7) == 1)
            j.available |= bit;
        if (s & 2)
            j.cleared |= bit;
        if (s & 4)
            j.locked |= bit;
    }
    if (!seen)
        return false;
    *out = j;
    return true;
}

/* A script's checkpoint marker and its physical destination are different keys. Accept only a
 * matching local cell or a marker/cell pair already observed in this generation. Do not copy the
 * checkpoint image. */
typedef struct {
    uint32_t cell;
    uint16_t marker;
    uint8_t state, reason;
} CheckpointInfo;

enum { CK_OK, CK_UNREADABLE, CK_INCOMPLETE, CK_BUFFER, CK_MISSION, CK_OBJECT, CK_CELL };

static CheckpointInfo observe_checkpoint(const Campaign *campaign, uint16_t witnessed,
                                         uint32_t cell) {
    typedef struct {
        uintptr_t active, buffer;
        int32_t mission;
        uint32_t id, secondary, part, key;
    } Checkpoint;

    _Static_assert(offsetof(Checkpoint, key) == 0x20, "checkpoint fields");
    const Area *area = story_map(campaign->mission);
    Checkpoint cp, check;
    uintptr_t flow;
    TandemRead read = campaign->read;
    if (!story_activity(campaign->mission) || !read || !GET(campaign->image, AC6_FLOW_RVA, flow)
        || !field(read, flow, 0xe90, &cp, 0x24) || !field(read, flow, 0xe90, &check, 0x24)
        || memcmp(&cp, &check, 0x24) || !story_ptr(read, campaign->image, AC6_FLOW_RVA, flow))
        return (CheckpointInfo){.reason = CK_UNREADABLE};
    if (!cp.active) {
        if (cp.mission == -1 && !cp.id && cp.key == UINT32_MAX)
            return (CheckpointInfo){.state = CP_EMPTY};
        return (CheckpointInfo){.reason = CK_INCOMPLETE};
    }
    if (!valid(cp.active) || cp.active != cp.buffer)
        return (CheckpointInfo){.reason = CK_BUFFER};
    if (!area || cp.mission != campaign->mission)
        return (CheckpointInfo){.reason = CK_MISSION};
    uint32_t local = cp.id - story_map_base(area);
    if (cp.secondary || (uint16_t)cp.part != UINT16_MAX || local >= 10000
        || !story_marker(area, (uint16_t)local))
        return (CheckpointInfo){.reason = CK_OBJECT};
    if (!cp.key || cp.key == UINT32_MAX
        || (!map_key(area, cp.key) && !(campaign->world && campaign->scene == cp.key)
            && !(witnessed == local && cell == cp.key)))
        return (CheckpointInfo){.reason = CK_CELL};
    return (CheckpointInfo){cp.key, (uint16_t)local, CP_SAVED, CK_OK};
}

static inline unsigned read_checkpoint(const Campaign *campaign, uint16_t *marker) {
    CheckpointInfo cp = observe_checkpoint(campaign, 0, 0);
    *marker = cp.marker;
    return cp.state;
}

static bool movie_active(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t p, q;
    uint32_t state;
    return read && GET(campaign->image, STORY_MOVIE, p) && GET(p, 8, q) && GET(q, 0x150, state)
           && (state & 1);
}

/* An animating list, a pending action or a non-sortie controller cannot accept a row confirmation.
 */
static bool menu_idle(TandemRead read, uintptr_t image, uintptr_t view, uint32_t table) {
    uintptr_t busy, a, b;
    uint32_t state;
    float min, elapsed;
    uint8_t automatic;
    return story_ptr(read, view, 0, image + table) && GET(view, 0x60, busy) && busy <= 1
           && GET(view, 0x68, a) && !a && GET(view, 0x98, b) && !b && GET(view, 0x1e8, state)
           && state <= 1 && GET(view, 0xd80, min) && GET(view, 0x1b70, elapsed) && min <= elapsed
           && GET(view, 0x1870, automatic) && automatic == 0;
}

/* A journal can include noncampaign records, so never infer "modded"
   from an unknown journal ID. A local, actionable Missions/Replay row
   which also belongs to that controller's list is different. Validate both
   selection routes before refusing an unregistered sortie. No inference
   from unreadable/changing UI, Arena, AC Test, Training or Back. */
static uint32_t unsupported_sortie(TandemRead read, uintptr_t image, uintptr_t view,
                                   uintptr_t click) {
    uintptr_t ctx, rows, tail, list, end, action;
    uint32_t current, id, choice;
    uint8_t mode;
    if (!read || !view || !story_ptr(read, view, 0, image + STORY_LIST) || !GET(view, 0x1da0, ctx)
        || !story_ptr(read, ctx, 0, image + STORY_CONTEXT) || !GET(ctx, 0x48, mode) || mode > 1
        || !GET(view, 0xd98, rows) || !GET(view, 0xda0, tail) || !valid(rows) || tail <= rows
        || (tail - rows) % 0x308 || (tail - rows) / 0x308 > 512)
        return 0;
    if (click) {
        if (!story_ptr(read, click, 0, image + STORY_ROW_CLICK) || !GET(click, 8, choice)
            || !td_unlisted_story(choice) || !story_ptr(read, click, 16, ctx))
            return 0;
        for (current = 0; current < (tail - rows) / 0x308; current++)
            if (story_ptr(read, rows + current * 0x308u, 0x130, click))
                break;
    } else if (!menu_idle(read, image, view, STORY_LIST) || !GET(view, 0x5c4, current))
        return 0;
    if (current >= (tail - rows) / 0x308)
        return 0;
    uintptr_t row = rows + current * 0x308u;
    if (!story_ptr(read, row, 0, image + STORY_ITEM) || !GET(row, 0x98, id)
        || !td_unlisted_story(id) || !GET(row, 0x130, action) || (click && action != click)
        || !story_ptr(read, action, 0, image + STORY_ROW_CLICK) || !GET(action, 8, choice)
        || choice != id || !story_ptr(read, action, 16, ctx) || !GET(ctx, 0x20, list)
        || !GET(ctx, 0x28, end) || !valid(list) || end <= list || (end - list) % 4
        || (end - list) / 4 > 512)
        return 0;
    uint32_t ids[512];
    if (!field(read, list, 0, ids, end - list) || !story_ptr(read, view, 0x1da0, ctx)
        || !story_ptr(read, view, 0xd98, rows) || !story_ptr(read, view, 0xda0, tail)
        || !story_ptr(read, ctx, 0x20, list) || !story_ptr(read, ctx, 0x28, end)
        || !story_ptr(read, row, 0x130, action) || !GET(action, 8, choice) || choice != id)
        return 0;
    for (unsigned i = 0; i < (end - list) / 4; i++)
        if (ids[i] == id)
            return id;
    return 0;
}

/* Validate the actual displayed row and its owning action, not a remote
   row ordinal or a guessed layout order. This also handles sorted replays. */
static bool read_menu(TandemRead read, uintptr_t image, uintptr_t view, Menu *out) {
    uintptr_t ctx, list, end, rows, tail, again;
    uint32_t current;
    uint8_t mode;
    if (!view || !read || !menu_idle(read, image, view, STORY_LIST) || !GET(view, 0x1da0, ctx)
        || !story_ptr(read, ctx, 0, image + STORY_CONTEXT) || !GET(ctx, 0x48, mode) || mode > 1
        || !GET(ctx, 0x20, list) || !GET(ctx, 0x28, end) || !valid(list) || end <= list
        || (end - list) % 4 || (end - list) / 4 > CONTRACTS || !GET(view, 0xd98, rows)
        || !GET(view, 0xda0, tail) || !valid(rows) || tail <= rows || (tail - rows) % 0x308
        || (tail - rows) / 0x308 > CONTRACTS || !GET(view, 0x5c4, current)
        || current >= (tail - rows) / 0x308)
        return false;
    int32_t ids[CONTRACTS];
    if (!field(read, list, 0, ids, end - list))
        return false;
    uint64_t offered = 0;
    for (size_t i = 0; i < (end - list) / 4; i++)
        offered |= bit_for(ids[i]);
    /* Local invalidation tag, not an address to retain, send or follow.
       Sorting a list does not change its owner. A replacement screen or
       backing context must retire even a list of exactly the same IDs. */
    Menu menu = {.mode = (uint8_t)(mode + 1),
                 .instance = ((uint64_t)view * UINT64_C(0x9e3779b185ebca87))
                             ^ ((uint64_t)ctx * UINT64_C(0xc2b2ae3d27d4eb4f))};
    for (size_t i = 0; i < (tail - rows) / 0x308; i++) {
        uintptr_t row = rows + 0x308 * i, action;
        int32_t id, action_id;
        if (!story_ptr(read, row, 0, image + STORY_ITEM) || !GET(row, 0x98, id)
            || !GET(row, 0x130, action) || !story_ptr(read, action, 0, image + STORY_ROW_CLICK)
            || !GET(action, 8, action_id) || action_id != id || !story_ptr(read, action, 16, ctx))
            continue;
        const Contract *entry = contract(id);
        uint64_t bit = bit_for(id);
        if (!entry || !(offered & bit))
            continue;
        if (menu.mask & bit)
            return false;
        menu.mask |= bit;
        menu.index[entry - contracts] = (uint16_t)i;
        if (i == current)
            menu.current = (uint16_t)id;
    }
    if (!menu.current || !GET(view, 0x1da0, again) || again != ctx
        || !story_ptr(read, view, 0xd98, rows) || !story_ptr(read, view, 0xda0, tail)
        || !story_ptr(read, ctx, 0x20, list) || !story_ptr(read, ctx, 0x28, end))
        return false;
    *out = menu;
    return true;
}

#ifdef STORY_TEST
/* Offline fixtures replace the ABI boundary only. Real menu, profile,
   wire validation and co-op decisions run unchanged. */
static bool move_row(uintptr_t image, uintptr_t view, unsigned ordinal);
static void activate_row(uintptr_t image, uintptr_t view);
static bool reload_here(uintptr_t image, bool checkpoint);
#else
static bool move_row(uintptr_t image, uintptr_t view, unsigned ordinal) {
    return ((uint8_t (*)(uintptr_t, uint32_t))(image + STORY_MOVE))(view + 0x4f0, ordinal) != 0;
}

static void activate_row(uintptr_t image, uintptr_t view) {
    ((void (*)(uintptr_t))(image + STORY_ACTIVATE))(view);
}

static bool reload_here(uintptr_t image, bool checkpoint) {
    uintptr_t at = image + (checkpoint ? STORY_RELOAD_CP : STORY_RELOAD_START);
    return ((uint8_t (*)(void))at)() != 0;
}
#endif

#include "campaign/progress/retry_target.h"

/* Retry and restart both require a current local owner, no incoming load and an available mission
 * backend. */
static bool retry_ready_at(const Campaign *campaign, uint16_t id, uint8_t mode, uint16_t target,
                           uint32_t cell, bool full, RetryTarget *out) {
    TandemRead read = campaign->read;
    const TandemState *state = campaign->state;
    if (!read || !campaign->engine || !campaign->world || !state || !campaign->self
        || !campaign->self->actor || !state->positioned || state->mission != id
        || campaign->mission != id || state->replay < 0 || state->replay + 1 != mode
        || state->gate != GATE_INACTIVE || state->selection > 0 || movie_active(campaign)
        || !story_ptr(read, campaign->image, AC6_WORLD_RVA, campaign->self->world)
        || !story_ptr(read, campaign->image, AC6_CHARS_RVA, campaign->self->manager)
        || !story_ptr(read, campaign->self->manager, 0xa5a0, campaign->self->actor))
        return false;
    static const uint32_t deps[] = {AC6_FLOW_RVA, AC6_PROFILES_RVA, AC6_FLAGS_RVA,
                                    0x4e17710,    0x4e12b20,        0x4e29cc0};
    uintptr_t p;
    for (unsigned i = 0; i < sizeof deps / sizeof *deps; i++)
        if (!GET(campaign->image, deps[i], p) || !valid(p))
            return false;
    uintptr_t session, q, r;
    uint32_t active, phase;
    if (!GET(campaign->image, AC6_SESSION_RVA, session) || !GET(session, 8, active) || active
        || !GET(session, 0x10, phase) || phase || !GET(session, 0x68, q) || !GET(session, 0x70, r)
        || q != r || !GET(campaign->image, 0x4e17710, p) || !GET(p, 0x10, q) || !valid(q))
        return false;
    /* An explicit full restart discards the local snapshot. An automatic restart from the beginning
     * still requires positive evidence that there is no checkpoint. */
    if (!full || target) {
        CheckpointInfo cp = observe_checkpoint(campaign, target, cell);
        if (target ? (cp.state != CP_SAVED || cp.marker != target || (cell && cp.cell != cell))
                   : cp.state != CP_EMPTY)
            return false;
        if (target)
            cell = cp.cell;
    }
    return retry_target(campaign, id, target, cell, out);
}

static inline bool retry_ready(const Campaign *campaign, uint16_t id, uint8_t mode, uint16_t target,
                               bool full) {
    RetryTarget t;
    return retry_ready_at(campaign, id, mode, target, 0, full, &t);
}

/* A persistent sortie, including a forced handoff, cannot be retired here. The native menu also
 * checks permissions before showing Quit. */
static bool can_return(const Campaign *campaign) {
    if (!contract(campaign->mission))
        return story_activity(campaign->mission) != STORY_NONE;
    TandemRead read = campaign->read;
    uintptr_t flow, profile;
    int32_t forced, id;
    if (!read || !GET(campaign->image, AC6_FLOW_RVA, flow) || !GET(flow, 0x24, forced)
        || !GET(campaign->image, AC6_PROFILES_RVA, profile) || !GET(profile, 0x88, id))
        return false;
    return (forced > 0 ? forced : id) > 0 && (forced > 0 ? forced : id) != campaign->mission;
}

#endif
