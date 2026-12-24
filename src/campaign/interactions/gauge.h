#ifndef TANDEM_STORY_GAUGE_H
#define TANDEM_STORY_GAUGE_H

#include "campaign/game/game_callbacks.inc"
#include <math.h>

/* AC6 Access is not HP. A partner may only ask to hold the same locally
   present control, never set a meter or manufacture a successful scan. */
typedef struct {
    uint16_t rule, left, maximum, serial;
    uint32_t scene;
} GaugeWire;

_Static_assert(sizeof(GaugeWire) == 12, "bounded Access sequence, equality only");

typedef struct {
    int32_t left;
    float reduction;
    int32_t maximum;
    uint8_t active, request, eligible, evaluated;
} AccessGauge;

_Static_assert(sizeof(AccessGauge) == 16, "Access layout");

typedef struct {
    uintptr_t component, actor;
    uint64_t identity;
    AccessGauge gauge;
    int32_t xyz[3];
} Target;

typedef struct {
    uint64_t seen[MAX_INPUTS], sample, emitted, remote, moved, step, observed;
    uint64_t source, receiver;
    unsigned from, trying, cursor;
    int last;
    uint16_t seq;
    GaugeWire pending;
    bool holding, advancing;
} GaugeState;

static bool gauge_valid(const Area *area, const GaugeWire *g) {
    if (!g->rule)
        return !(g->left || g->maximum || g->serial || g->scene);
    if (!area || g->rule > area->n_input || !g->serial || g->left >= g->maximum)
        return false;
    const InputRule *rule = &sensors[area->input + g->rule - 1];
    return story_access(rule->kind) && !ac6_group_operand(rule->object);
}

static bool near_access(const int32_t xyz[3], const int32_t target[3]) {
    double dist = 0;
    for (unsigned i = 0; i < 3; i++) {
        double d = (double)xyz[i] - target[i];
        dist += d * d;
    }
    return dist <= 42000. * 42000.; /* measured opener reach, in thousandths */
}
#ifdef STORY_TEST
static void request_access(uintptr_t image, uintptr_t component);
#else
static void request_access(uintptr_t image, uintptr_t component) {
    ((void (*)(uintptr_t))(image + 0x8a80e0))(component);
}
#endif
static bool access_bindings(TandemRead read, uintptr_t image) {
    uint64_t a, b, c, d, e;
    return GET(image, AC6_ACTOR_LOOKUP, a) && a == UINT64_C(0x56415618245c8948)
           && GET(image, 0x8a80e0, b) && b == UINT64_C(0x36b007e920c18348)
           && GET(image, 0xc130f0, c) && (c & UINT64_C(0xffffffffff)) == UINT64_C(0xc3011d41c6)
           && GET(image, 0xc131ac, d) && d == UINT64_C(0x480000a5a0928b48)
           && GET(image, 0xc134dc, e) && e == UINT64_C(0x001f47c6001d47c6);
}

/* Exclude grouped map references. Resolve individual objects locally for the duration of this call
 * only. */
static bool read_target(const Campaign *campaign, const Area *area, const InputRule *rule,
                        Target *out) {
    if (!story_access(rule->kind) || !rule->object || ac6_group_operand(rule->object))
        return false;
    uint32_t id[3] = {story_map_base(area) + rule->object, 0, UINT16_MAX};
    TandemRead read = campaign->read;
    uintptr_t image = campaign->image, modules, body, comp;
    uintptr_t actor = resolve_entity(image, id);
    uint64_t h, h2;
    uint32_t role;
    AccessGauge g, check;
    float xyz[3];
    if (!valid(actor) || actor == campaign->self->actor
        || (campaign->guest && actor == campaign->guest->actor)
        || !story_ptr(read, actor, 0, image + 0x3833bb8) || !GET(actor, 8, h)
        || (uint32_t)h == UINT32_MAX || !GET(actor, 0x90, role) || role != 5
        || !GET(actor, 0x320, modules) || !GET(modules, 0x1b0, comp)
        || !story_ptr(read, comp, 0, image + 0x381c2f8) || !story_ptr(read, comp, 8, actor)
        || !story_ptr(read, comp, 0x10, image + 0x381c2c8) || !story_ptr(read, comp, 0x18, actor)
        || !story_ptr(read, comp, 0x20, image + 0x38d0158)
        || !story_ptr(read, comp, 0x28, comp + 0x10) || !GET(comp, 0x30, g) || g.left < 0
        || g.maximum <= 0 || g.maximum > UINT16_MAX || g.left > g.maximum || !isfinite(g.reduction)
        || g.reduction < 0 || g.reduction > g.maximum + 1. || g.active > 1 || g.request > 1
        || g.eligible > 1 || g.evaluated > 1 || !GET(modules, 0x68, body)
        || !story_ptr(read, body, 0, image + AC6_PHYSICS_TYPE) || !story_ptr(read, body, 8, actor)
        || !GET(body, 0x60, xyz) || !GET(comp, 0x30, check) || memcmp(&g, &check, sizeof g)
        || !story_ptr(read, modules, 0x1b0, comp) || !story_ptr(read, actor, 0x320, modules)
        || !GET(actor, 8, h2) || h2 != h)
        return false;
    Target target = {.component = comp, .actor = actor, .identity = h, .gauge = g};
    for (unsigned j = 0; j < 3; j++) {
        if (!isfinite(xyz[j]) || fabsf(xyz[j]) > 1000000.f)
            return false;
        target.xyz[j] = (int32_t)(xyz[j] * 1000.f);
    }
    *out = target;
    return true;
}

static bool access_clock(uint64_t now, uint64_t at, unsigned life) {
    return at && now >= at && now - at < life;
}

static bool access_scene(const Campaign *campaign) {
    TandemRead read = campaign->read;
    return campaign->engine && campaign->world && campaign->self && campaign->self->actor
           && campaign->state && campaign->state->positioned
           && campaign->state->gate == GATE_INACTIVE && campaign->scene
           && campaign->scene != UINT32_MAX && read
           && story_ptr(read, campaign->image, AC6_CHARS_RVA, campaign->self->manager)
           && story_ptr(read, campaign->self->manager, 0xa5a0, campaign->self->actor)
           && access_bindings(read, campaign->image);
}

static bool gauge_engine(const Campaign *campaign) {
    return !campaign->down && !campaign->peer_down && campaign->guest && campaign->synced
           && campaign->scene == campaign->peer_scene && access_scene(campaign);
}

/* Proximity alone isn't a boarding pass. The live button's shape test
   is the one used by AC6's own Access interaction. Resolve its local
   parameter through the owner rather than accepting one over the wire. */
static bool boarding_area(const Campaign *campaign, const Target *target) {
    if (!near_access(campaign->state->xyz1000, target->xyz))
        return false;
    TandemRead read = campaign->read;
    uintptr_t modules, data, parts, definition;
    uint32_t button;
    if (!GET(target->actor, 0x320, modules) || !GET(modules, 0, data) || !GET(data, 0x28, parts)
        || !GET(parts, 0x68, definition) || !GET(definition, 0, button) || !button
        || button > INT32_MAX)
        return false;
    return wing_reach(read, campaign->image, target->actor, campaign->self->actor,
                      target->component, button)
           && story_ptr(read, target->actor, 8, target->identity)
           && story_ptr(read, target->component, 8, target->actor);
}

/* 3:24 can name a moving physical NPC instead of a mission Access
   controller. The real press is already held by its own event. Check
   BOTH pilots locally with that exact button on the current moving
   owner, not an approximate distance to the player who pressed it.
   Runs on an engine update, never on a still-running network thread. */
static bool cabin_reach(const Campaign *campaign, const InputRule *rule) {
    if (rule->kind != MAP_RIDE || campaign->scene != ride_cell(rule) || !access_scene(campaign))
        return false;
    TandemRead read = campaign->read;
    uint32_t key[3] = {rule->object, 0, UINT16_MAX}, entity;
    uintptr_t actor = resolve_entity(campaign->image, key), slot;
    uint64_t identity;
    if (!valid(actor) || actor == campaign->self->actor
        || (campaign->guest && actor == campaign->guest->actor)
        || !story_ptr(read, actor, 0, campaign->image + 0x3833bb8) || !GET(actor, 8, identity)
        || !identity || (uint32_t)identity == UINT32_MAX || !GET(actor, 0x10, slot)
        || !story_ptr(read, slot, 0, actor) || !GET(actor, 0x380, entity) || entity != rule->object)
        return false;
    return wing_reach(read, campaign->image, actor, campaign->self->actor, 0, rule->threshold)
           && resolve_entity(campaign->image, key) == actor
           && ac6_same_actor(read, actor, slot, identity);
}

static bool gauge_wing(const Campaign *campaign, const Area *area, const InputRule *rule,
                       const Target *t) {
    uint64_t token = atomic_load(&bridge.active), now = callback_now(), guest = 0;
    unsigned owner = atomic_load(&scan.entity), script = atomic_load(&scan.script);
    uint64_t grant = atomic_load(&scan.grant);
    if (!token || !grant || (script != 510 && script != 515) || !gauge_engine(campaign)
        || rule->kind != ACCESS_DONE || rule->witness || rule->threshold || rule->test
        || story_travel(rule) || single_door(area, rule)
        || (owner != rule->object && local_id(area, owner) != rule->object) || !t->identity
        || t->identity != atomic_load(&scan.target) || token != atomic_load(&scan.active)
        || now >= atomic_load(&scan.expires)
        || !partner_eligible(campaign->read, campaign->image, token, t->actor, t->identity,
                             t->component, atomic_load(&scan.id), now, &guest, NULL)
        || guest != campaign->guest->handle || guest != atomic_load(&scan.guest)
        || grant != atomic_load(&scan.grant) || token != atomic_load(&scan.active))
        return false;
    /* An independent seat may be hundreds of metres from this control.
       Scope each step to the actual initiator, not both primaries. */
    uint64_t expires = atomic_load(&scan.expires);
    if (expires < now + 450 && expires > now)
        atomic_compare_exchange_strong(&scan.expires, &expires, now + 450);
    atomic_store(&scan.through, now + 165);
    atomic_store(&scan.drive, grant);
    return true;
}

static void gauge_follow(const Campaign *campaign, const Area *area, GaugeState *s,
                         const GaugeWire *peer) {
    if (!peer->rule || !gauge_valid(area, peer) || peer->scene != campaign->scene)
        return;
    const InputRule *rule = &sensors[area->input + peer->rule - 1];
    if (single_door(area, rule))
        return; /* no second meter for a single terminal wait */
    bool waiting = false;
    for (unsigned i = 0; i < area->n_input; i++) {
        const InputRule *local = &sensors[area->input + i];
        if (story_access(local->kind) && local->object == rule->object
            && access_clock(campaign->now, s->seen[i], 650)) {
            waiting = true;
            break;
        }
    }
    if (!waiting)
        return;
    if (s->pending.serial != peer->serial) {
        if (s->trying != rule->object || s->pending.maximum != peer->maximum
            || !access_clock(campaign->now, s->remote, 550) || peer->left > s->pending.left) {
            s->trying = rule->object;
            s->holding = s->advancing = false;
            s->receiver = s->moved = s->observed = 0;
        } else if (peer->left < s->pending.left) {
            s->advancing = true;
            s->moved = campaign->now;
        }
        s->remote = campaign->now;
        s->pending = *peer;
    }
    if (!s->advancing || !access_clock(campaign->now, s->moved, 360)
        || !access_clock(campaign->now, s->remote, 360) || s->step == campaign->now)
        return;
    Target t;
    if (!read_target(campaign, area, rule, &t) || !near_access(campaign->peer_xyz, t.xyz)
        || t.gauge.maximum != peer->maximum || t.gauge.left <= peer->left
        || (s->receiver && t.identity != s->receiver))
        return;
    if (gauge_wing(campaign, area, rule, &t)) {
        if (!s->holding && campaign->report)
            campaign->report("story.wing-drive", campaign->mission, rule->object, peer->maximum);
        s->holding = true;
        s->receiver = t.identity;
        s->step = campaign->now;
        s->last = t.gauge.left;
        return;
    }
    if (!near_access(campaign->state->xyz1000, t.xyz) || !t.gauge.eligible || t.gauge.request
        || (t.gauge.active && !s->holding))
        return;
    if (!s->holding || t.gauge.left < s->last)
        s->observed = campaign->now;
    if (!access_clock(campaign->now, s->observed, 550))
        return;
    /* This single-frame request is consumed and cleared by the native
       update. Only the game computes cost, speed, eligibility and zero. */
    request_access(campaign->image, t.component);
    TandemRead read = campaign->read;
    uint8_t ack;
    if (!GET(t.component, 0x3d, ack) || ack != 1)
        return;
    if (!s->holding && campaign->report)
        campaign->report("story.hold", campaign->mission, rule->object, peer->maximum);
    s->holding = true;
    s->receiver = t.identity;
    s->step = campaign->now;
    s->last = t.gauge.left;
}

static void gauge_tick(const Campaign *campaign, const Area *area, uint64_t token, GaugeState *s,
                       GaugeWire *out, const GaugeWire *peer) {
    for (unsigned i = 0; i < area->n_input; i++) {
        const InputRule *input = sensors + area->input + i;
        if ((story_access(input->kind) || input->kind == MAP_RIDE || story_cabin(input))
            && atomic_exchange(&bridge.watching[i], 0) == token)
            s->seen[i] = campaign->now;
    }
    if (!gauge_engine(campaign)) {
        *out = (GaugeWire){0};
        return;
    }
    gauge_follow(campaign, area, s, peer);
    if (access_clock(campaign->now, s->sample, 24))
        return;
    s->sample = campaign->now;
    if (!access_clock(campaign->now, s->emitted, 320))
        *out = (GaugeWire){0};
    unsigned checked = 0;
    for (unsigned count = 0; count < area->n_input && checked < 3; count++) {
        unsigned i = s->cursor++ % area->n_input;
        const InputRule *rule = &sensors[area->input + i];
        if (!story_access(rule->kind) || !access_clock(campaign->now, s->seen[i], 450)
            || (rule->object == s->trying && access_clock(campaign->now, s->step, 900)))
            continue;
        Target t;
        checked++;
        if (!read_target(campaign, area, rule, &t) || !near_access(campaign->state->xyz1000, t.xyz)
            || t.gauge.left >= t.gauge.maximum || !t.gauge.eligible
            || (t.gauge.left && !t.gauge.active))
            continue;
        if (!t.gauge.left
            && (s->from != rule->object || s->source != t.identity
                || !access_clock(campaign->now, s->emitted, 400)))
            continue;
        if (!out->rule && t.gauge.left && campaign->report)
            campaign->report("story.scan", campaign->mission, rule->object, t.gauge.maximum);
        if (++s->seq == 0)
            ++s->seq;
        *out = (GaugeWire){.rule = (uint16_t)(i + 1),
                           .left = (uint16_t)t.gauge.left,
                           .maximum = (uint16_t)t.gauge.maximum,
                           .serial = s->seq,
                           .scene = campaign->scene};
        s->source = t.identity;
        s->from = rule->object;
        s->emitted = campaign->now;
        return;
    }
}
#endif
