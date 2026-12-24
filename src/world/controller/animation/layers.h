#ifndef TANDEM_STATION_LAYERS_H
#define TANDEM_STATION_LAYERS_H

/* Both 256-bit descriptors must overlap in the current map. This is independent of the horizontal
 * and vertical distance tests. */
typedef struct {
    uint32_t word[8];
} ALMask;

typedef struct {
    ALMask view, area, third;
} ALMap;

typedef struct {
    ALMask area, view, third;
} ALActor;

typedef struct {
    ALActor actor;
    ALMap local;
} ALProof;

static inline unsigned al_count(const ALMask *x) {
    unsigned n = 0;
    for (unsigned j = 0; j < 8; j++)
        n += __builtin_popcount(x->word[j]);
    return n;
}

static inline unsigned al_overlap(const ALMask *a, const ALMask *b) {
    unsigned n = 0;
    for (unsigned j = 0; j < 8; j++)
        n += __builtin_popcount(a->word[j] & b->word[j]);
    return n;
}

static inline uint32_t al_stamp(const ALMask *x) {
    uint64_t s = UINT64_C(0x524547494f4e);
    for (unsigned j = 0; j < 8; j++)
        s = w_mix(s, x->word[j]);
    return (uint32_t)(s ^ (s >> 32));
}

static inline bool al_read(const Campaign *campaign, const ActiveMaps *maps, const WArea *area,
                           const WRef *actor_ref, ALProof *out) {
    TandemRead read = campaign->read;
    uintptr_t layer, again;
    ALProof p, q;
    size_t at = area->area.index * 24u + 16;
    if (actor_ref->map != area->map || !w_area_same(campaign->image, read, maps, area)
        || !GET(maps->directory, at, layer) || !valid(layer) || (layer & 3)
        || !GET(layer, 0x14, p.local) || !GET(actor_ref->actor, 0x4054, p.actor)
        || !w_keep(actor_ref, read) || !GET(actor_ref->actor, 0x4054, q.actor)
        || !GET(layer, 0x14, q.local) || memcmp(&p, &q, sizeof p)
        || !GET(maps->directory, at, again) || again != layer
        || !w_area_same(campaign->image, read, maps, area))
        return false;
    *out = p;
    return true;
}
#endif
