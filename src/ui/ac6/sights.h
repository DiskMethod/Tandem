#ifndef TANDEM_AC6_SIGHTS_H
#define TANDEM_AC6_SIGHTS_H

/* Targeting pips describe local weapon state, not a partner's position. Keep them distinct from
 * mission markers and named HUD fade groups. */
enum {
    SIGHT_POOL = 0x3928,
    SIGHT_COUNT = SIGHT_POOL + 0x308,
    SIGHT_FORMAT = 0x39ac050,
    MULTI_POOL = 0x3c38,
    MULTI_FORMAT = 0x39ac068,
    AUTO_BODY = 0x4490,
    AUTO_NAME = 0x39ac0b0
};

typedef struct {
    uintptr_t view, root, controls, clip[HUD_LIMIT], id[HUD_LIMIT];
    unsigned count, changed;
} AcSights;

typedef struct {
    AcSights prior, names;
    uint64_t retry;
    bool identified;
} AcSightCache;

static AcSightCache sight_points, sight_missiles, sight_automatic;
static bool sight_ready;

static bool sight_names(AcSightCache *cache, const AcSights *s, unsigned name) {
    const AcSights *old = &cache->names;
    if (s->view == old->view && s->root == old->root && s->controls == old->controls
        && s->count == old->count && !memcmp(s->clip, old->clip, sizeof s->clip)
        && !memcmp(s->id, old->id, sizeof s->id)
        && (cache->identified || game.clock() < cache->retry))
        return cache->identified;
    cache->names = *s;
    cache->identified = false;
    cache->retry = game.clock() + 500;
    uint32_t known = 0;
    int limit = name == AUTO_NAME ? 0 : HUD_LIMIT;
    for (int number = 0; number <= limit; number++) {
        AcWidget handle = {0};
        uintptr_t id = 0, ref = (uintptr_t)&handle;
        AcWidget *w =
            widgets.child(s->view + FE_ROOT, &handle, (const char *)(game.base + name), number);
        bool found = w == &handle && widgets.valid(ref) && native_clip(ref, &id);
        widgets.clear(ref + 0x28);
        widgets.done(ref);
        if (!found)
            continue;
        for (unsigned i = 0; i < s->count; i++)
            if (s->id[i] == id) {
                if (known & (1u << i))
                    return false;
                known |= 1u << i;
            }
    }
    cache->identified = known == (UINT32_MAX >> (HUD_LIMIT - s->count));
    return cache->identified;
}

static void sight_visit(uintptr_t view, bool restore, AcSightCache *cache, unsigned pool,
                        unsigned name) {
    TandemRead read = game.read;
    const AcSights *prior = &cache->prior;
    bool single = pool == AUTO_BODY;
    AcSights s = {.view = view};
    AcHudSlot slots[HUD_LIMIT];
    uint64_t count = 1;
    if (!sight_ready || (restore && !prior->changed) || !matches(view, 0, game.base + HUD_VIEW)
        || !matches(view, 16, game.base + 0x39b1768) || !native_clip(view + FE_ROOT, &s.root)
        || !GET(view, HUD_CONTROLS, s.controls) || !valid(s.controls))
        return;
    if (single)
        slots[0].clip = s.controls + AUTO_BODY;
    else if (!GET(s.controls, pool + 0x308, count) || !count || count > HUD_LIMIT
             || !field(read, s.controls, pool, slots, count * sizeof *slots))
        return;
    s.count = (unsigned)count;
    if (restore && (view != prior->view || s.root != prior->root || s.controls != prior->controls))
        return;
    for (unsigned i = 0; i < s.count; i++) {
        s.clip[i] = slots[i].clip;
        if (!valid(s.clip[i]) || !native_clip(s.clip[i] + 8, &s.id[i])) {
            if (restore)
                continue;
            return;
        }
        if (!restore) {
            if (s.id[i] == s.root)
                return;
            for (unsigned j = 0; j < i; j++)
                if (s.id[j] == s.id[i])
                    return;
        }
    }
    if ((!restore && !sight_names(cache, &s, name)) || !matches(view, HUD_CONTROLS, s.controls)
        || !matches(view + FE_ROOT, 0x50, s.root)
        || (!single && !matches(s.controls, pool + 0x308, count)))
        return;
    for (unsigned i = 0; i < s.count; i++) {
        unsigned bit = 1u << i;
        if (!s.id[i]
            || (restore
                && (!(prior->changed & bit) || prior->clip[i] != s.clip[i]
                    || prior->id[i] != s.id[i])))
            continue;
        uintptr_t clip = s.clip[i] + 8;
        if ((!single && !matches(s.controls, pool + i * sizeof *slots, s.clip[i]))
            || !matches(clip, 0x50, s.id[i]))
            continue;
        if (watch_ops.visible(clip) == !restore) {
            watch_ops.display(clip, restore);
            s.changed |= bit;
        }
    }
    if (!restore)
        cache->prior = s;
}
#endif
