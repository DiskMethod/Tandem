#ifndef TEST_CAMPAIGN_FIXTURE_WAVES_H
#define TEST_CAMPAIGN_FIXTURE_WAVES_H

static const WaveRule *wave_find(int mission, unsigned ev, unsigned op, unsigned subject) {
    const WaveSpan *s = wave_span(story_map(mission));
    for (unsigned i = 0; i < s->count; i++) {
        const WaveRule *r = wave_rules + s->first + i;
        if (r->event == ev && r->verb == op && r->subject == subject && r->begin != WAVE_VETO)
            return r;
    }
    assert(0);
    return NULL;
}

static void wave_fake_step(uintptr_t event, uintptr_t end) {
    assert(event == (uintptr_t)active->wave_event);
    active->wave_steps++;
    put32(active->wave_event, 0xe0, (uint32_t)end);
    put32(active->wave_event, 0x60, (uint32_t)end);
    put8(active->wave_event, 0x68, 1);
    /* The interpreter has consumed the arguments and selected a
       different instruction by return, even on the final frame. */
    memset(active->wave_event + 16, 0xa7, 12);
}

enum {
    WT_NORMAL,
    WT_MASK,
    WT_SKIP,
    WT_MAP,
    WT_STEP,
    WT_SIZE,
    WT_OP,
    WT_ARG,
    WT_TOKEN,
    WT_SLOT,
    WT_RECORD,
    WT_LENGTH,
    WT_START,
    WT_HEADER,
    WT_PAYLOAD,
    WT_LAST
};

static void wave_fixture(const Area *a, const WaveRule *r, unsigned change) {
    uint8_t *event = active->wave_event, *script = active->wave_script, *data = active->wave_blob;
    uint8_t *record = script + 0x10, *param = script + 0x40, *op = data + 0x100 + r->pc * 32,
            *arg = data + 0x2200;
    unsigned calls = active->wave_steps;
    memset(event, 0, sizeof active->wave_event);
    memset(script, 0, sizeof active->wave_script);
    memset(data, 0, sizeof active->wave_blob);
    assert(0x100u + r->length * 32u <= 0x2200u && r->pc < r->length);
    put64(event, 0, IMAGE + 0x387cfd0);
    put32(event, 0x28, story_map_base(a) + r->event);
    put16(event, 0x2c, change == WT_SLOT ? 600 : r->slot);
    put32(event, 0x88, key(a) + (change == WT_MAP));
    ptr(event, 0xc0, script);
    ptr(event, 0xc8, record);
    put32(event, 0xd0, change == WT_PAYLOAD ? 0 : 256);
    ptr(event, 0xd8, param);
    put32(event, 0xe0, r->pc + (change == WT_START));
    ptr(event, 0xe8, script);
    ptr(event, 0xf0, op);
    put32(event, 0x100, change == WT_STEP ? 2 : 1);
    if (change != WT_MASK)
        put8(event, 0x184 + r->pc / 8, 1u << (r->pc % 8));
    ptr(script, 8, data);
    put64(record, 0, r->event + (change == WT_RECORD));
    put64(record, 8, r->length + (change == WT_LENGTH));
    put32(data, 12, change == WT_HEADER ? 128 : sizeof active->wave_blob);
    put64(data, 0x28, 0x100);
    put64(data, 0x78, 0x2200);
    put32(op, 0, 2004);
    put32(op, 4, r->verb + (change == WT_OP));
    put64(op, 8, (r->verb == WO_FADE || r->verb == WO_POINT ? 12 : 8) + (change == WT_SIZE));
    put32(r->source == WAVE_LITERAL ? arg : param, r->source == WAVE_LITERAL ? 0 : r->source,
          r->subject + (change == WT_ARG));
    put32(r->route == WAVE_LITERAL ? arg : param, r->route == WAVE_LITERAL ? 4 : r->route,
          r->value);
    put32(arg, 8, r->duration);
    ptr(event, 0xf8, event + 16);
    put32(event, 16, r->subject);
    put32(event, 20, r->value);
    put32(event, 24, r->duration);
    uint64_t scope = atomic_load(&bridge.active);
    if (change == WT_TOKEN)
        atomic_store(&bridge.active, 0);
    wave_observe((uintptr_t)event, r->pc + (change != WT_SKIP), wave_fake_step);
    if (change == WT_TOKEN)
        atomic_store(&bridge.active, scope);
    assert(active->wave_steps == calls + 1);
}

static void wave_local(unsigned side, const WaveRule *r, unsigned change) {
    select_rig(side);
    callback_clock = active->c.now;
    wave_fixture(story_map(active->c.mission), r, change);
    save_rig();
}

#endif
