/* Native state doubles. Assertions deliberately reject any invocation on
   pilot zero; samples run over the same serialized receive path as pilots. */
static void energy(void *buf, unsigned off, float value) {
    memcpy((uint8_t *)buf + off, &value, 4);
}

static void effect(Rig *r, uint16_t state, int32_t id) {
    u64(r->effects, 0x28, state ? state_hint(state) : 0);
    u64(r->effects, 8, state ? HERE(r->node) : 0);
    u32(r->node, 0, id);
    u64(r->node, 8, HERE(r->effect_row));
    u64(r->node, 0x38, 0);
    u32(r->node, 0x64, 0);
    memcpy(r->effect_row + 0x15e, &state, 2);
}

static inline void test_pa(uintptr_t pa, const float *value, size_t bytes) {
    assert(pa == HERE(m->mem.deployed.pa) && bytes == 4);
    assert(energy_ok(*value, pulse_capacity(&pair.peer)));
    energy((void *)pa, 0x84, *value);
    ++m->pa_samples;
}

static inline void test_wall(uintptr_t wall, const float *value, size_t bytes) {
    assert(wall == HERE(m->mem.deployed.wall) && bytes == 4);
    assert(energy_ok(*value, 10000) && m->mem.deployed.wall[0x44] == 1);
    energy((void *)wall, 0x48, *value);
    ++m->walls;
}

static inline void test_core(uintptr_t actor, int32_t behavior, uintptr_t src) {
    assert(src == actor && actor == HERE(m->mem.wing) && m->c.guest == &m->wing);
    assert(pulse_capacity(&pair.peer));
    int32_t judge = behavior - (pair.peer.part[15] == 75010000 ? 170100000 : 170300000);
    assert(judge == 0 || judge == 1);
    effect(&m->mem.deployed, judge ? 0 : PA_STATE, judge ? 0 : PA_EFFECT);
    ++m->edges;
}

static void rig_combat(Rig *r, uint8_t *actor, const Build *b) {
    u64(actor, 0x308, HERE(r->effects));
    u64(actor, 0x80, HERE(r->model));
    u64(r->model, 0xc8, HERE(r->flags));
#define MODULE(off, name, vt)                \
    do {                                     \
        u64(r->modules, off, HERE(r->name)); \
        u64(r->name, 0, IMG + (vt));         \
        u64(r->name, 8, HERE(actor));        \
    } while (0)
    MODULE(0, vital, VITAL_TYPE);
    MODULE(0x90, grab, GRAB_TYPE);
    u32(r->grab, 0x10, UINT32_MAX);
    MODULE(0xa0, damage, DAMAGE_TYPE);
    u64(r->damage, 0x18, HERE(r->hit));
    u64(r->damage, 0x20, HERE(r->hit) + sizeof(r->hit));
    MODULE(0x140, guard, GUARD_TYPE);
    u64(r->guard, 0x78, HERE(actor));
    MODULE(0x148, pa, PA_TYPE);
    MODULE(0x228, tuning, TUNE_TYPE);
    u64(r->tuning, 0x10, HERE(actor == m->mem.actor ? m->mem.local.os : m->mem.other.os));
    MODULE(0x250, wall, STAY_TYPE);
#undef MODULE
    const Weapon *item = weapon(b->part[15]);
    uint32_t cap = pulse_capacity(b);
    if (!item || !cap)
        return;
    uint8_t *slot = r->weapon + 0x10 + 13 * 0x480;
    u64(slot, 0, HERE(actor));
    slot[0x28] = 13;
    u32(slot, 0x264, 1);
    uint8_t *row = slot + 0x48 + 0x110;
    row[0] = 1;
    u32(row, 12, item->id);
    u64(row, 16, HERE(r->core));
    u32(r->core, 4, item->variation);
    u32(r->core, 0x44c, cap);
    u64(r->pa, 0x40, HERE(row) + 8);
    energy(r->pa, 0x60, (float)cap);
    energy(r->pa, 0x84, (float)cap);
}

static void check_protections(void) {
    Rig *r = &m->mem.self;
    uintptr_t actor = HERE(m->mem.actor);
#define PROTECTED() assembly_protected(IMG, read_test, actor)
    assert(!PROTECTED());
    for (unsigned i = 1; i <= 16; i *= 2) {
        r->vital[0x384] = (uint8_t)i;
        assert(PROTECTED());
    }
    r->vital[0x384] = 0;
    effect(r, PROTECT_TERMINAL, 200001660);
    assert(PROTECTED());
    u32(r->node, 0x64, 0x80000000);
    assert(!PROTECTED());
    u32(r->node, 0x64, 0x00040000);
    assert(!PROTECTED());
    effect(r, PROTECT_TERMINAL + 15, 123);
    assert(state_hint(PROTECT_TERMINAL) == state_hint(PROTECT_TERMINAL + 15) && !PROTECTED());
    u64(r->node, 0x38, HERE(r->node));
    assert(PROTECTED());
    effect(r, PROTECT_PILOT, 1);
    assert(PROTECTED());
    effect(&m->mem.deployed, PROTECT_PILOT, 1);
    assert(!assembly_protected(IMG, read_test, HERE(m->mem.wing)));
    effect(&m->mem.deployed, PROTECT_TERMINAL, 200001660);
    assert(assembly_protected(IMG, read_test, HERE(m->mem.wing)));
    effect(r, 0, 0);
    effect(&m->mem.deployed, 0, 0);
    u32(r->flags, 0x20, 2);
    assert(PROTECTED());
    u32(r->flags, 0x20, 0);
    assert(!PROTECTED());
    u32(r->grab, 0x10, 0);
    assert(PROTECTED());
    u32(r->grab, 0x10, UINT32_MAX);
    assert(!PROTECTED());
    u64(r->grab, 8, HERE(m->mem.wing));
    assert(PROTECTED());
    u64(r->grab, 8, actor);
    assert(!PROTECTED());
    u64(r->vital, 8, 0);
    assert(PROTECTED());
    u64(r->vital, 8, actor);
    assert(!PROTECTED());
    assert(assembly_protected(IMG, NULL, actor));
#undef PROTECTED
}

static void paired_combat(int32_t core, bool shield, bool launcher) {
    baseline(&a, 0);
    baseline(&b, 0);
    b.part[15] = core;
    if (shield)
        b.part[10] = 25010000;
    if (launcher)
        b.part[11] = 30310000;
    connect(4035, false);
    select_pilot(0);
    verify_live(&b);
    publish();
    select_pilot(1);
    verify_live(&a);
    publish();
    select_pilot(0);
}

static ArmorSample sample_armor(unsigned ms) {
    select_pilot(1);
    m->c.now += ms;
    assembly_sync(&m->c);
    assert(kind == BUILD_ARMOR && packet_size == sizeof(ArmorSample));
    ArmorSample f;
    memcpy(&f, packet, sizeof(f));
    packet_size = 0;
    select_pilot(0);
    m->c.now += ms;
    return f;
}

static bool deliver_armor(ArmorSample f) {
    Campaign c = m->c;
    c.engine = false;
    c.read = NULL;
    c.self = NULL;
    c.pin = NULL;
    c.guest = NULL;
    return assembly_receive(&c, BUILD_ARMOR, &f, sizeof(f));
}

static void owner_armor(bool on, float value) {
    Rig *r = &pilots[1].mem.self;
    effect(r, on ? PA_STATE : 0, on ? PA_EFFECT : 0);
    energy(r->pa, 0x84, value);
}

static void armor_test(int32_t core) {
    paired_combat(core, true, false);
    check_protections();
    Rig *r = &m->mem.deployed;
    uint64_t original = fingerprint((const uint8_t *)&m->mem.self, sizeof(Rig));
    owner_armor(true, 2500.f);
    ArmorSample f = sample_armor(100);
    assert(f.flags == (HAS_PA | PA_ON) && f.pa == 2500.f);
    ArmorSample bad = f;
#define REJECT(field, value)         \
    do {                             \
        bad = f;                     \
        bad.field = (value);         \
        assert(!deliver_armor(bad)); \
    } while (0)
    REJECT(scene, f.scene + 1);
    REJECT(format, 0);
    REJECT(sequence, 0);
    REJECT(tag, f.tag + 1);
    REJECT(from, f.to);
    REJECT(to, f.from);
    REJECT(reserved, 1);
    REJECT(flags, PA_ON);
    REJECT(flags, 0x80);
    REJECT(flags, HAS_STAY);
    REJECT(pa, 20001.f);
    REJECT(pa, -.01f);
    REJECT(stay, 1.f);
    REJECT(stay_capacity, 10000);
    bad = f;
    u32(&bad, offsetof(ArmorSample, pa), 0x7fc00000);
    assert(!deliver_armor(bad));
    bad = f;
    u32(&bad, offsetof(ArmorSample, pa), 0x7f800000);
    assert(!deliver_armor(bad));
    bad = f;
    bad.flags |= HAS_STAY;
    bad.stay_capacity = 7000;
    assert(!deliver_armor(bad));
    assert(!assembly_receive(&m->c, BUILD_ARMOR, &f, sizeof(f) - 1));
    assert(deliver_armor(f) && !deliver_armor(f));
    m->c.down = true;
    assembly_sync(&m->c);
    m->c.down = false;
    m->c.engine = false;
    assembly_sync(&m->c);
    m->c.engine = true;
    m->bad_signature = SIG_CORE + 1;
    assembly_sync(&m->c);
    m->bad_signature = 0;
    u64(r->pa, 8, HERE(m->mem.actor));
    assembly_sync(&m->c);
    u64(r->pa, 8, HERE(m->mem.wing));
    u32(r->core, 0x44c, 1);
    assembly_sync(&m->c);
    u32(r->core, 0x44c, pulse_capacity(&pair.peer));
    u64(m->mem.wing, 0x308, HERE(m->mem.self.effects));
    assembly_sync(&m->c);
    u64(m->mem.wing, 0x308, HERE(r->effects));
    assert(!m->pa_samples && !m->edges);
    f = sample_armor(85);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->pa_samples == 1 && !m->edges); /* wait for native graph */
    effect(r, PA_STATE, PA_EFFECT);
    f = sample_armor(110);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(!m->edges && m->pa_samples == 1); /* no duplicate */
    owner_armor(false, 1500.f);
    f = sample_armor(10);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(!m->edges && m->pa_samples == 2);
    f = sample_armor(260);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->edges == 1 && m->pa_samples == 2);
    owner_armor(true, 1400.f);
    f = sample_armor(10);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->edges == 1 && m->pa_samples == 3);
    m->mem.session[0x10] = 6;
    f = sample_armor(180);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->edges == 1);
    m->mem.session[0x10] = 0;
    f = sample_armor(90);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->edges == 2 && m->pa_samples == 3);
    effect(r, 0, 0);
    f = sample_armor(90);
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(m->edges == 2); /* do not continuously re-add */
    owner_armor(true, 500.f);
    f = sample_armor(90);
    assert(deliver_armor(f));
    m->c.now += ARMOR_EXPIRY + 5;
    assembly_sync(&m->c);
    assert(m->pa_samples == 3);
    f = sample_armor(90);
    assert(deliver_armor(f));
    m->deny_recheck = true;
    assembly_sync(&m->c);
    m->deny_recheck = false;
    assert(m->pa_samples == 3);
    assert(original == fingerprint((const uint8_t *)&m->mem.self, sizeof(Rig)));
#undef REJECT
}

static void wall_test(uint16_t capacity) {
    paired_combat(capacity == 7000 ? 75020000 : -1, false, capacity == 10000);
    Rig *owner = &pilots[1].mem.self, *guest = &m->mem.deployed;
    owner->wall[0x44] = 1;
    energy(owner->wall, 0x24, (float)capacity);
    energy(owner->wall, 0x48, 4950.f);
    ArmorSample f = sample_armor(200);
    assert(f.flags == HAS_STAY && f.stay_capacity == capacity && f.stay == 4950.f);
    ArmorSample bad = f;
    bad.stay = (float)capacity + 1.f;
    assert(!deliver_armor(bad));
    bad = f;
    bad.stay_capacity = capacity == 7000 ? 10000 : 7000;
    assert(!deliver_armor(bad));
    assert(deliver_armor(f));
    assembly_sync(&m->c);
    assert(!m->walls);
    guest->wall[0x44] = 1;
    energy(guest->wall, 0x24, 6000.f);
    assembly_sync(&m->c);
    assert(!m->walls);
    energy(guest->wall, 0x24, (float)capacity);
    assembly_sync(&m->c);
    assert(m->walls == 1 && !m->edges);
    energy(guest->wall, 0x48, 4000.f);
    assembly_sync(&m->c);
    assert(m->walls == 1); /* one application */
}

static BayFrame bank_sample(bool fist) {
    select_pilot(1);
    m->c.now += 220;
    u32(m->mem.self.weapon, 0x10 + 0x480 + 0x264, fist);
    assert(assembly_behavior(&m->c, false, 1, 110110000) == !fist);
    assembly_sync(&m->c);
    assert(kind == BUILD_BAY && packet_size == sizeof(BayFrame));
    BayFrame f;
    memcpy(&f, packet, sizeof(f));
    packet_size = 0;
    select_pilot(0);
    m->c.now += 220;
    return f;
}

static void bank_test(void) {
    paired_combat(-1, false, false);
    BayFrame f = bank_sample(true);
    assert(f.valid == 3 && f.fists == 2);
    BayFrame bad = f;
    bad.valid |= 8; /* not an arm in this design */
    assert(!assembly_receive(&m->c, BUILD_BAY, &bad, sizeof(bad)));
    bad = f;
    bad.fists |= 4;
    assert(!assembly_receive(&m->c, BUILD_BAY, &bad, sizeof(bad)));
    bad = f;
    bad.scene++;
    assert(!assembly_receive(&m->c, BUILD_BAY, &bad, sizeof(bad)));
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    Rig *r = &m->mem.deployed;
    uint8_t *slot = r->weapon + 0x10 + 0x480;
    r->fist[0x1b7] = 0;
    assembly_sync(&m->c);
    assert(!m->banks);
    r->fist[0x1b7] = 1;
    u64(slot, 0x158 + 0x40, 0);
    assembly_sync(&m->c);
    assert(!m->banks);
    u64(slot, 0x158 + 0x40, HERE(r->fist));
    u32(slot, 0x158 + 0x3c, UNARMED + 1);
    assembly_sync(&m->c);
    assert(!m->banks);
    u32(slot, 0x158 + 0x3c, UNARMED);
    m->deny_recheck = true;
    assembly_sync(&m->c);
    m->deny_recheck = false;
    assert(!m->banks);
    assembly_sync(&m->c);
    assert(m->banks == 1 && slot[0x26f]);
    f = bank_sample(true);
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    assembly_sync(&m->c);
    assert(m->banks == 1); /* pending, even after 220 ms */
    slot[0x26f] = 0;
    u32(slot, 0x264, 1); /* Drain pending work. */
    assembly_sync(&m->c);
    assert(m->banks == 1);
    assert(!assembly_behavior(&m->c, true, 1, 110110000));
    f = bank_sample(false);
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    assembly_sync(&m->c);
    assert(m->banks == 2);
    slot[0x26f] = 0;
    u32(slot, 0x264, 0);
    assert(assembly_behavior(&m->c, true, 1, 110110000));
    baseline(&a, 0);
    baseline(&b, 0);
    b.part[9] = -1;
    b.part[11] = 10000000;
    connect(4035, false);
    select_pilot(0);
    verify_live(&b);
    publish();
    uint32_t mount = 11;
    assert(assembly_active(&m->c, true, 1, &mount) && mount == 1);
    assert(!assembly_behavior(&m->c, true, 1, 110000000));
    select_arm(&m->mem.deployed, 1, true);
    assert(assembly_active(&m->c, true, 1, &mount) && mount == 3);
    assert(assembly_behavior(&m->c, true, 1, 110000000));
}

static inline void combat_test(void) {
    paired_combat(-1, true, false);
    Rig *r = &m->mem.deployed;
    Live other;
    assert(live(&m->c, true, &other) && compare_levels(&m->c, &other, &pair.peer) == 0);
    m->mem.other.os[3] = 1;
    assert(compare_levels(&m->c, &other, &pair.peer) == 8);
    m->mem.other.os[3] = 0;
    u64(r->tuning, 0x10, HERE(m->mem.local.os));
    assert(compare_levels(&m->c, &other, &pair.peer) == -4);
    u64(r->tuning, 0x10, HERE(m->mem.other.os));
    u64(r->modules, 0x228, 0);
    assert(compare_levels(&m->c, &other, &pair.peer) == -3);
    u64((void *)m->pin.slot, 0x1410, 1);
    assert(compare_levels(&m->c, &other, &pair.peer) == -2);
    u64((void *)m->pin.slot, 0x1410, 0);
    u64(r->modules, 0x228, HERE(r->tuning));
    assembly_sync(&m->c);
    assert(!m->strikes && m->blocks == 1);
    r->hit[1][0] = 1;
    u32(r->hit[1], 0x38, 120100000);
    r->guard[0xb8] = 1;
    assembly_sync(&m->c);
    assert(m->strikes == 1 && m->blocks == 2);
    assembly_sync(&m->c);
    assert(m->strikes == 1 && m->blocks == 2);
    r->hit[1][0] = 0;
    r->guard[0xb8] = 0;
    assembly_sync(&m->c);
    assert(m->strikes == 1 && m->blocks == 3);
    r->hit[1][0] = 1;
    assembly_sync(&m->c);
    assert(m->strikes == 2);
    u64(r->damage, 0x20, HERE(r->hit) + 0x48 * (1 + STRIKE_SLOTS));
    u32(r->hit[1], 0x38, 712);
    assembly_sync(&m->c);
    assert(m->strikes == 2);
    u64(r->damage, 0x20, HERE(r->hit) + sizeof(r->hit));
    assembly_sync(&m->c);
    assert(m->strikes == 3 && !packet_size);
    armor_test(75010000);
    armor_test(75030000);
    wall_test(7000);
    wall_test(10000);
    bank_test();
}
