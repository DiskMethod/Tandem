/* Build typed members in reverse order; the native group is a set,
   not a promise about which question gets queried first. */
static void chord_fixture(const Area *a, const MomentRule *r, unsigned bits) {
    const PhaseChord *g = phase_chord(a, r);
    assert(g);
    uint32_t id = story_map_base(a) + r->guard;
    uint8_t (*p)[0x60] = active->phrase;
    memset(p, 0, sizeof active->phrase);
    ptr(active->moment_group[1], 8, p[r->operand - 1]);
    for (unsigned j = 0; j < r->operand; j++) {
        uint8_t *leaf = p[j];
        if (j)
            ptr(leaf, 8, p[j - 1]);
        put8(leaf, 0x19, r->subject);
        put8(leaf, 0x18, (bits >> j) & 1);
        if (j == 2) {
            put64(leaf, 0, IMAGE + 0x3877968);
            put32(leaf, 0x2c, id);
            put16(leaf, 0x34, 65535);
            put32(leaf, 0x38, 20000);
            put32(leaf, 0x40, 0xffffffff);
        } else if (j == 1 && r->lead == MOMENT_TIMED_WAVE) {
            put64(leaf, 0, IMAGE + 0x387b958);
            put32(leaf, 0x28, bits & 2 ? 0 : g->duration);
            put8(leaf, 0x2c, 1);
        } else {
            const InputRule *q = &sensors[a->input + (j ? g->other : g->first)];
            assert(phase_member(q) && q->object == r->guard && q->event == r->event
                   && q->slot == r->slot);
            if (q->kind == BOSS_EFFECT) {
                put64(leaf, 0, IMAGE + 0x3878e50);
                put8(leaf, 0x29, 1);
                put32(leaf, 0x2c, id);
                put16(leaf, 0x34, 65535);
                put32(leaf, 0x38, q->threshold);
                put32(leaf, 0x40, 0x3f800000);
            } else {
                put64(leaf, 0, IMAGE + 0x3876340);
                put32(leaf, 0x28, id);
                put16(leaf, 0x30, 65535);
                put8(leaf, 0x34, q->test);
                if (q->kind == WAVE_COUNT) {
                    put8(leaf, 0x3c, 4);
                    put32(leaf, 0x40, q->threshold);
                } else {
                    put32(leaf, 0x38, q->threshold);
                    put32(leaf, 0x40, 0x3f800000);
                }
            }
        }
    }
}
