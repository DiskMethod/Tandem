#ifndef TANDEM_PILOT_PHRASE_H
#define TANDEM_PILOT_PHRASE_H

/* Range and lock must describe the same pilot. Combine only complete local answers, never
 * individual leaves from different machines. Missing or empty lists are not positive evidence. */
static uintptr_t phrase_head(TandemRead read, uintptr_t event, unsigned id) {
    uintptr_t p;
    if (!GET(event, 0x38, p))
        return 0;
    for (unsigned n = 0; p && n < 32; n++) {
        uintptr_t row[3];
        if (!GET(p, 0, row))
            return 0;
        if ((uint8_t)row[0] == id)
            return row[1];
        p = row[2];
    }
    return 0;
}

/* +18 result bit; +19 signed group byte; +24 bit 0 overrides the
   result even if +18 says otherwise. No default-positive shortcuts. */
static bool phrase_leaf(TandemRead read, const Area *area, const PilotPhrase *p, unsigned group,
                        uintptr_t *addr, unsigned *index, bool *success) {
    uintptr_t node = *addr, vt, image = atomic_load(&bridge.image);
    uint8_t value, parent, flags;
    if (!GET(node, 0, vt) || !GET(node, 8, *addr) || !GET(node, 0x18, value)
        || !GET(node, 0x19, parent) || parent != group || !GET(node, 0x24, flags) || (flags & 1))
        return false;
    *success = (value & 1) != 0;
    const InputRule *first = sensors + area->input + p->first;
    uint32_t raw, pilot;
    uint8_t test, variant;
    if (vt == image + 0x3877028) { /* reference to the OR of lock alternatives */
        if (!p->either || group != p->group || !GET(node, 0x28, variant) || variant
            || !GET(node, 0x29, test) || test != 1 || !GET(node, 0x2c, raw)
            || raw != (uint32_t)(int32_t)(int8_t)p->either)
            return false;
        *index = p->count;
        return true;
    }
    if (vt == image + 0x3879f00) {
        if (group != (p->either ? p->either : p->group) || !GET(node, 0x28, raw)
            || !GET(node, 0x34, pilot) || !GET(node, 0x40, test))
            return false;
        for (unsigned j = 1; j < p->count; j++) {
            const InputRule *rule = first + j;
            if (raw == story_map_base(area) + rule->object && pilot == (rule->test / 4) * 10000u
                && test == rule->test % 4) {
                *index = j;
                return true;
            }
        }
        return false;
    }
    bool region = first->kind == REGION;
    unsigned offset = region ? 0x44 : 0x48;
    uint32_t count, range;
    if (group != p->group || vt != image + (region ? 0x387bf20 : 0x3877540)
        || !GET(node, 0x28, variant) || variant || !GET(node, 0x29, test) || test != 1
        || !GET(node, 0x2c, pilot) || pilot != first->test * 10000u || !GET(node, 0x38, raw)
        || raw != story_map_base(area) + first->object || !GET(node, offset, count)
        || count != 0x3f800000 || !GET(node, offset + 4, variant) || variant
        || (!region && (!GET(node, 0x44, range) || range != first->threshold)))
        return false;
    *index = 0;
    return true;
}

static bool phrase_members(TandemRead read, const Area *area, const PilotPhrase *p, uintptr_t event,
                           bool original, unsigned *choice) {
    unsigned seen = 0, positive = 0;
    for (unsigned n = 0; n < (p->either ? 2u : 1u); n++) {
        unsigned id = n ? p->either : p->group;
        uintptr_t node = phrase_head(read, event, id);
        for (unsigned k = 0; k < (n ? p->count - 1u : 2u); k++) {
            unsigned j;
            bool yes;
            if (!node || !phrase_leaf(read, area, p, id, &node, &j, &yes) || (seen & (1u << j)))
                return false;
            seen |= 1u << j;
            if (yes)
                positive |= 1u << j;
        }
        if (node)
            return false;
    }
    if (seen + 1u != (1u << (p->count + !!p->either)))
        return false;
    unsigned locks = positive & ((1u << p->count) - 2u);
    if (p->either && !!(positive & (1u << p->count)) != !!locks)
        return false;
    if (original != ((positive & 1) && locks))
        return false;
    *choice = 0;
    for (unsigned j = 1; j < p->count; j++)
        if (locks & (1u << j)) {
            *choice = j;
            break;
        }
    return true;
}

static bool phrase_observe(uintptr_t node, uintptr_t event, uintptr_t caller) {
    uint64_t t;
    if ((caller != MOMENT_FIRST && caller != MOMENT_POLL) || !bridge_alive(&t))
        return false;
    const Area *area = bridge_area(t);
    if (!area || !node || !is_node(node, 0x3877028) || node_u8(node, 0x28)
        || node_u8(node, 0x29) != 1 || (node_u8(node, 0x24) & 1))
        return false;
    TandemRead read = atomic_load(&bridge.read);
    uint16_t slot;
    uint32_t raw, map;
    if (!read || !GET(event, 0x88, map) || !map_key(area, map) || !GET(event, 0x2c, slot) || slot
        || !GET(event, 0x28, raw))
        return false;
    const PilotPhrase *p = phrase_rule(area, local_id(area, raw));
    if (!p || node_u32(node, 0x2c) != p->group)
        return false;
    unsigned i = p->first, choice;
    if (p->count < 2 || p->count > 8 || i + p->count > area->n_input)
        return true;
    uint64_t reg = atomic_load(&bridge.cycle[i]);
    if ((reg >> 8) != t) {
        reg = (t << 8) | 1;
        atomic_store(&bridge.cycle[i], reg);
    } else if (caller == MOMENT_FIRST) {
        /* A second registration isn't the same one-shot cause. */
        atomic_store(&bridge.cycle[i], t << 8);
        return true;
    }
    if (!(reg & 255))
        return true;
    volatile uint8_t *result = (volatile uint8_t *)(node + 0x18);
    bool original = (*result & 1) != 0;
    uint64_t grant = atomic_load(&bridge.permit[i]);
    unsigned requested = (unsigned)(grant & 255);
    if (!original
        && ((grant >> 8) != t || !requested || requested >= p->count
            || callback_now() >= atomic_load(&bridge.cross_before[i])
            || atomic_load(&bridge.used[i]) == t))
        return true;
    if (!phrase_members(read, area, p, event, original, &choice))
        return true;
    if (original) {
        if (choice && atomic_load(&bridge.active) == t && atomic_load(&bridge.used[i]) != t)
            atomic_store(&bridge.positive[i], (t << 8) | choice);
    } else if (target_live(read, atomic_load(&bridge.image), area,
                           &sensors[area->input + i + requested])
               && atomic_load(&bridge.active) == t && atomic_load(&bridge.cycle[i]) == reg
               && callback_now() < atomic_load(&bridge.cross_before[i])
               && atomic_compare_exchange_strong(&bridge.permit[i], &grant, 0)
               && atomic_exchange(&bridge.used[i], t) != t) {
        *result |= 1;
    }
    return true;
}
#endif
