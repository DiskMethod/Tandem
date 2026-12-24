#ifndef TEST_CAMPAIGN_FIXTURE_MOMENTS_H
#define TEST_CAMPAIGN_FIXTURE_MOMENTS_H
/* Two independent callback mailboxes and clocks. */
static const unsigned moment_tables[] = {0,         0x387a8e0, 0x387b958, 0x3876340, 0x3876518,
                                         0x3875f80, 0x3878e50, 0x3876720, 0x387bf20, 0x3877540,
                                         0x387b3c0, 0x3877028, 0x3875d18};
#include "tests/campaign/presentation/chords.inc"

static void build_moment(const Area *a, const MomentRule *r, bool local) {
    uint8_t *node = active->moment_node, *event = active->sensor_event;
    memset(node, 0, 0x60);
    uint32_t base = story_map_base(a);
    put64(node, 0, IMAGE + moment_tables[r->kind]);
    put32(event, 0x28, base + r->event);
    put16(event, 0x2c, r->slot);
    put32(event, 0x88, key(a));
    switch (r->kind) {
        case MOMENT_RESIDENT:
            put8(node, 0x29, 1);
            put32(node, 0x2c, base + r->subject);
            put32(node, 0x3c, r->value);
            break;
        case MOMENT_CLOCK:
            put32(node, 0x28, r->test);
            put32(node, 0x2c, r->operand);
            break;
        case MOMENT_DELAY:
            put32(node, 0x28, 0);
            put8(node, 0x2c, 1);
            break;
        case MOMENT_GROUP:
            put8(node, 0x29, 1);
            put32(node, 0x2c, (uint32_t)(int8_t)r->subject);
            assert(r->operand >= 2 && r->operand <= 10);
            ptr(event, 0x38, active->moment_group[0]);
            put8(active->moment_group[0], 0, 0);
            ptr(active->moment_group[0], 0x10, active->moment_group[1]);
            put8(active->moment_group[1], 0, (uint8_t)r->subject);
            ptr(active->moment_group[1], 8, active->moment_leaf[0]);
            if (phase_chord(a, r)) {
                chord_fixture(a, r, local ? (1u << r->operand) - 1 : 0);
                break;
            }
            for (unsigned j = 0; j < r->operand; j++) {
                uint8_t *leaf = active->moment_leaf[j];
                ptr(leaf, 8, j + 1 < r->operand ? active->moment_leaf[j + 1] : NULL);
                put8(leaf, 0x19, (uint8_t)r->subject);
                put8(leaf, 0x24, 0);
                put8(leaf, 0x18, j ? r->subject < 128 : local); /* exactly one decisive leaf */
            }
            break;
        case MOMENT_BREAK:
            put8(node, 0x28, 1);
            put32(node, 0x2c, r->subject);
            put32(node, 0x3c, r->value);
            break;
        case MOMENT_POINTS:
        case MOMENT_HEALTH:
        case MOMENT_SHIELD:
            put32(node, 0x28, base + r->subject);
            put8(node, 0x34, r->test & 7);
            put32(node, 0x38, r->operand);
            put8(node, 0x3c, (r->test >> 3) & 7);
            put32(node, 0x40, r->value);
            put8(node, 0x44, r->test >> 6);
            break;
        case MOMENT_DEAD:
            put8(node, 0x29, r->test & 7);
            put32(node, 0x2c, base + r->subject);
            put8(node, 0x38, (r->test >> 3) & 7);
            put32(node, 0x3c, r->value);
            put8(node, 0x40, r->test >> 6);
            break;
        case MOMENT_EFFECT:
            put8(node, 0x29, 1);
            put32(node, 0x2c, base + r->subject);
            put32(node, 0x38, r->operand);
            put32(node, 0x40, r->value);
            break;
        case MOMENT_REGION:
        case MOMENT_RANGE:
            put8(node, 0x29, 1);
            put32(node, 0x2c, base + r->subject);
            put32(node, 0x38, base + r->operand);
            put32(node, 0x44, r->value);
            if (r->kind == MOMENT_RANGE)
                put32(node, 0x48, 0x3f800000);
            break;
        default:
            assert(0);
    }
    if (r->kind == MOMENT_BREAK || r->kind == MOMENT_DEAD || r->kind == MOMENT_EFFECT)
        put16(node, 0x34, 0xffff);
    if (r->kind == MOMENT_HEALTH || r->kind == MOMENT_POINTS)
        put16(node, 0x30, 0xffff);
    put8(node, 0x18, 0xb4 | local);
}

static inline unsigned check_moment(unsigned pilot, unsigned i, bool first, bool local) {
    select_rig(pilot);
    callback_clock = active->c.now;
    const Area *a = story_map(active->c.mission);
    const MomentRule *r = &moments[moment_span(a)->first + i];
    build_moment(a, r, local);
    assert(moment_observe((uintptr_t)active->moment_node, (uintptr_t)active->sensor_event, r->kind,
                          moment_tables[r->kind], first ? MOMENT_FIRST : MOMENT_POLL,
                          first ? r->operand : 0));
    assert((active->moment_node[0x18] & 0xfe) == 0xb4);
    save_rig();
    return active->moment_node[0x18] & 1;
}

static inline unsigned moment_site(int32_t id, unsigned kind, unsigned event, unsigned only_lead) {
    const MomentSpan *area = moment_span(story_map(id));
    for (unsigned i = 0; i < area->count; i++) {
        const MomentRule *r = &moments[area->first + i];
        if (r->kind == kind && (!event || r->event == event) && (!only_lead || r->lead))
            return i;
    }
    abort();
}

static void moment_live(unsigned id) {
    flight((uint16_t)id);
    if (contract(id)->group)
        cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
    encounter_ok = entity_ok = true;
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.guest = &f->guest;
        f->c.synced = true;
        ptr(f->profiles, 0x48, f->countdown);
        put32(f->countdown, 0x94, 0x41f00000); /* 30 s, not the null-owner fallback */
    }
    spin(3);
    for (unsigned i = 0; i < 2; i++)
        assert(admitted(i) && rigs[i].mail.moments.armed);
}

#endif
