#ifndef TANDEM_AUTHORED_PLACEMENT_H
#define TANDEM_AUTHORED_PLACEMENT_H
#include "game/parts.h"

/* Some maps reuse a name on many different bodies, or use text instead
   of cNNNN_NNNN. A label alone cannot distinguish those bodies. Keep the
   full label fingerprint and the authored part index as separate checks.
   'number' is a local lookup token, never a value written into AC6. */
typedef struct {
    uint16_t index, part;
    uint32_t number, definition;
    uint64_t label;
} TDLabel;

#if TD_GAMEPLAY == 1
#include "content/overhauls/armoury/labels.inc"
#elif TD_GAMEPLAY == 2
#include "content/overhauls/inferno/labels.inc"
#endif

static inline const TDLabel *w_custom_label(unsigned i) {
#if TD_GAMEPLAY
    unsigned lo = 0, hi = W_COUNT(td_labels);
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (td_labels[mid].index < i)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < W_COUNT(td_labels) && td_labels[lo].index == i ? td_labels + lo : NULL;
#else
    (void)i;
    return NULL;
#endif
}

static inline bool w_full_label(TandemRead read, uintptr_t data, uint64_t expected) {
    uint16_t units[64];
    uintptr_t text, again;
    uint64_t size[2], check[2];
    if (!GET(data, 0x2d0 + 0x98, size) || !size[0] || size[0] >= W_COUNT(units) || size[1] < size[0]
        || size[1] > 1024 || !GET(data, 0x2d0 + 0x88, text)
        || !field(read, text, 0, units, (size[0] + 1) * sizeof(*units)) || units[size[0]]
        || !GET(data, 0x2d0 + 0x88, again) || again != text || !GET(data, 0x2d0 + 0x98, check)
        || memcmp(size, check, sizeof size))
        return false;
    uint64_t tag = UINT64_C(14695981039346656037);
    for (unsigned j = 0; j < size[0]; j++) {
        if (!units[j])
            return false;
        tag = w_mix(w_mix(tag, units[j] & 255u), units[j] >> 8);
    }
    return tag == expected;
}

static inline bool w_authored_label(TandemRead read, const WArea *area, const TDLabel *row,
                                    WRef *ref) {
    const WMap *map = w_maps + area->map;
    Ac6Origin source;
    if (ref->ac || map->first + ref->index != row->index
        || !w_full_label(read, ref->data, row->label)
        || !ac6_placement_source(read, area->area.bucket, map->count, ref->index, ref->slot,
                                 ref->actor, ref->handle, &source)
        || source.ordinal != ref->index || source.part != row->part)
        return false;
    /* A missing AI assignment can be supplied by a live event. It is not
       part of the placement identity. Only accept this distinction when
       the local source and the compiled placement both attest to it. */
    if (ref->kind != UINT32_MAX
        && w_key(map->map, ref->index, row->number, UINT32_MAX) == w_slots[row->index]) {
        uintptr_t part, raw, again;
        uint32_t authored;
        if (!GET(ref->data, 0x28, part) || !GET(part, 0x68, raw) || !GET(raw, 8, authored)
            || authored != UINT32_MAX || !GET(ref->data, 0x28, again) || again != part
            || !GET(part, 0x68, again) || again != raw)
            return false;
        ref->kind = authored;
    }
    return true;
}
#endif
