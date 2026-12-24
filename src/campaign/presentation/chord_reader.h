#ifndef TANDEM_CHORD_READER_H
#define TANDEM_CHORD_READER_H

/* Require the whole AND from one polling occurrence. Never save a true half for a later tick. */
static bool chord_key(uintptr_t p, unsigned off, uint32_t id) {
    return node_u32(p, off) == id && !node_u32(p, off + 4)
           && (node_u32(p, off + 8) & 0xffff) == 0xffff;
}

static int chord_part(TandemRead read, const Area *area, const PhaseChord *g,
                      const MomentRule *rule, uintptr_t node, bool *yes, uintptr_t *next) {
    uint8_t raw[0x48];
    uintptr_t image = atomic_load(&bridge.image), vt;
    if (!GET(node, 0, vt))
        return -1;
    bool timer = vt == image + 0x387b958;
    if (!field(read, node, 0, raw, timer ? 0x30 : sizeof raw) || raw[0x19] != rule->subject
        || (raw[0x24] & 1))
        return -1;
    uintptr_t p = (uintptr_t)raw, again;
    memcpy(&again, raw, 8);
    if (again != vt)
        return -1;
    memcpy(next, raw + 8, 8);
    *yes = (raw[0x18] & 1) != 0;
    uint32_t local = story_map_base(area) + rule->guard;
    const InputRule *first = &sensors[area->input + g->first];
    const InputRule *other = g->other < area->n_input ? &sensors[area->input + g->other] : NULL;
    if (timer) {
        /* The local countdown can run below zero. */
        float left, duration;
        memcpy(&left, raw + 0x28, 4);
        memcpy(&duration, &g->duration, 4);
        return rule->lead == MOMENT_TIMED_WAVE && raw[0x2c] == 1 && left <= duration
                       && left >= -3600.f && *yes == (left <= 0.f)
                   ? 1
                   : -1;
    }
    if (vt == image + 0x3876340) {
        bool count = rule->lead == MOMENT_TIMED_WAVE;
        const InputRule *q = count ? first : other;
        if (!q || (!count && rule->lead != MOMENT_STRIKE) || !chord_key(p, 0x28, local)
            || raw[0x34] != q->test || raw[0x44] || raw[0x3c] != (count ? 4 : 0)
            || node_u32(p, 0x38) != (count ? 0 : q->threshold)
            || node_u32(p, 0x40) != (count ? q->threshold : 0x3f800000u))
            return -1;
        return count ? 0 : 1;
    }
    if (vt == image + 0x3878e50 && phase_actor(rule)) {
        if (raw[0x28] || raw[0x29] != 1 || raw[0x3c] || raw[0x44] || !chord_key(p, 0x2c, local)
            || node_u32(p, 0x40) != 0x3f800000)
            return -1;
        uint32_t status = node_u32(p, 0x38);
        if (status == first->threshold)
            return 0;
        if (rule->lead == MOMENT_PAIR && other && status == other->threshold)
            return 1;
    }
    /* Only the authored pilot-damage condition is shareable. Verify the exact source, target and
     * selector. */
    if (vt == image + 0x3877968 && rule->lead == MOMENT_STRIKE && !raw[0x28]
        && chord_key(p, 0x2c, local) && chord_key(p, 0x38, 20000))
        return 2;
    return -1;
}

static bool chord_group(TandemRead read, const Area *area, const MomentRule *rule, uintptr_t leaf,
                        bool native, bool *eligible) {
    const PhaseChord *g = phase_chord(area, rule);
    if (!g || g->first >= area->n_input || rule->subject != 1
        || rule->operand != (rule->lead == MOMENT_STRIKE ? 3u : 2u))
        return false;
    unsigned full = (1u << rule->operand) - 1, seen = 0, yes = 0;
    for (unsigned i = 0; i < rule->operand; i++) {
        bool value;
        int bit = chord_part(read, area, g, rule, leaf, &value, &leaf);
        if (bit < 0 || (seen & (1u << bit)))
            return false;
        seen |= 1u << bit;
        if (value)
            yes |= 1u << bit;
    }
    if (leaf || seen != full || native != (yes == full))
        return false;
    /* A hit from the other pilot cannot stand in for local AP or phase.
       Even for paired effects a locally absent phase cannot authorize
       a change. A wave count and its timer are strictly local. */
    *eligible = rule->lead == MOMENT_STRIKE ? (yes & 3) == 3 : rule->lead == MOMENT_PAIR && yes;
    return true;
}
#endif
