#ifndef TANDEM_STATION_LAYER_CLAIM_H
#define TANDEM_STATION_LAYER_CLAIM_H
/* single-actor scheduling. Not an instruction to create
   a character, unhide a seat, run an AI routine or change any map mask.
   The presentation pair (+4074 vs +14) is not the simulation pair. */
#include "world/controller/animation/layers.h"

typedef struct {
    WRef r;
    ALMask before, held;
    unsigned lane;
    bool active;
} ALLayer;

#ifdef WORLD_TEST
static bool (*al_exchange_stub)(uintptr_t, uint32_t, uint32_t);
#endif
static inline bool al_exchange(uintptr_t actor, unsigned lane, uint32_t from, uint32_t to) {
    if (!valid(actor) || (actor & 3) || lane >= 8 || from == to)
        return false;
    uintptr_t p = actor + 0x4054 + 4u * lane;
#ifdef WORLD_TEST
    return al_exchange_stub && al_exchange_stub(p, from, to);
#else
    return __atomic_compare_exchange_n((uint32_t *)p, &from, to, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
#endif
}

static bool al_plan(ALProof p, ALLayer *v) {
    unsigned area = al_count(&p.local.area), actor = al_count(&p.actor.area);
    if (v->active || area != 1 || !actor || actor >= 256
        || al_overlap(&p.actor.area, &p.local.area))
        return false;
    for (unsigned j = 0; j < 8; j++) {
        uint32_t bit = p.local.area.word[j];
        if (!bit)
            continue;
        v->lane = j;
        v->before = v->held = p.actor.area;
        v->held.word[j] |= bit;
        return true;
    }
    return false;
}

static bool al_identity(TandemRead read, const WRef *actor_ref) {
    WHead h;
    return read && actor_ref->actor && actor_ref->handle && !actor_ref->ac
           && GET(actor_ref->actor, 0, h) && h.table == w_image + ENEMY_TYPE
           && h.id == actor_ref->handle && h.slot == actor_ref->slot && w_keep(actor_ref, read)
           && w_owned(w_image, read, actor_ref->body, AC6_PHYSICS_TYPE, actor_ref->actor)
           && w_owned(w_image, read, actor_ref->data, VITAL_TYPE, actor_ref->actor);
}

/* A new authored mask wins. Do not overwrite a replacement or merge
   against a foreign update. An engine restore already counts as clean. */
enum { AL_NONE, AL_RESTORED, AL_NATIVE, AL_REPLACED, AL_CHANGED, AL_MISSED };

static unsigned al_return(TandemRead read, ALLayer *v) {
    if (!v->active)
        return AL_NONE;
    v->active = false;
    const WRef *actor_ref = &v->r;
    ALMask current;
    if (v->lane >= 8 || !al_identity(read, actor_ref) || !GET(actor_ref->actor, 0x4054, current)
        || !w_keep(actor_ref, read))
        return AL_REPLACED;
    if (!memcmp(&current, &v->before, sizeof current))
        return AL_NATIVE;
    if (memcmp(&current, &v->held, sizeof current))
        return AL_CHANGED;
    if (!al_exchange(actor_ref->actor, v->lane, v->held.word[v->lane], v->before.word[v->lane]))
        return AL_MISSED;
    return !GET(actor_ref->actor, 0x4054, current) || memcmp(&current, &v->before, sizeof current)
                   || !w_keep(actor_ref, read)
               ? AL_MISSED
               : AL_RESTORED;
}

/* Admission still belongs to the caller. Require the original engine
   distance request, physical address, model and independent layer veto.
   A successful compare is only a request. Only the engine's subsequent
   activation is evidence that any actual work has become possible. */
static bool al_request(const Campaign *campaign, const ActiveMaps *maps, const WArea *area,
                       const WRef *actor_ref, float radius, const ALProof *witness, ALLayer *v) {
    TandemRead read = campaign->read;
    ALMask empty;
    ALProof now;
    WSlot slot;
    WRef actual;
    WBindReport b;
    uint32_t allow, deny;
    uint8_t ai, disabled, retired, ended;
    int32_t ap;
    if (v->active || !witness || !campaign->engine || campaign->peer_down || radius < 0
        || !al_identity(read, actor_ref) || !od_radius_owned(read, actor_ref, radius)
        || !GET(actor_ref->slot, 0, slot) || slot.actor != actor_ref->actor || (slot.flags & 3)
        || slot.status || slot.want
        || !w_bind_visibility(campaign, area, actor_ref->index, &slot, &actual, &b, false, true)
        || !w_same_ref(actor_ref, &actual) || !GET(actor_ref->actor, 0x330, allow) || allow != 502
        || !GET(actor_ref->actor, 0x4274, deny) || deny != 9 || !GET(actor_ref->control, 0x118, ai)
        || !(ai & 1) || !GET(actor_ref->policy, 0x28, disabled) || (disabled & 1)
        || !GET(actor_ref->actor, 0x365, retired) || (retired & 0x40)
        || !GET(actor_ref->actor, 0x366, ended) || (ended & 0x27)
        || !GET(actor_ref->data, 0x278, ap) || ap <= 0 || ap > 10000000
        || !GET(campaign->image, 0x4e11fb0, empty) || al_count(&empty)
        || !al_read(campaign, maps, area, actor_ref, &now) || memcmp(&now, witness, sizeof now)
        || !al_plan(now, v) || !od_radius_owned(read, actor_ref, radius))
        return false;
    if (!al_exchange(actor_ref->actor, v->lane, v->before.word[v->lane], v->held.word[v->lane]))
        return false;
    v->r = *actor_ref;
    v->active = true;
    return true;
}
#endif
