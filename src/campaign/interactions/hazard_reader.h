#ifndef TANDEM_HAZARD_READER_H
#define TANDEM_HAZARD_READER_H

/* Original 4:1006 character contact (including zero-power contacts),
   not an HP threshold. Map, producer, slot, direction and variant
   identify one authored alert. No attack power or remote actor id. */
typedef struct {
    uint64_t tx;
    uint32_t local, remote, accepted, returned, ack, offered, answered, rx, seq;
} TripWork;

enum { TRIP_PACKET = 65, TRIP_TABLE = 0x3875e98, TRIP_EVAL = 0xa801b0 };

#include "content/tables/campaign/ownership_routes.h"

enum { TRIP_MAPS = sizeof trip_spans / sizeof *trip_spans };

static unsigned trip_span(const Area *area) {
    if (area)
        for (unsigned i = 0; i < TRIP_MAPS; i++)
            if (trip_spans[i].map == area->mst)
                return i;
    return TRIP_MAPS;
}

static inline unsigned trip_count(const Area *area) {
    unsigned j = trip_span(area);
    return j < TRIP_MAPS ? trip_spans[j].count : 0;
}

static int trip_index(const Area *area, uint32_t event, unsigned slot, uint32_t subject,
                      int group) {
    unsigned j = trip_span(area);
    if (j >= TRIP_MAPS)
        return -1;
    for (unsigned k = 0; k < trip_spans[j].count; k++) {
        unsigned i = trip_spans[j].start + k;
        if (trip_sites[i].event == event && trip_sites[i].slot == slot
            && trip_sites[i].subject == subject && (group == -1 || group == trip_sites[i].group))
            return (int)k;
    }
    return -1;
}

static void trip_observe(uintptr_t node, uintptr_t event, uintptr_t caller) {
    uint64_t token;
    if ((caller != MOMENT_FIRST && caller != MOMENT_POLL) || !bridge_alive(&token))
        return;
    const Area *area = bridge_area(token);
    TandemRead read = atomic_load(&bridge.read);
    uint32_t raw, map;
    uint16_t slot;
    if (!trip_count(area) || !read || !node || !is_node(node, TRIP_TABLE)
        || (node_u8(node, 0x24) & 1) || !GET(event, 0x88, map) || !map_key(area, map)
        || !GET(event, 0x28, raw) || !GET(event, 0x2c, slot) || slot > 255
        || node_u32(node, 0x28) != 20000 || node_u32(node, 0x2c)
        || (node_u32(node, 0x30) & 0xffffu) != 0xffffu || node_u32(node, 0x38)
        || (node_u32(node, 0x3c) & 0xffffu) != 0xffffu || node_u8(node, 0x40)
        || node_u8(node, 0x41) != 1)
        return;
    /* Initial evaluation precedes installation of the condition group.
       Subsequent calls must belong to the exact compiled group. */
    int group = caller == MOMENT_FIRST ? -1 : node_u8(node, 0x19);
    int i =
        trip_index(area, local_id(area, raw), slot, local_id(area, node_u32(node, 0x34)), group);
    if (i < 0 || i >= TRIP_SITES || atomic_load(&bridge.active) != token)
        return;
    TripWatch *v = bridge.trips + i;
    atomic_store(&v->seen, token);
    volatile uint8_t *success = (volatile uint8_t *)(node + 0x18);
    if (*success & 1u) {
        /* A natural trigger wins. Do not re-emit our partner's replay. */
        if (atomic_exchange(&v->returned, token) != token)
            atomic_store(&v->local, token);
        return;
    }
    if (atomic_load(&v->permit) == token && atomic_load(&bridge.active) == token
        && atomic_exchange(&v->returned, token) != token)
        *success |= 1;
    /* AC6 still has to check all the other local conditions (including
       the watcher's own AI state). No direct group/target/flag write. */
}

static void trip_sensor(uintptr_t node, uintptr_t time, uintptr_t event) {
    uintptr_t image = atomic_load(&bridge.image), caller = STORY_CALLER - image;
    ((StorySensor)(image + TRIP_EVAL))(node, time, event);
    trip_observe(node, event, caller);
}
#endif
