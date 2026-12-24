#ifndef TANDEM_WORLD_IDENTITY_H
#define TANDEM_WORLD_IDENTITY_H

#include "world/actors/records.h"
#include "game/character.h"
#include "game/map_directory.h"

/* This build has two distinct implementations of the damage and actor
   tables. Only a map-owned (not a numbered player-bucket) body can match. */
enum {
    W_CAI = 0x37dc308,
    W_COM = 0x37db7f0,
    W_POLICY = 0x37d7010,
    W_LOGIC = 0x37e9f60,
    W_ACTION = 0x37ff2d8,
    W_DAMAGE = 0x3815e00,
    W_AC_DAMAGE = 0x3816528,
    W_SHOOT = 0x3826040,
    W_WEAPON = 0x3829510,
    W_BARRIER = 0x381ab60
};

typedef struct {
    ActiveArea area;
    uintptr_t slots;
    unsigned map;
} WArea;

typedef struct {
    uintptr_t actor, modules, data, body, act, damage, logic, control, command, policy, weapon;
    uintptr_t slot, param, status, effect;
    uint64_t handle;
    uint32_t number, kind, definition;
    unsigned map, index, ac;
} WRef;

typedef Ac6Slot WSlot;
_Static_assert((int)W_BUCKET_LIMIT == (int)AC6_ACTOR_SEATS, "verified span limit");

typedef struct {
    WSlot seat;
    Vital ap;
    float q[4], pos[4];
    uint16_t spawn;
    uint8_t ended, blocked, retiring;
} WLive;

/* Keep adjacent fields in one bounded observation. In particular, avoid
   crossing the Wine/NT read boundary for every scalar of the same row. */
typedef Ac6Head WHead;

typedef struct {
    WHead head;
    unsigned char gap[0x80 - sizeof(WHead)];
    uintptr_t control;
    uint32_t other, model, role;
} WActorHead;

typedef struct {
    uintptr_t tag, other, actor, gap[8], command, gap2[13], policy;
} WControl;

typedef struct {
    uintptr_t modules;
    unsigned char gap[0x3d];
    uint8_t retiring, ended;
} WState;

typedef struct {
    uint32_t count, pad;
    uintptr_t slots;
} WSeats;

typedef struct {
    uint32_t definition, pad;
    uintptr_t record;
} WDefinition;

_Static_assert(offsetof(WActorHead, model) == 0x8c && offsetof(WControl, actor) == 0x10
                   && offsetof(WControl, command) == 0x58 && offsetof(WControl, policy) == 0xc8
                   && offsetof(WState, retiring) == 0x45,
               "AC6 local object offsets");

bool od_claimed(const WRef *, uintptr_t *, uint64_t *);

static inline bool w_owned(uintptr_t image, TandemRead read, uintptr_t p, uint32_t tag,
                           uintptr_t actor) {
    uintptr_t h[2];
    return GET(p, 0, h) && h[0] == image + tag && h[1] == actor;
}

static inline bool w_domain(const Campaign *campaign) {
    if (!campaign || !campaign->world || !campaign->synced || !campaign->linked || !campaign->room
        || !campaign->epoch || !campaign->peer_epoch || !campaign->now || !valid(campaign->image)
        || !campaign->read || !campaign->self || !campaign->guest || !campaign->state
        || campaign->mission <= 0 || campaign->mission != campaign->peer_mission
        || campaign->mission != campaign->self->mission
        || campaign->state->mission != campaign->mission || !campaign->state->positioned
        || !valid(campaign->self->actor) || !valid(campaign->self->manager)
        || !valid(campaign->guest->actor) || campaign->self->actor == campaign->guest->actor
        || !campaign->guest->handle || (uint32_t)campaign->guest->handle == UINT32_MAX)
        return false;
    for (unsigned i = 0; i < 3; i++)
        if (!(fabsf(campaign->center[i]) <= 100000.f))
            return false;
    return true;
}

/* No use of the player's ID as an NPC key. Bind exact local pilots each
   time authority is renewed, not just a role or a controller name. */
static inline bool w_anchors(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t value, other;
    WHead a, b;
    return GET(campaign->image, AC6_CHARS_RVA, value) && value == campaign->self->manager
           && GET(value, 0xa5a0, other) && other == campaign->self->actor
           && GET(campaign->self->actor, 0, a) && a.table == campaign->image + AC6_PLAYER_TYPE
           && GET(campaign->guest->actor, 0, b) && b.table == a.table
           && b.id == campaign->guest->handle && GET(b.slot, 0, other)
           && other == campaign->guest->actor && a.id && (uint32_t)a.id != UINT32_MAX
           && a.id != b.id;
}

static inline bool w_area_same(uintptr_t image, TandemRead read, const ActiveMaps *maps,
                               const WArea *area) {
    /* maps_open and map_get have already validated the complete span.
       Compare the exact same fields, including the reverse lookup. */
    struct {
        uint32_t count, pad;
        uintptr_t reserved, dir, end, gap[2], lookup, limit, other, primary;
    } live;

    struct {
        uintptr_t bucket;
        uint32_t key, pad;
    } row;

    struct MapBlock {
        uintptr_t type, gap;
        uint32_t map;
        uint8_t pad[0x78 - 0x14];
        uintptr_t table, other;
        WSeats seats;
    } block;

    _Static_assert(offsetof(struct MapBlock, seats) == 0x88, "map block");
    uintptr_t mgr, reverse;
    return area->map < W_MAPS && w_maps[area->map].map == area->area.map
           && area->area.index < maps->count && GET(image, AC6_CHARS_RVA, mgr)
           && mgr == maps->manager && GET(mgr, 0xa558, live) && live.count == maps->count
           && live.dir == maps->directory && live.end == maps->end && live.lookup == maps->lookup
           && live.limit == maps->limit && live.primary == maps->primary
           && GET(maps->directory, area->area.index * 24u, row) && row.bucket == area->area.bucket
           && row.key == area->area.key && row.key < (maps->limit - maps->lookup) / 8
           && GET(maps->lookup, row.key * 8u, reverse) && reverse == row.bucket
           && GET(row.bucket - 0x78, 0, block) && block.type == image + BATTLE_BLOCK_TYPE
           && block.map == area->area.map && block.table == image + AC6_PLAYER_BUCKET_TYPE
           && block.seats.count == w_maps[area->map].count && block.seats.slots == area->slots;
}

/* A sentinel value of -1 is an absent optional override, not the authored identity of an
 * AI-controlled AC. */
enum WBindStep {
    WB_SEAT = 1,
    WB_REVERSE,
    WB_MODULES,
    WB_CONTROL,
    WB_VITAL,
    WB_COMMAND,
    WB_POLICY,
    WB_LABEL,
    WB_PROFILE,
    WB_AC_CONTROL,
    WB_MAP,
    WB_AI,
    WB_KEY,
    WB_PARAM,
    WB_LOGIC,
    WB_BODY,
    WB_DAMAGE,
    WB_ACTION,
    WB_CLASS,
    WB_CHANGED,
    WB_OK
};

typedef struct {
    uint32_t step, checks, number, kind;
    uint16_t model_tag; /* resolved model + 1; zero means unobserved */
    /* Local only. Even a partially built replacement can prove the
       previous lease is invalid. It cannot prove the new one is ready. */
    uint64_t occupant;
} WBindReport;

static inline bool w_displaced(TandemRead read, const WRef *previous, const WSlot *row,
                               const WBindReport *why) {
    if (!previous->actor)
        return false;
    if (why->step == WB_KEY
        || (why->occupant && (previous->handle != why->occupant || previous->actor != row->actor)))
        return true;
    /* AC6 registers a slot, not the address of its occupant. A replacement
       can be seated before it has a reverse pointer, handle or even a full
       header. Confirm an observed change twice. A failed read (zeroed row)
       cannot manufacture a vacancy or nominate the next character. */
    uintptr_t again;
    return valid(row->actor) && previous->actor != row->actor && GET(previous->slot, 0, again)
           && again == row->actor;
}

static inline bool w_ac_placement(TandemRead read, WRef *v, WBindReport *why) {
    uintptr_t source, raw, again;
    uint32_t override, authored;
    int32_t local;

    struct {
        uint32_t think, pad;
        uint64_t owner;
    } assigned;

    why->step = WB_MAP;
    if (!GET(v->data, 0x28, source) || !GET(source, 0x68, raw) || !GET(raw, 8, authored)
        || !GET(v->data, 0x60, local) || !GET(v->actor, 0x4b8c, override)
        || !GET(v->command, 0x398, assigned))
        return false;
    why->step = WB_AI;
    uint32_t effective = local < 0 ? authored : (uint32_t)local;
    why->checks |= (override == UINT32_MAX ? 1u : 0u) | (local >= 0 ? 2u : 0u)
                   | (assigned.think == effective ? 4u : 0u)
                   | (assigned.owner == v->handle ? 8u : 0u);
    if (authored >= 100000000 || assigned.owner != v->handle || assigned.think != effective
        || (override != UINT32_MAX && override != assigned.think) || !GET(v->data, 0x28, again)
        || again != source || !GET(source, 0x68, again) || again != raw)
        return false;
    v->kind = authored;
    return true;
}

#include "world/actors/authored.h"

/* +2D0 is the original placement, not the shortened runtime model name.
   c0000 is also a legal scripted placement, but NEVER sufficient to
   authorize access to a numbered human or to a start marker. */
static inline bool w_bind_visibility(const Campaign *campaign, const WArea *area, unsigned index,
                                     const WSlot *row, WRef *out, WBindReport *why, bool disabled,
                                     bool dormant) {
    *why = (WBindReport){.step = WB_SEAT};
    TandemRead read = campaign->read;
    uintptr_t image = campaign->image, actor = row->actor, p, cmd, descriptor;
    if (area->map >= W_MAPS || index >= w_maps[area->map].count || !valid(actor)
        || actor == campaign->self->actor || actor == campaign->guest->actor
        || (dormant ? (row->status != 0 && row->status != 2) : row->status != 4)
        || (row->flags & 1) != disabled)
        return false;
    const WMap *map = w_maps + area->map;
    uint64_t expected = w_placement_key(area->map, index);
    if (!expected)
        return false;
    WRef v = {.actor = actor, .slot = area->slots + 16u * index, .index = index, .map = area->map};
    WActorHead actor_head;
    WControl control;
    WDefinition def, last;
    uintptr_t modules[0x148 / 8];
    int32_t number;
    why->step = WB_REVERSE;
    if (!GET(actor, 0, actor_head) || actor_head.head.slot != v.slot || actor_head.model > 9999
        || (actor_head.head.table != image + ENEMY_TYPE
            && actor_head.head.table != image + AC6_PLAYER_TYPE)
        || !actor_head.head.id || (uint32_t)actor_head.head.id == UINT32_MAX
        || actor_head.head.id == campaign->guest->handle)
        return false;
    why->occupant = actor_head.head.id;
    why->step = WB_MODULES;
    if (!GET(actor, 0x320, v.modules) || !GET(v.modules, 0, modules))
        return false;
    why->step = WB_CONTROL;
    if (!GET(actor_head.control, 0, control) || control.actor != actor)
        return false;
    v.ac = actor_head.head.table == image + AC6_PLAYER_TYPE;
    v.handle = actor_head.head.id;
    v.control = actor_head.control;
    v.policy = control.policy;
    v.command = control.command;
    /* Preserve identity across the engine's two NPC executors. Never
       accept a human or an unowned substitute in place of W_COM. */
    uintptr_t companion = 0;
    uint64_t receipt = 0;
    if (od_claimed(&v, &companion, &receipt)) {
        uintptr_t other = 0, original = 0, head = 0, back = 0;
        uint64_t key = 0, owner = 0;
        if (!GET(actor, v.ac ? 0x4718 : 0x4708, other) || other != v.command || !GET(other, 0, head)
            || head != image + 0x37dcb98 || !GET(other, 0x170, back) || back != actor
            || !GET(other, 0x1a0, key) || (uint32_t)(key >> 32) == UINT32_MAX
            || !GET(actor, 0xa8, owner) || owner != key || owner != receipt
            || !GET(actor, 0x3d0, original) || original != companion
            || !GET(actor, v.ac ? 0x4710 : 0x4700, back) || back != original
            || !GET(v.control, 0x58, back) || back != v.command)
            return false;
        v.command = original;
    }
    v.data = modules[0];
    v.logic = modules[1];
    v.act = modules[0x28 / 8];
    v.body = modules[0x68 / 8];
    v.status = modules[0x88 / 8];
    v.damage = modules[0xa0 / 8];
    v.weapon = modules[0x138 / 8];
    v.effect = modules[0x140 / 8];
    why->checks = v.ac ? 16u : 0u;
    why->step = WB_VITAL;
    if (!w_owned(image, read, v.data, VITAL_TYPE, actor))
        return false;
    why->step = WB_COMMAND;
    if (!GET(v.command, 0, cmd) || cmd != image + W_COM || !GET(v.command, 0x170, p) || p != actor)
        return false;
    why->step = WB_POLICY;
    if (!GET(v.policy, 0, p) || p != image + W_POLICY)
        return false;
    why->step = WB_LABEL;
    const TDLabel *label = w_custom_label(map->first + index);
    if (v.ac) {
        /* A reserved AI profile is not enough. Check placement, profile, local controller ownership
         * and exclusion from the human roster. */
        uint32_t profile;
        if (label || !call_number(read, v.data, 0x2d0, &number) || number <= 0
            || number >= 100000000)
            return false;
        why->step = WB_PROFILE;
        if (!GET(actor, 0x4700, p) || !GET(p, 8, profile) || profile < 10000000
            || profile >= 10000040)
            return false;
        why->step = WB_AC_CONTROL;
        if (!GET(actor, 0x4710, p) || p != v.command || control.tag != image + AC6_PLAYER_COMPONENT
            || !GET(actor, 0x4788, descriptor) || !w_ac_placement(read, &v, why))
            return false;
    } else {
        /* One placement record, not two requests. No padding or
           unrelated fields. Keep the independent descriptor recheck. */
        uint8_t placed[12];
        _Static_assert(sizeof descriptor == 8 && sizeof v.kind == 4, "placement");
        number = label ? (int32_t)label->number
                       : enemy_placement(read, actor, v.modules, actor_head.model);
        if (number <= 0 || number >= 100000000 || !GET(actor, 0x4700, p) || p != v.command
            || control.tag != image + W_CAI || !GET(actor, 0x4718, placed))
            return false;
        memcpy(&descriptor, placed, 8);
        memcpy(&v.kind, placed + 8, 4);
        if (label && !w_authored_label(read, area, label, &v))
            return false;
    }
    v.number = (uint32_t)number;
    why->step = WB_KEY;
    /* Physical label is still checked. It no longer decides which asset
       must occupy the seat. The AI-only AC checks above remain mandatory. */
    unsigned form = w_model(map->first + index);
    if ((v.ac ? form != 0 : (!form || actor_head.model != form))
        || w_key(map->map, index, v.number, v.kind) != expected
        || w_origins[map->first + index].label != w_tag(8, map->map, v.number, 0)) {
        /* Diagnostics only. A different template is never a binding. */
        why->number = v.number;
        why->kind = v.kind;
        why->model_tag = (uint16_t)((v.ac ? 0 : actor_head.model) + 1);
        return false;
    }
    why->step = WB_PARAM;
    if (!GET(descriptor, 0, def) || !valid(def.record)
        || (label && label->definition != def.definition))
        return false;
    why->step = WB_LOGIC;
    if (!w_owned(image, read, v.logic, W_LOGIC, actor))
        return false;
    why->step = WB_BODY;
    if (!w_owned(image, read, v.body, AC6_PHYSICS_TYPE, actor) || v.body == campaign->self->physics
        || v.body == campaign->guest->physics)
        return false;
    why->step = WB_DAMAGE;
    if (!w_owned(image, read, v.damage, v.ac ? W_AC_DAMAGE : W_DAMAGE, actor))
        return false;
    why->step = WB_ACTION;
    if (!w_owned(image, read, v.act, W_ACTION, actor))
        return false;
    why->step = WB_CLASS;
    /* An actor class is not a damage role. Resolve the role through the local NPC descriptor; both
     * classes use the same combat path. */
    if (!v.ac) {
        uint8_t family;
        if (!GET(def.record, 0x132, family) || family > 1
            || actor_head.role != (family == 1 ? 7u : 5u))
            return false;
    }
    if (!w_owned(image, read, v.weapon, W_WEAPON, actor))
        v.weapon = 0;
    v.param = def.record;
    v.definition = def.definition;
    why->step = WB_CHANGED;
    WHead end;
    if (!GET(actor, 0, end) || memcmp(&end, &actor_head.head, sizeof(end)) || !GET(v.slot, 0, p)
        || p != actor || !GET(actor, 0x320, p) || p != v.modules || !GET(descriptor, 0, last)
        || memcmp(&def, &last, sizeof(def)))
        return false;
    why->step = WB_OK;
    *out = v;
    return true;
}

static inline bool w_bind_report(const Campaign *campaign, const WArea *area, unsigned index,
                                 const WSlot *row, WRef *out, WBindReport *why) {
    return w_bind_visibility(campaign, area, index, row, out, why, false, false);
}

static inline bool w_bind(const Campaign *campaign, const WArea *area, unsigned index,
                          const WSlot *row, WRef *out) {
    WBindReport why;
    return w_bind_report(campaign, area, index, row, out, &why);
}

static inline bool w_same_ref(const WRef *a, const WRef *b) {
    return a->actor == b->actor && a->handle == b->handle && a->slot == b->slot
           && a->modules == b->modules && a->data == b->data && a->control == b->control
           && a->command == b->command && a->policy == b->policy && a->logic == b->logic
           && a->body == b->body && a->act == b->act && a->damage == b->damage
           && a->weapon == b->weapon && a->definition == b->definition && a->status == b->status
           && a->effect == b->effect && a->param == b->param && a->kind == b->kind
           && a->number == b->number && a->map == b->map && a->index == b->index && a->ac == b->ac;
}

static inline bool w_live_visibility(const Campaign *campaign, const WRef *actor_ref, WLive *out,
                                     bool disabled) {
    TandemRead read = campaign->read;
    uintptr_t again;
    uint64_t handle;
    WLive live;
    memset(&live, 0, sizeof(live));
    WSlot last;
    WState state;
    WHead head;
    uint16_t marker[2];
    float transform[8];
    if (!actor_ref->actor || actor_ref->actor == campaign->self->actor
        || actor_ref->actor == campaign->guest->actor || !GET(actor_ref->slot, 0, live.seat)
        || live.seat.actor != actor_ref->actor || live.seat.status != 4
        || (live.seat.flags & 1) != disabled || !GET(actor_ref->actor, 0, head)
        || head.id != actor_ref->handle || head.slot != actor_ref->slot
        || head.table != campaign->image + (actor_ref->ac ? AC6_PLAYER_TYPE : ENEMY_TYPE)
        || !GET(actor_ref->actor, 0x320, state) || state.modules != actor_ref->modules
        || (state.retiring & 0x40) || !GET(actor_ref->modules, 0, again) || again != actor_ref->data
        || !GET(actor_ref->policy, 0x28, live.blocked) || !GET(actor_ref->actor, 0x4510, marker)
        || !GET(actor_ref->body, 0x50, transform) || !GET(actor_ref->data, 0x278, live.ap)
        || live.ap.maximum < 1 || live.ap.maximum > 10000000 || live.ap.current < 0
        || live.ap.current > live.ap.maximum || live.ap.base < 0 || live.ap.base > 10000000
        || !GET(actor_ref->actor, 8, handle) || handle != actor_ref->handle
        || !GET(actor_ref->slot, 0, last) || memcmp(&live.seat, &last, sizeof(last)))
        return false;
    live.retiring = state.retiring;
    live.ended = state.ended;
    memcpy(live.q, transform, sizeof(live.q));
    memcpy(live.pos, transform + 4, sizeof(live.pos));
    double mag = 0;
    for (unsigned i = 0; i < 4; i++) {
        if (!(fabsf(live.q[i]) <= 1.01f) || !(fabsf(live.pos[i]) < 1000000.f))
            return false;
        mag += (double)live.q[i] * live.q[i];
    }
    if (!(mag > .95 && mag < 1.05))
        return false;
    live.spawn = (uint16_t)(((marker[0] & 255u) << 1) | ((marker[1] & 15u) << 9)
                            | ((live.seat.flags >> 1) & 1));
    memcpy(out, &live, sizeof(live));
    return true;
}

static inline bool w_live(const Campaign *campaign, const WRef *actor_ref, WLive *out) {
    return w_live_visibility(campaign, actor_ref, out, false);
}

static inline bool w_playing(const WLive *a) {
    return ac6_simulating(&a->seat, a->ap.current, a->ended, a->retiring);
}

/* A subset of c9980 is not scenery: mission scripts query the vital
   module on a named damage receiver and separately animate an asset.
   Keep those endpoints OUT of w_slots and the ordinary actor resolver.
   No movement, AI, equipment, spawn changes or action graph are required
   or permitted. Also used by the collision callbacks (read-only). */
static uint8_t w_proxy_index[W_MAX]; /* installed once, before callbacks */

static inline const WProxy *w_proxy(unsigned index) {
    return index < W_MAX && w_proxy_index[index] ? w_proxies + w_proxy_index[index] - 1 : NULL;
}

enum WEndpointCheck {
    WE_OK,
    WE_MAP,
    WE_SLOT,
    WE_CLASS,
    WE_CONTROLLER,
    WE_MODULES,
    WE_DEFINITION,
    WE_VITAL,
    WE_LOGIC,
    WE_DAMAGE,
    WE_LABEL,
    WE_PLACEMENT,
    WE_HEALTH,
    WE_CHANGED,
    WE_NAME
};

static inline enum WEndpointCheck w_probe_endpoint(const Campaign *campaign, const WArea *area,
                                                   const WProxy *proxy, WRef *out, WLive *live) {
    if (!proxy || area->map >= W_MAPS || proxy->index >= W_MAX || w_slots[proxy->index])
        return WE_MAP;
    const WMap *map = w_maps + area->map;
    if (proxy->index < map->first || proxy->index >= map->first + map->count
        || map->map
               != (0x01000000u | ((unsigned)proxy->mst / 100) << 16
                   | ((unsigned)proxy->mst % 100) << 8))
        return WE_MAP;
    TandemRead read = campaign->read;
    WRef v = {.index = proxy->index - map->first, .map = area->map};
    v.slot = area->slots + 16u * v.index;
    WLive s = {0};
    if (!GET(v.slot, 0, s.seat) || !valid(s.seat.actor) || s.seat.actor == campaign->self->actor
        || s.seat.actor == campaign->guest->actor || ac6_residency(&s.seat) != AC6_RESIDENT)
        return WE_SLOT;
    v.actor = s.seat.actor;
    WActorHead head;
    WControl control;
    WState state;
    WDefinition def, last;
    uint64_t pilot;
    uintptr_t descriptor, value, modules[0x148 / 8];
    uint8_t family;
    if (!GET(v.actor, 0, head) || head.head.table != campaign->image + ENEMY_TYPE
        || head.head.slot != v.slot || head.model != 9980 || head.role != 5 || !head.head.id
        || (uint32_t)head.head.id == UINT32_MAX || head.head.id == campaign->guest->handle
        || !GET(campaign->self->actor, 8, pilot) || head.head.id == pilot)
        return WE_CLASS;
    if (!GET(head.control, 0, control) || control.actor != v.actor
        || control.tag != campaign->image + W_CAI || !GET(control.policy, 0, value)
        || value != campaign->image + W_POLICY || !GET(control.policy, 0x28, s.blocked))
        return WE_CONTROLLER;
    if (!GET(v.actor, 0x320, state) || (state.retiring & 0x40) || !GET(state.modules, 0, modules))
        return WE_MODULES;
    if (!GET(v.actor, 0x4718, descriptor) || !GET(descriptor, 0, def)
        || def.definition != proxy->definition || !GET(def.record, 0x132, family) || family
        || !GET(v.actor, 0x4720, v.kind))
        return WE_DEFINITION;
    s.ended = state.ended;
    s.retiring = state.retiring;
    v.handle = head.head.id;
    v.control = head.control;
    v.policy = control.policy;
    v.param = def.record;
    v.definition = def.definition;
    v.modules = state.modules;
    v.data = modules[0];
    v.logic = modules[1];
    v.status = modules[0x88 / 8];
    v.damage = modules[0xa0 / 8];
    v.effect = modules[0x140 / 8];
    if (!w_owned(campaign->image, read, v.data, VITAL_TYPE, v.actor))
        return WE_VITAL;
    if (!w_owned(campaign->image, read, v.logic, W_LOGIC, v.actor))
        return WE_LOGIC;
    if (!w_owned(campaign->image, read, v.damage, W_DAMAGE, v.actor))
        return WE_DAMAGE;
    int32_t label = enemy_placement(read, v.actor, v.modules, 9980);
    if (label <= 0 || label >= 100000000 || w_model(proxy->index) != 9980)
        return WE_LABEL;
    v.number = (uint32_t)label;
    uint64_t key = w_mix(w_tag(7, map->map, v.index, v.number), v.kind);
    WHead again;
    WSlot seat;
    if (w_mix(w_mix(key, v.definition), proxy->entity) != proxy->key)
        return WE_PLACEMENT;
    if (!GET(v.data, 0x278, s.ap) || s.ap.base < 1 || s.ap.base > 10000000 || s.ap.maximum < 1
        || s.ap.maximum > 10000000 || s.ap.current < 0 || s.ap.current > s.ap.maximum)
        return WE_HEALTH;
    if (!GET(v.actor, 0, again) || memcmp(&again, &head.head, sizeof(again))
        || !GET(v.slot, 0, seat) || memcmp(&seat, &s.seat, sizeof(seat))
        || !GET(v.actor, 0x320, value) || value != v.modules || !GET(v.modules, 0, value)
        || value != v.data || !GET(descriptor, 0, last) || memcmp(&last, &def, sizeof(last)))
        return WE_CHANGED;
    *out = v;
    *live = s;
    return WE_OK;
}

/* Resolve the identity again before an engine call. A capture pointer
   cannot be resurrected using its old local handle or a network key. */
enum WIdentity { WI_UNPROVEN, WI_DIFFERENT, WI_SAME };

static inline enum WIdentity w_recheck(const Campaign *campaign, const ActiveMaps *maps,
                                       const WArea *area, const WRef *actor_ref, WLive *out) {
    WRef now;
    WSlot row;
    WBindReport proof;
    TandemRead read = campaign->read;
    if (actor_ref->map != area->map || !w_area_same(campaign->image, read, maps, area)
        || !GET(actor_ref->slot, 0, row))
        return WI_UNPROVEN;
    if (!w_bind_report(campaign, area, actor_ref->index, &row, &now, &proof))
        return w_displaced(read, actor_ref, &row, &proof) ? WI_DIFFERENT : WI_UNPROVEN;
    if (!w_same_ref(&now, actor_ref))
        return WI_DIFFERENT;
    return w_live(campaign, &now, out) && w_area_same(campaign->image, read, maps, area)
               ? WI_SAME
               : WI_UNPROVEN;
}
#ifdef WORLD_TEST
static inline bool w_again(const Campaign *campaign, const ActiveMaps *maps, const WArea *area,
                           const WRef *actor_ref, WLive *out) {
    return w_recheck(campaign, maps, area, actor_ref, out) == WI_SAME;
}
#endif
#endif
