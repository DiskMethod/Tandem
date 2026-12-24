#ifndef TANDEM_PILOT_STOCK_H
#define TANDEM_PILOT_STOCK_H
#include "runtime/context.h"
#include <string.h>

/* Count repair kits in occupied slots of the local pilot's current bag. The HUD uses the same goods
 * entry. Never infer ownership from a displayed value alone. */
enum { REPAIR_KEY = 0x40000019, STOCK_BUCKETS = 2017, STOCK_MAX = 4096 };

typedef struct {
    uint32_t key, link;
} StockLink;

typedef struct {
    uint32_t key, serial, amount, flags;
} StockRow;

static inline bool stock_same(TandemRead read, uintptr_t what, unsigned field_at,
                              uintptr_t expected) {
    uintptr_t value;
    return GET(what, field_at, value) && value == expected;
}

static inline bool stock_count(TandemRead read, uintptr_t bag, uint32_t key, unsigned *n) {
    uint32_t total, last, split;
    uintptr_t buckets, entries;
    int16_t head;
    unsigned bin = 2 * (key % STOCK_BUCKETS);
    if (!GET(bag, 8, total) || !total || total > STOCK_MAX || !GET(bag, 0x1c, split)
        || split > total || !GET(bag, 0x70, last) || (last >= total && last != UINT32_MAX)
        || !GET(bag, 0x50, buckets) || !GET(bag, 0x60, entries) || !valid(entries)
        || !GET(buckets, bin, head))
        return false;
    int cursor = head;
    *n = 0;
    for (unsigned limit = 0; cursor >= 0; limit++) {
        StockLink a;
        if (limit >= 64 || cursor >= STOCK_MAX || !GET(entries, 8 * (unsigned)cursor, a))
            return false;
        if (a.key == key) {
            unsigned pos = a.link & 4095;
            if (pos >= total || pos > last || last == UINT32_MAX)
                return false;
            unsigned ptr = pos < split ? 0x40 : 0x30;
            uintptr_t span;
            StockRow item;
            if (!GET(bag, ptr, span) || !valid(span))
                return false;
            if (pos >= split)
                pos -= split;
            if (!GET(span, 16 * pos, item) || (item.key >> 28) != (key >> 28)
                || (item.key & 0xfffffff) == 0xfffffff || item.amount > 99)
                return false;
            if (!stock_same(read, bag, ptr, span)
                || !stock_same(read, entries, cursor * 8, a.key | ((uint64_t)a.link << 32)))
                return false;
            *n = item.amount;
            break;
        }
        cursor = (int)((a.link >> 12) & 4095) - 1;
    }
    int16_t check;
    return GET(buckets, bin, check) && check == head && stock_same(read, bag, 0x50, buckets)
           && stock_same(read, bag, 0x60, entries);
}

static inline unsigned repair_indicator(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t actor = campaign->self->actor, mods, kits, profile;
    unsigned a, b;
    if (!campaign->engine || !campaign->world
        || !stock_same(read, campaign->self->manager, 0xa5a0, actor)
        || !stock_same(read, actor, 0, campaign->image + AC6_PLAYER_TYPE)
        || !GET(actor, 0x320, mods) || !GET(mods, 0x240, kits) || !stock_same(read, kits, 8, actor)
        || !GET(actor, 0x4700, profile) || !valid(profile)
        || !stock_count(read, profile + 0x600, REPAIR_KEY, &a)
        || !stock_count(read, profile + 0x600, REPAIR_KEY, &b) || a != b
        || !stock_same(read, actor, 0x4700, profile)
        || !stock_same(read, campaign->self->manager, 0xa5a0, actor))
        return 0;
    return 1 + a;
}
#endif
