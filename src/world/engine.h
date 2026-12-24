#ifndef TANDEM_WORLD_ENGINE_H
#define TANDEM_WORLD_ENGINE_H

#include "world/actors/identity.h"
#include "runtime/dispatch.h"

/* Host-generated numbers never choose a method. This is a closed list of
   x64 ABIs for the supported executable verified at module entry. */
typedef void (*WHit)(uintptr_t damage, uintptr_t source, uintptr_t result);
typedef int32_t (*WStability)(uintptr_t actor);

typedef struct {
    void (*ap)(uintptr_t, int32_t, uint8_t);
    void (*death)(uintptr_t);
    void (*floor)(uintptr_t, int32_t);
    void (*attention)(uintptr_t, uint64_t);
    void (*position)(uintptr_t, const float *);
    void (*rotation)(uintptr_t, const float *);
    void (*body)(uintptr_t, uint32_t, const float *);
    void (*part)(uintptr_t, uint32_t, int32_t);
    void (*placement)(uintptr_t, const void *);
    uint8_t (*encode)(void *, uint8_t, void *, uint64_t, uint32_t *);
    void (*decode)(uintptr_t, const void *, uint64_t);
    uintptr_t (*settings)(uintptr_t, uint32_t);
    WHit hit[2];
    void (*resolve)(uintptr_t, uintptr_t, uintptr_t, uint8_t, uint32_t);
    int32_t (*role)(uintptr_t);
    uint8_t (*barrier_write)(const void *, void *, uint64_t, uint32_t *);
    uint8_t (*barrier_read)(uintptr_t, const void *, uint64_t);
    void (*ratio)(uintptr_t, float);
    Ac6Lookup entity;
    void (*resist)(const uint32_t *, uint8_t);
    void (*invulnerable)(const uint32_t *, uint8_t);
    uint8_t (*bestow)(uintptr_t, int32_t);
    uint8_t (*clear)(uintptr_t, int32_t);
    void (*capacity)(uintptr_t, int32_t);
    uint8_t (*opponents)(uintptr_t, uintptr_t);
    WStability bonus[2];
    WDefinition *(*limits)(WDefinition *, uint32_t);
    void (*reaction)(uintptr_t, uint8_t);
    void (*visibility)(uintptr_t, uint8_t);
    void (*fade)(uintptr_t, uint8_t, float);
    void (*think)(uintptr_t, uint8_t);
    void (*stream_out)(uintptr_t, uint8_t);
    void (*default_read)(uintptr_t, uint8_t);
    void (*patrol)(uintptr_t, const uint32_t *);
    uint8_t (*point)(uintptr_t, const float *, const float *, float);
    void (*cadence)(uintptr_t, int32_t);
} WEngine;

static inline bool w_api(const Campaign *campaign, WEngine *api) {
    static const struct {
        uint32_t rva;
        uint64_t a, b;
    } sig[] = {{0x745870, 0xf88300000190818bULL, 0x89067ec23b0474feULL},
               {0x745876, 0x7ec23b0474fef883ULL, 0xc300000190918906ULL},
               {0x7458e0, 0x75010000036481f6ULL, 0x4400000190818b41ULL},
               {0x756d65, 0xfffe0000019083c7ULL, 0x000080838b48ffffULL},
               {0x9876ec, 0x01e6e9ffdbe1efe8ULL, 0x88f2e8cf8b480000ULL},
               {0x987760, 0x0172e9ffdbe17be8ULL, 0x88dee8cf8b480000ULL},
               {0x987c2c, 0x4808ebffdbdcafe8ULL, 0xffffdbdc95e8cb8bULL},
               {0x8c8480, 0xe8000002a0c18148ULL, 0x06ec833b00017c44ULL},
               {0x8c8497, 0xd2570f6043100ff3ULL, 0x000006f08b100ff3ULL},
               {0x8e00d0, 0x484845c7c370418bULL, 0x05bb25e3e9000000ULL},
               {0x82abb0, 0xe9c03345c8b60f45ULL, 0x02a3119000001ae4ULL},
               {0x739670, 0x8b4820ec83485340ULL, 0x00000320898b48d9ULL},
               {0xafdbb0, 0x818b486374c98548ULL, 0x2024548900000320ULL},
               {0x5f8020, 0x000230ec81485340ULL, 0xfffe282444c74800ULL},
               {0x8ca490, 0x0f6041110f02280fULL, 0xc7667041110f0228ULL},
               {0x8ca610, 0x83485708245c8948ULL, 0x0000055581f670ecULL},
               {0x7eac80, 0x74894808245c8948ULL, 0x4920ec8348571024ULL},
               {0x7eac10, 0x83485708245c8948ULL, 0xf98b48d8634930ecULL},
               {0x7465e0, 0x4868ec8348565340ULL, 0x334804659962058bULL},
               {0x86f6c0, 0x24448b4838ec8348ULL, 0x24448948d18b4c60ULL},
               {0x870e60, 0x8b4cc88b4dc18b48ULL, 0x000000c8c18148c2ULL},
               {0x15838d0, 0xc28b30ec83485340ULL, 0x48025732f90d8d48ULL},
               {0x86fa60, 0x5541544157565540ULL, 0x24ac8d4857415641ULL},
               {0x8889c0, 0x74894808245c8948ULL, 0x4130ec8348571024ULL},
               {0x86eab0, 0x6c894808245c8948ULL, 0x5718247489481024ULL},
               {0x87b520, 0x8b4820ec83485340ULL, 0xc0330875c98548d9ULL},
               {0x8a0d90, 0x00f8ec8148575340ULL, 0xfe202444c7480000ULL},
               {0x8a0f00, 0x0000c0ec81485340ULL, 0xfffe582444c74800ULL},
               {0xb02af0, 0x244c110ff3c0570fULL, 0xc7d18b48c12f0f10ULL},
               {AC6_ACTOR_LOOKUP, 0x56415618245c8948ULL, 0x8b4830ec83485741ULL},
               {0xae7480, 0x83485708245c8948ULL, 0xd98b48fab60f20ecULL},
               {0xae6140, 0x83485708245c8948ULL, 0xd98b48fab60f20ecULL},
               {0x744270, 0x00a8ec8148c48b48ULL, 0xafe03f05280f0000ULL},
               {0x7392f0, 0xe900000308898b48ULL, 0x9c8d4c900022c3f4ULL},
               {0x82aec0, 0x481024548901fa83ULL, 0x182444c71824448dULL},
               {0x993150, 0x40ec834857c48b48ULL, 0xfffffffed840c748ULL},
               {0x9481e0, 0x4800004718818b48ULL, 0x08408b481074c085ULL},
               {0xb684d0, 0x6c894808245c8948ULL, 0x4818247489481024ULL},
               {0x15981b0, 0xc28b20ec83485340ULL, 0x00b6bad98b481189ULL},
               {0x870b40, 0x74894808245c8948ULL, 0x3320ec8348571024ULL},
               {0x743eb0, 0x83485708245c8948ULL, 0xb60f10418b4820ecULL},
               {0x743fc0, 0xd28430ec83485340ULL, 0xf2280f202474290fULL},
               {0xaf7010, 0x8348534b74c98548ULL, 0x219ee8d98b4830ecULL},
               {0xb01ed0, 0x2051880374c98548ULL, 0xffb2de80e99066c3ULL},
               {0xb01040, 0x2151880374c98548ULL, 0x055e3cbae9c084c3ULL},
               {0x7459f0, 0x83485708245c8948ULL, 0xfa8b48d98b4820ecULL},
               {0x532aa0, 0x6c894808245c8948ULL, 0x5718247489481024ULL}};

    TandemRead read = campaign->read;
    uintptr_t b = campaign->image, p;
    for (unsigned i = 0; i < W_COUNT(sig); i++) {
        uint64_t t[2];
        if (!GET(b, sig[i].rva, t) || t[0] != sig[i].a || t[1] != sig[i].b)
            return false;
    }
    for (unsigned i = 0; i < 2; i++) {
        uint32_t v = i ? W_AC_DAMAGE : W_DAMAGE;
        if (!GET(b, v, p) || p != b + (i ? 0x888ec0 : 0x8878c0) || !GET(b, v + 0x38, p)
            || p != b + (i ? 0x8889c0 : 0x86fa60))
            return false;
        v = i ? AC6_PLAYER_TYPE : ENEMY_TYPE;
        if (!GET(b, v + 0x470, p) || p != b + (i ? 0xb684d0 : 0x9481e0))
            return false;
    }
    *api = (WEngine){
        .ap = (void (*)(uintptr_t, int32_t, uint8_t))(b + 0x82abb0),
        .death = (void (*)(uintptr_t))(b + 0x739670),
        .floor = (void (*)(uintptr_t, int32_t))(b + 0xafdbb0),
        .attention = (void (*)(uintptr_t, uint64_t))(b + 0x5f8020),
        .position = (void (*)(uintptr_t, const float *))(b + 0x8ca490),
        .rotation = (void (*)(uintptr_t, const float *))(b + 0x8ca610),
        .body = (void (*)(uintptr_t, uint32_t, const float *))(b + 0x7eac80),
        .part = (void (*)(uintptr_t, uint32_t, int32_t))(b + 0x7eac10),
        .placement = (void (*)(uintptr_t, const void *))(b + 0x7465e0),
        .encode = (uint8_t (*)(void *, uint8_t, void *, uint64_t, uint32_t *))(b + 0x86f6c0),
        .decode = (void (*)(uintptr_t, const void *, uint64_t))(b + 0x870e60),
        .settings = (uintptr_t (*)(uintptr_t, uint32_t))(b + 0x15838d0),
        .hit = {(WHit)(b + 0x86fa60), (WHit)(b + 0x8889c0)},
        .resolve = (void (*)(uintptr_t, uintptr_t, uintptr_t, uint8_t, uint32_t))(b + 0x86eab0),
        .role = (int32_t (*)(uintptr_t))(b + 0x87b520),
        .barrier_write = (uint8_t (*)(const void *, void *, uint64_t, uint32_t *))(b + 0x8a0d90),
        .barrier_read = (uint8_t (*)(uintptr_t, const void *, uint64_t))(b + 0x8a0f00),
        .ratio = (void (*)(uintptr_t, float))(b + 0xb02af0),
        .entity = (Ac6Lookup)(b + AC6_ACTOR_LOOKUP),
        .resist = (void (*)(const uint32_t *, uint8_t))(b + 0xae7480),
        .invulnerable = (void (*)(const uint32_t *, uint8_t))(b + 0xae6140),
        .bestow = (uint8_t (*)(uintptr_t, int32_t))(b + 0x744270),
        .clear = (uint8_t (*)(uintptr_t, int32_t))(b + 0x7392f0),
        .capacity = (void (*)(uintptr_t, int32_t))(b + 0x82aec0),
        .opponents = (uint8_t (*)(uintptr_t, uintptr_t))(b + 0x993150),
        .bonus = {(WStability)(b + 0x9481e0), (WStability)(b + 0xb684d0)},
        .limits = (WDefinition * (*)(WDefinition *, uint32_t))(b + 0x15981b0),
        .reaction = (void (*)(uintptr_t, uint8_t))(b + 0x870b40),
        .visibility = (void (*)(uintptr_t, uint8_t))(b + 0x743eb0),
        .fade = (void (*)(uintptr_t, uint8_t, float))(b + 0x743fc0),
        .think = (void (*)(uintptr_t, uint8_t))(b + 0xaf7010),
        .stream_out = (void (*)(uintptr_t, uint8_t))(b + 0xb01ed0),
        .default_read = (void (*)(uintptr_t, uint8_t))(b + 0xb01040),
        .patrol = (void (*)(uintptr_t, const uint32_t *))(b + 0x7459f0),
        .cadence = (void (*)(uintptr_t, int32_t))(b + 0x745870),
        .point = (uint8_t (*)(uintptr_t, const float *, const float *, float))(b + 0x532aa0)};
    return true;
}

/* Local graphs, not IDs from a remote build. Compare the row's state,
   kind and full row count before any request. */
typedef struct {
    uintptr_t head;
    uint32_t version, pad;
    uintptr_t base;
} WGraph;

static inline bool w_graph(TandemRead read, uintptr_t object, bool body, WGraph *g,
                           unsigned *count) {
    uintptr_t view;
    uint32_t span[2];
    if (!GET(object, body ? 0x88u : 0x18u, view) || !GET(view, body ? 8u : 0u, *g)
        || g->version != 0x3000c || !valid(g->base) || !GET(g->head, 0, span)
        || span[0] != (body ? 256u : 96u) || !span[1] || span[1] > 4096)
        return false;
    *count = span[1];
    return true;
}

static inline uint32_t w_stamp(unsigned rows, unsigned row, uint32_t authored) {
    uint64_t stamp = w_tag(3, rows, row, authored);
    uint32_t folded = (uint32_t)stamp ^ (uint32_t)(stamp >> 32);
    return folded ? folded : 1;
}

static inline bool w_row(TandemRead read, uintptr_t object, bool body, uint32_t lane, WRow *result,
                         uint32_t *entries, float *value, int32_t *pending, uint8_t *pulse) {
    uint32_t n;
    WGraph g;
    int32_t state[2];
    uint8_t index;
    if (!GET(object, body ? 0x30u : 0u, state) || state[0] < 0
        || !w_graph(read, object, body, &g, &n) || (unsigned)state[0] >= n || state[1] < -1
        || state[1] >= (int32_t)n)
        return false;
    uint32_t authored;
    if (!GET(g.base, (body ? 256u : 96u) + 160u * (unsigned)state[0], authored)
        || (uint16_t)authored == UINT16_MAX)
        return false;
    WRow r = {.rows = (uint16_t)n,
              .state = (uint16_t)authored,
              .stamp = w_stamp(n, (unsigned)state[0], authored)};
    if (body) {
        if (!GET(object, 0x58, *pulse) || *pulse > 1 || !GET(object, 0x1c4, *value)
            || !(fabsf(*value) <= 100000.f))
            return false;
    } else {
        if (!GET(object, 0x88, index) || index != lane || !GET(object, 0x170, *entries)
            || !*entries)
            return false;
    }
    *pending = state[1];
    *result = r;
    return true;
}

/* Game thread only. Cache the *index* of a unique local table match,
   never a pointer to a row or permission to call AC6. Always recheck
   graph identity, row fingerprint, body eligibility and pending state.
   A shared graph can otherwise cost 640 KiB per animated actor per tick. */
typedef struct {
    uintptr_t base, head;
    WRow row;
    uint16_t ordinal;
    bool body;
} WChoice;

static WChoice w_choices[1024];

static inline int w_resolve(TandemRead read, uintptr_t obj, bool body, unsigned lane, WRow want) {
    WRow current;
    WGraph g, again;
    uint32_t entries, n, after;
    int32_t pending;
    float parameter;
    uint8_t pulse;
    if (!want.rows || !w_row_ok(want)
        || !w_row(read, obj, body, lane, &current, &entries, &parameter, &pending, &pulse)
        || pending != -1 || current.rows != want.rows || !w_graph(read, obj, body, &g, &n)
        || n != want.rows)
        return -1;

    /* Only the local table may select the request ordinal. Short chunked
       reads amortize Wine read cost and bound the game-thread stack. */
    enum { CHUNK = 128 };

    static unsigned char rows[CHUNK * 160];
    int found = -1;
    WChoice *hint =
        w_choices + (((g.head >> 8) ^ (g.base >> 6) ^ want.stamp) & (W_COUNT(w_choices) - 1u));
    if (hint->base == g.base && hint->head == g.head && hint->body == body && hint->ordinal < n
        && !memcmp(&hint->row, &want, sizeof(want))) {
        uint32_t authored;
        uint8_t restricted;
        unsigned offset = (body ? 256u : 96u) + 160u * hint->ordinal;
        if (!GET(g.base, offset, authored) || (uint16_t)authored != want.state
            || w_stamp(n, hint->ordinal, authored) != want.stamp
            || (body && (!GET(g.base, offset + 0x70, restricted) || (restricted & 1)))) {
            *hint = (WChoice){0};
            return -1;
        }
        found = hint->ordinal;
    }
    for (unsigned j = found < 0 ? 0 : n; j < n; j += CHUNK) {
        unsigned m = n - j > CHUNK ? CHUNK : n - j;
        if (!field(read, g.base, (body ? 256u : 96u) + 160u * j, rows, 160u * m))
            return -1;
        for (unsigned k = 0; k < m; k++) {
            uint32_t authored;
            memcpy(&authored, rows + 160u * k, 4);
            if ((uint16_t)authored != want.state || w_stamp(n, j + k, authored) != want.stamp)
                continue;
            if (found != -1 || (body && (rows[160u * k + 0x70] & 1)))
                return -1;
            found = (int)(j + k);
        }
    }
    if (found < 0 || !w_graph(read, obj, body, &again, &after) || after != n || again.base != g.base
        || again.head != g.head || !GET(obj, body ? 0x34u : 4u, pending) || pending != -1)
        return -1;
    *hint = (WChoice){g.base, g.head, want, (uint16_t)found, body};
    return found;
}

typedef struct {
    int32_t force;
    float remaining;
} WTerm;

typedef struct {
    uintptr_t first, end, limit;
} WSpan;

static inline bool w_terms(WSpan v) {
    return (!v.first && !v.end && !v.limit)
           || (valid(v.first) && valid(v.end) && valid(v.limit) && v.first <= v.end
               && v.end <= v.limit && !((v.end - v.first) % 8) && !((v.limit - v.first) % 8)
               && (v.limit - v.first) / 8 <= 2048);
}

static inline bool w_impact(TandemRead read, const WRef *ref, WImpact *out) {
    /* The normal gauge, not the death calculation's separate second gauge. */
    uintptr_t d = ref->damage;
    WTerm amounts[W_CHARGES];
    WSpan q, again;

    struct {
        int32_t normal;
        float residue;
        int32_t combined;
    } total;

    float time;
    uint32_t check;
    if (!GET(d, 0x128, total) || total.normal < 0
        || !(total.residue >= 0.f && total.residue < 8192.f) || !GET(d, 0x1bc, time)
        || !(fabsf(time) <= 3600.f) || !GET(d, 0xd0, q) || !w_terms(q)
        || (q.end - q.first) / 8 > W_CHARGES
        || (q.end != q.first && !field(read, q.first, 0, amounts, q.end - q.first))
        || !GET(d, 0xd0, again) || memcmp(&q, &again, sizeof(q)) || !GET(d, 0x130, check)
        || check != (uint32_t)total.combined)
        return false;
    WImpact item = {.count = (uint16_t)((q.end - q.first) / 8),
                    .time = time,
                    .key = out->key,
                    .lifetime = out->lifetime,
                    .maximum = out->maximum,
                    .residual = (uint16_t)total.residue};
    int sum = 0;
    for (unsigned j = 0; j < item.count; j++) {
        WTerm v = amounts[j];
        if (v.force <= 0 || v.force > 8191 || !(v.remaining >= 0.f && v.remaining <= 600.f))
            return false;
        item.entries[j] = (WCharge){(uint16_t)v.force, (uint16_t)(v.remaining * 100.f)};
        sum += v.force;
    }
    if (total.normal != sum || total.combined < sum || total.combined - sum < (int)item.residual
        || total.combined - sum > (int)item.residual + 1)
        return false;
    /* The native residual rounds; truncation can deliver a meter exactly
       one point below its reaction. Keep the verified combined total. */
    item.residual = (uint16_t)(total.combined - sum);
    item.total = (uint32_t)total.combined;
    *out = item;
    return w_impact_ok(out);
}

static inline bool w_restore_impact(const Campaign *campaign, const WEngine *api, uintptr_t damage,
                                    const WImpact *p) {
    /* Feed the original writer a local, zeroed projection. It consumes the
       incremental queue; it must never be run on the pilot's live module.
       Only the writer's bounded output reaches the stock receiver. */
    TandemRead read = campaign->read;
    WSpan q, history;
    uintptr_t globals, repo;
    uint8_t locked;
    if (!w_impact_ok(p) || !GET(damage, 0x135, locked) || locked != !!p->reaction
        || !GET(damage, 0xd0, q) || !w_terms(q) || !GET(damage, 0xf0, history) || !w_terms(history)
        || !GET(campaign->image, 0x4e25d60, globals) || !valid(globals)
        || !GET(campaign->image, 0x4e27300, repo) || !valid(repo))
        return false;
    uintptr_t system = api->settings(globals, 3);
    float life;
    if (!GET(system, 0x198, life) || !(life > 0 && life <= 600.f))
        return false;
    WTerm terms[W_CHARGES] = {0};
    unsigned max_time = (unsigned)(life * 100.f);
    if (!max_time)
        return false;
    for (unsigned j = 0; j < p->count; j++) {
        unsigned cs = p->entries[j].centiseconds;
        if (cs > max_time)
            return false;
        terms[j] = (WTerm){p->entries[j].force, ((float)cs + .125f) * .01f};
    }
    /* Refuse malformed local allocator state rather than inventing
       capacity. The receiver is allowed to grow its own vectors. */
    uintptr_t allocator;
    if (p->count
        && (!GET(damage, 0xc8, allocator) || !valid(allocator) || !GET(damage, 0xe8, allocator)
            || !valid(allocator)))
        return false;
    _Alignas(16) unsigned char source[0x200] = {0}, bytes[0x88] = {0};
    const uintptr_t v[] = {(uintptr_t)terms, (uintptr_t)(terms + p->count),
                           (uintptr_t)(terms + W_CHARGES)};
    float residual = (float)p->residual;
    memcpy(source + 0xd0, v, sizeof(v));
    memcpy(source + 0x12c, &residual, sizeof(float));
    memcpy(source + 0x1bc, &p->time, sizeof(float));
    uint32_t used = 0;
    if (!api->encode(source, 0, bytes, (uint64_t)sizeof(bytes), &used) || used < 6
        || used > sizeof(bytes))
        return false;
    uint32_t old;
    if (!GET(damage, 0x130, old) || !GET(damage, 0x135, locked) || locked != !!p->reaction)
        return false;
    api->decode(damage, bytes, used);
    uint32_t actual;
    return GET(damage, 0x130, actual) && actual == p->total && GET(damage, 0x135, locked)
           && locked == !!p->reaction;
}
#endif
