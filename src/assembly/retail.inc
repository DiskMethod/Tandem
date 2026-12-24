/* Local ABI only. None of these functions or pointers is selected by the
   network. bind_native is called on the proven update thread only. */
typedef uint32_t *(*MakeHandle)(uintptr_t, uint32_t *, const uint32_t *);
typedef void (*ReleaseHandle)(uint32_t *);
typedef void (*EquipSlot)(uintptr_t, uint32_t, const uint32_t *, int32_t, int32_t, uint8_t,
                          uint8_t);
typedef uint32_t *(*ReadSlot)(uintptr_t, uint32_t *, uint32_t);
typedef void (*Tune)(uintptr_t, uint8_t, int32_t);
typedef void *(*OpenReader)(void *, const void *, size_t, uint32_t);
typedef void (*CloseReader)(void *);
typedef uint8_t (*Restore)(uintptr_t, void *);
typedef void *(*TextInit)(void *);
typedef void *(*TextSet)(void *, const uint16_t *, size_t);
typedef void *(*TextCopy)(void *, const void *);
typedef void (*TextFree)(void *);
typedef void (*SelectSlot)(uintptr_t, uint32_t, uint32_t);
typedef uint8_t (*NextSlot)(uintptr_t, uint8_t);
typedef void (*SwitchSlot)(uintptr_t, uint8_t);
typedef void (*ReadEnergy)(uintptr_t, const float *, size_t);
typedef void (*SetCoreEffect)(uintptr_t, int32_t, uintptr_t);
typedef void (*SetBankPending)(uintptr_t);

typedef struct {
    MakeHandle make;
    ReleaseHandle release;
    EquipSlot equip;
    ReadSlot current;
    Tune tune;
    OpenReader open;
    CloseReader close;
    Restore placements, book, emblem;
    TextInit init;
    TextSet set;
    TextCopy copy;
    TextFree free;
    SelectSlot select;
    NextSlot next;
    SwitchSlot change;
    ReadEnergy pa, stay;
    SetCoreEffect core;
    SetBankPending bank;
} Native;

enum {
    SIG_MAKE,
    SIG_RELEASE,
    SIG_EQUIP,
    SIG_CURRENT,
    SIG_TUNE,
    SIG_OPEN,
    SIG_CLOSE,
    SIG_PLACEMENTS,
    SIG_BOOK,
    SIG_EMBLEM,
    SIG_INIT,
    SIG_SET,
    SIG_COPY,
    SIG_FREE,
    SIG_SELECT,
    SIG_NEXT,
    SIG_CHANGE,
    SIG_PA,
    SIG_STAY,
    SIG_CORE,
    SIG_BANK
};

static const struct {
    uint32_t rva;
    uint64_t a, b;
} signatures[] = {
    {0x0b86700, UINT64_C(0x8348531024548948), UINT64_C(0xfe282444c74830ec)},
    {0x0b9ca30, UINT64_C(0xc74830ec83485340), UINT64_C(0x48fffffffe202444)},
    {0x046ea50, UINT64_C(0x5741564157565540), UINT64_C(0xec8148e1246c8d48)},
    {0x046c9d0, UINT64_C(0x8d4120ec83485340), UINT64_C(0x05f883da8b48f440)},
    {0x048ac00, UINT64_C(0x74894808245c8948), UINT64_C(0x4830ec8348571024)},
    {0x04984f0, UINT64_C(0x83485708244c8948), UINT64_C(0xfe202444c74830ec)},
    {0x04985b0, UINT64_C(0x834820ec83485340), UINT64_C(0x481374d98b480039)},
    {0x044ddf0, UINT64_C(0x197b8005ff2241e9), UINT64_C(0x0000000000000000)}, /* ASLR after +8 */
    {0x0465e10, UINT64_C(0x8a8d48001bde8ee9), UINT64_C(0x8d4c544100000030)},
    {0x044a6c0, UINT64_C(0x01b841057eb363e9), UINT64_C(0x6bf2158d48000000)},
    {0x042d4a0, UINT64_C(0x83485708244c8948), UINT64_C(0xfe202444c74830ec)},
    {0x02479d0, UINT64_C(0x6c894810245c8948), UINT64_C(0x4920ec8348561824)},
    {0x044d830, UINT64_C(0x74894808245c8948), UINT64_C(0x4118247c89481024)},
    {0x042d520, UINT64_C(0x83485308244c8948), UINT64_C(0xfe202444c74830ec)},
    {0x093a430, UINT64_C(0xc26348087705fa83), UINT64_C(0x41ccc30481448944)},
    {0x090a7f0, UINT64_C(0x74894808245c8948), UINT64_C(0x4820ec8348571024)},
    {0x0907890, UINT64_C(0x5541544157c48b48), UINT64_C(0x50ec834857415641)},
    {0x08a0f00, UINT64_C(0x0000c0ec81485340), UINT64_C(0xfffe582444c74800)},
    {0x08a6fb0, UINT64_C(0x0000c0ec81485340), UINT64_C(0xfffe582444c74800)},
    {0x0744120, UINT64_C(0x6c894808245c8948), UINT64_C(0x5718247489481024)},
    {0x0905220, UINT64_C(0x010000026f81c766), UINT64_C(0x90c328c48348c301)}};
#ifdef ASSEMBLY_TEST
static Native simulated;
static bool test_writable(uintptr_t, size_t);
#endif

static bool writable_data(uintptr_t p, size_t n) {
    if (!valid(p) || !n || !valid(p + n - 1))
        return false;
#ifdef ASSEMBLY_TEST
    return test_writable(p, n);
#elif defined(_WIN32)
    MEMORY_BASIC_INFORMATION region;
    return VirtualQuery((const void *)p, &region, sizeof(region)) == sizeof(region)
           && region.State == MEM_COMMIT && region.Protect == PAGE_READWRITE
           && p + n <= (uintptr_t)region.BaseAddress + region.RegionSize;
#else
    return false;
#endif
}

static bool bind_native(const Campaign *c, Native *api) {
    TandemRead read = c->read;
    if (!read || !c->engine || !valid(c->image))
        return false;
#if defined(_WIN32) && !defined(ASSEMBLY_TEST)
    if (c->image != (uintptr_t)GetModuleHandleW(NULL))
        return false;
#endif
    for (unsigned i = 0; i < LENGTH(signatures); ++i) {
        uint64_t v[2];
        if (!GET(c->image, signatures[i].rva, v) || v[0] != signatures[i].a
            || (signatures[i].b && v[1] != signatures[i].b))
            return false;
    }
#ifdef ASSEMBLY_TEST
    *api = simulated;
#elif defined(_WIN32)
#define ENTRY(type, id) ((type)(c->image + signatures[SIG_##id].rva))
    *api = (Native){ENTRY(MakeHandle, MAKE),    ENTRY(ReleaseHandle, RELEASE),
                    ENTRY(EquipSlot, EQUIP),    ENTRY(ReadSlot, CURRENT),
                    ENTRY(Tune, TUNE),          ENTRY(OpenReader, OPEN),
                    ENTRY(CloseReader, CLOSE),  ENTRY(Restore, PLACEMENTS),
                    ENTRY(Restore, BOOK),       ENTRY(Restore, EMBLEM),
                    ENTRY(TextInit, INIT),      ENTRY(TextSet, SET),
                    ENTRY(TextCopy, COPY),      ENTRY(TextFree, FREE),
                    ENTRY(SelectSlot, SELECT),  ENTRY(NextSlot, NEXT),
                    ENTRY(SwitchSlot, CHANGE),  ENTRY(ReadEnergy, PA),
                    ENTRY(ReadEnergy, STAY),    ENTRY(SetCoreEffect, CORE),
                    ENTRY(SetBankPending, BANK)};
#undef ENTRY
#else
    (void)api;
    return false;
#endif
    return true;
}

typedef struct {
    uintptr_t p;
    size_t bytes;
} Span;

static bool independent(const GuestSeat *seat, const ArtRefs *local, const ArtRefs *other) {
    Span spans[2 * (6 + GROUPS)];
    unsigned count = 0;
    for (unsigned side = 0; side < 2; ++side) {
        const ArtRefs *r = side ? other : local;
        spans[count++] = (Span){side ? seat->slot : seat->primary, GUEST_STRIDE};
        spans[count++] = (Span){r->emblem, 0x20};
        spans[count++] = (Span){r->decals, 0xa8};
        spans[count++] = (Span){r->os, 0x54};
        spans[count++] = (Span){r->book, 0x28};
        spans[count++] = (Span){r->head, 0x30};
        for (unsigned k = 0; k < GROUPS; ++k)
            spans[count++] = (Span){r->group[k], 0x158};
    }
    for (unsigned i = 0; i < count; ++i) {
        Span a = spans[i];
        if (!valid(a.p) || !valid(a.p + a.bytes - 1)
            || (i >= count / 2 && !writable_data(a.p, a.bytes)))
            return false;
        for (unsigned j = 0; j < i; ++j) {
            Span b = spans[j];
            if (a.p < b.p + b.bytes && b.p < a.p + a.bytes)
                return false;
        }
    }
    return true;
}

typedef struct {
    const Campaign *c;
    const GuestSeat *p;
    uintptr_t items;
    uint32_t number;
    ArtRefs local, other;
    Native api;
} Work;

static bool vacant(const Work *w) {
    const Campaign *campaign = w->c;
    const GuestSeat *seat = w->p;
    TandemRead read = campaign->read;
    uintptr_t rows, actors[17], ac;
    uint32_t number, count;
    uint8_t flag, local, eq;
    if (!campaign->engine || !campaign->synced || campaign->guest || !primary(campaign, &ac)
        || ac != seat->primary || seat->actor != campaign->self->actor
        || seat->manager != campaign->self->manager || seat->world != campaign->self->world
        || seat->index >= 16 || seat->slot != seat->base + seat->index * GUEST_STRIDE
        || ac == seat->slot || !points_to(read, campaign->image, AC6_PROFILES_RVA, seat->owner)
        || !points_to(read, seat->owner, 0x10, seat->base)
        || !points_to(read, seat->owner, 0x18, seat->flags) || !GET(seat->flags, seat->index, flag)
        || flag != 1 || !points_to(read, seat->slot, 0, campaign->image + GUEST_PROFILE)
        || !points_to(read, seat->slot, EQUIP, campaign->image + EQUIP_TYPE)
        || !points_to(read, seat->slot, EQ_OWNER, seat->slot) || !GET(seat->slot, EQ_LOCAL, eq)
        || eq || !GET(seat->slot, LOCAL, local) || local || !GET(seat->slot, 8, number)
        || number != w->number || !points_to(read, campaign->image, 0x4e14008, w->items)
        || !points_to(read, seat->manager, 0x6538, campaign->image + AC6_PLAYER_BUCKET_TYPE)
        || !GET(seat->manager, 0x6548, count) || count != 9
        || !pointer(read, seat->manager, 0x6550, &rows) || !points_to(read, seat->actor, 0x10, rows)
        || !GET(rows, 0, actors) || actors[0] != seat->actor)
        return false;
    for (unsigned i = 1; i < 9; ++i)
        if (actors[2 * i])
            return false;
    return true;
}

static bool retained(const Work *w) {
    ArtRefs r;
    return vacant(w) && references(w->c, w->p->slot, &r) && !memcmp(&r, &w->other, sizeof(r))
           && references(w->c, w->p->primary, &r) && !memcmp(&r, &w->local, sizeof(r));
}

static bool prepare(Work *w) {
    const GuestSeat *seat = w->p;
    const Campaign *campaign = w->c;
    TandemRead read = campaign->read;
    int32_t parts[PARTS];
    uint8_t levels[LEVELS];
    return bind_native(campaign, &w->api) && pointer(read, campaign->image, 0x4e14008, &w->items)
           && GET(seat->slot, 8, w->number) && (w->number == UINT32_MAX || w->number == 1)
           && vacant(w)
           && guest_recheck_seat(campaign->image, read, campaign->self, seat, w->number)
           && references(campaign, seat->primary, &w->local)
           && references(campaign, seat->slot, &w->other) && independent(seat, &w->local, &w->other)
           && get_parts(read, seat->primary, parts)
           && !memcmp(parts, pair.local.part, sizeof(parts))
           && get_levels(read, w->local.os, levels)
           && !memcmp(levels, pair.local.os, sizeof(levels));
}

/* Resolve the category as well as the item. A bare model ID cannot distinguish two equipment
 * objects. */
static uint32_t packed(unsigned slot, int32_t id) {
    if (id < 0)
        return UINT32_MAX;
    uint32_t kind = slot == 23 ? 6u : slot == 24 ? 5u : slot == 25 ? 7u : slot >= 18 ? 1u : 0u;
    return (kind << 28) | (uint32_t)id;
}

static bool apply_parts(Work *w, const Build *build) {
    int32_t id[52];
    for (unsigned i = 0; i < LENGTH(id); ++i)
        id[i] = -1;
    for (unsigned i = 0; i < PARTS; ++i)
        id[slots[i]] = build->part[i];
    const Native *api = &w->api;
    uintptr_t guest = w->p->slot;
    TandemRead read = w->c->read;
    /* A reused profile may still select the previous weapon bay. Reset all six selectors before
     * reassembly. */
    for (unsigned i = 0; i < 6; ++i)
        api->select(guest + 0x408, i, 0);
    if (!vacant(w))
        return false;
    for (unsigned slot = 0; slot < LENGTH(id); ++slot) {
        uint32_t key = packed(slot, id[slot]), handle = UINT32_MAX;
        if (id[slot] >= 0) {
            uint32_t *made = api->make(w->items, &handle, &key);
            if (made != &handle || handle == UINT32_MAX || !vacant(w)) {
                if (made == &handle)
                    api->release(&handle);
                return false;
            }
        }
        /* All 52 empty slots share the empty handle and index -1. Do not insert an item into either
         * inventory. */
        api->equip(guest + EQUIP, slot, &handle, -1, 0, 1, 1);
        if (id[slot] >= 0)
            api->release(&handle);
        if (!vacant(w))
            return false;
    }
    int32_t physical[52], index[52];
    if (!GET(guest, PHYSICAL, physical) || !GET(guest, INDICES, index))
        return false;
    for (unsigned i = 0; i < LENGTH(id); ++i) {
        if (physical[i] != id[i] || index[i] != -1)
            return false;
    }
    /* Independent readback via dynamic handle -> native packed item.
       A plausible raw ID alone is not a success condition. */
    for (unsigned i = 0; i < PARTS; ++i) {
        unsigned slot = slots[i];
        uint32_t key = 0, expect = packed(slot, id[slot]);
        if (api->current(guest + EQUIP, &key, slot) != &key || !vacant(w))
            return false;
        if (expect == UINT32_MAX ? (key & 0xfffffff) != 0xfffffff : key != expect)
            return false;
    }
    return retained(w);
}

static bool apply_levels(Work *w, const Build *build) {
    for (unsigned i = 0; i < LEVELS; ++i) {
        w->api.tune(w->other.os, (uint8_t)i, build->os[i]);
        if (!vacant(w) || !points_to(w->c->read, w->p->slot, TUNING, w->other.os))
            return false;
    }
    uint8_t check[LEVELS];
    return get_levels(w->c->read, w->other.os, check) && !memcmp(check, build->os, sizeof(check));
}

static bool apply_names(Work *w, const Build *build) {
    /* Pilot names have room for 18 UTF-16 code units plus NUL. Use AC6's local string lifecycle for
     * the AC name, without requesting a platform lookup. */
    _Alignas(16) uint8_t name[64] = {0};
    size_t units = 0;
    while (units < NAME_UNITS && build->ac[units])
        ++units;
    if (units == NAME_UNITS || !retained(w) || w->api.init(name) != name)
        return false;
    memset(name, 0, 8); /* own the dynamic string, not a borrowed literal */
    bool ok = w->api.set(name + 8, build->ac, units) == name + 8 && retained(w);
    void *dst = (void *)(w->p->slot + AC_NAME);
    if (ok)
        ok = w->api.copy(dst, name) == dst;
    w->api.free(name);
    if (!ok || !retained(w))
        return false;
    memcpy((void *)(w->p->slot + CALLSIGN), build->pilot, sizeof(build->pilot));
    return true;
}
