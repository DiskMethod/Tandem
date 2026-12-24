/* Reenter the original observer after an activation, during which a
 * later order on the same target can supersede it and return before
 * our previous frame exits. A quiescent writer count is not an epoch. */
static const WaveRule *inside;
static const Area *inside_area;

static void supersede(uintptr_t raw, uintptr_t next) {
    wave_fake_step(raw, next);
    uint8_t e[sizeof active->wave_event], s[sizeof active->wave_script],
        b[sizeof active->wave_blob];
    memcpy(e, active->wave_event, sizeof e);
    memcpy(s, active->wave_script, sizeof s);
    memcpy(b, active->wave_blob, sizeof b);
    wave_fixture(inside_area, inside, WT_NORMAL);
    memcpy(active->wave_event, e, sizeof e);
    memcpy(active->wave_script, s, sizeof s);
    memcpy(active->wave_blob, b, sizeof b);
}

static void nested_wave_test(void) {
    reset();
    select_rig(0);
    unsigned armed = 0, total = 0, placements = 0;
    for (unsigned area = 0; area < AREAS; area++) {
        inside_area = areas + area;
        const WaveSpan *s = wave_span(inside_area);
        for (unsigned i = s->first; i < s->first + s->count; i++) {
            const WaveRule *r = wave_rules + i;
            if (r->begin == WAVE_VETO)
                continue;
            for (unsigned k = s->first; k < s->first + s->count; k++) {
                inside = wave_rules + k;
                if (inside->event == r->event || inside->subject != r->subject
                    || inside->begin != WAVE_VETO
                    || (inside->verb != WO_END && inside->verb != WO_SHOW && inside->verb != WO_FADE
                        && inside->verb != WO_ALLOW
                        && wave_field(inside->verb) != wave_field(r->verb)))
                    continue;
                uint64_t token = ((i + 0x4000u) << 8) | (area + 1);
                bridge.active = token;
                bridge.expires = clock_ms + 900;
                wave_fixture(inside_area, r, WT_TOKEN);
                uint8_t *event = active->wave_event;
                ptr(event, 0xf8, event + 16);
                put32(event, 16, r->subject);
                put32(event, 20, r->value);
                put32(event, 24, r->duration);
                put32(event, 0xe0, r->pc);
                unsigned before = active->wave_steps;
                wave_observe((uintptr_t)event, r->pc + 1u, supersede);
                assert(active->wave_steps == before + 2 && !atomic_load(&bridge.waves.writers));
                total++;
                for (unsigned j = 0; j < r->count; j++) {
                    unsigned target = wave_targets[r->members + j];
                    uint64_t id = atomic_load(&bridge.waves.newest[target][wave_field(r->verb)]);
                    if (id >> 16 == token)
                        armed++;
                    placements++;
                }
                break;
            }
        }
    }
    printf("Nested activation: %u sites, %u placements, %u older orders still armed.\n", total,
           placements, armed);
    assert(total == 386 && placements >= total && !armed);
}
