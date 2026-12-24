#ifndef TANDEM_TEST_ASSEMBLY_FIXTURE_H
#define TANDEM_TEST_ASSEMBLY_FIXTURE_H
/* Synthetic pilot records exercise the same assembly path as the module. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#define ASSEMBLY_TEST
#include "assembly/assembly.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define HERE(x) ((uintptr_t)(void *)(x))
/* Wine can map this unusually large fixture at the same preferred
   address as the *simulated* game. Keep their address spaces disjoint.
   A synthetic seal must never be read from the middle of fake gear. */
static uintptr_t simulated_image = UINT64_C(0x140000000);
#define IMG simulated_image
typedef uint8_t Item[0x50];

typedef struct {
    _Alignas(16) uint8_t modules[0x260], act[0x20], weapon[0x9100], gear[0x1d0];
    uint8_t vital[0x390], effects[0x30], node[0x68], effect_row[0x160], grab[0x30], model[0xd0],
        flags[0x30];
    uint8_t tuning[0x18], damage[0x38], hit[3][0x48], guard[0x150], pa[0xa0], wall[0x70],
        core[1556];
    uint8_t row[4][1556], fist[1556];
} Rig;

typedef struct {
    _Alignas(16) uint8_t emblem[0x20], decals[0xb0], book[0x30], head[0x30];
    uint8_t groups[GROUPS][0x160];
    Item at[GROUPS][PLACEMENTS];
    uint8_t art_node[IMAGES][0x30], image[IMAGES][0xb0];
    uint8_t wrapper[NODES][0x20], piece[NODES][0x50];
    uintptr_t roots[NODES], children[NODES];
    unsigned used_children;
    uint32_t os[24];
} Visual;

typedef struct {
    _Alignas(16) uint8_t pilot[GUEST_STRIDE], pool[16][GUEST_STRIDE];
    uint8_t owner[0x180], world[0x20], manager[0xa600], session[0x100], actor[0x4800];
    uint8_t flow[0x1000];
    uint8_t settings[0x100], options[0x200], flags[16], items[16];
    uint8_t messages[0x40], fmg[0x140];
    uintptr_t languages[1], tables[48];
    uint8_t view[0x1900], widget[0x190], renderer[0x1570], selection[0x80], design[0x170],
        decor[0x118];
    uint8_t menu[0x1900], rows[2][0x308], commands[2][0x20];
    uint32_t owned[64];
    uintptr_t actors[18];
    uint16_t ac_text[NAME_UNITS], guest_text[NAME_UNITS];
    Visual local, other;
    _Alignas(16) uint8_t wing[0x4800];
    Rig self, deployed;
} Memory;

typedef struct {
    Campaign c;
    GuestSeat pin;
    TandemState state;
    TandemIdentity self;
    CandidateIdentity wing;
    Memory mem;
    Exchange saved;
    unsigned calls, created, released, tunes, restores, opens, closed;
    unsigned refused, omitted, stage;
    unsigned swaps, banks, pa_samples, walls, edges, strikes, blocks;
    bool deny_next;
    unsigned bad_signature, lose_owner, wrong_tag, blocked, fail_reader;
    bool forbidden, deny_recheck, menu_owner;
    uint32_t keys[52];
    Build rebuilt;
} Sim;

static Sim pilots[2], *m;
static uint8_t packet[12000];
static size_t packet_size;
static uint16_t kind;

static void u64(void *buf, size_t off, uintptr_t value) {
    memcpy((uint8_t *)buf + off, &value, 8);
}

static void u32(void *buf, size_t off, uint32_t value) {
    memcpy((uint8_t *)buf + off, &value, 4);
}

static bool in(uintptr_t p, size_t n, const void *base, size_t size) {
    return p >= HERE(base) && p - HERE(base) <= size && n <= size - (p - HERE(base));
}

static bool read_test(uintptr_t p, void *v, size_t n) {
    if (in(p, n, &m->mem, sizeof(m->mem))) {
        memcpy(v, (const void *)p, n);
        return true;
    }
    for (size_t i = 0; i < LENGTH(signatures); ++i)
        if (p == IMG + signatures[i].rva && n == 16) {
            uint64_t lanes[] = {signatures[i].a, signatures[i].b};
            if (m->bad_signature == i + 1)
                lanes[0]++;
            memcpy(v, lanes, 16);
            return true;
        }
    if (n != 8 || p < IMG)
        return false;
    uintptr_t q;
    switch (p - IMG) {
        case AC6_WORLD_RVA:
            q = HERE(m->mem.world);
            break;
        case AC6_CHARS_RVA:
            q = HERE(m->mem.manager);
            break;
        case AC6_FLOW_RVA:
            q = HERE(m->mem.flow);
            break;
        case AC6_SESSION_RVA:
            q = HERE(m->mem.session);
            break;
        case AC6_PROFILES_RVA:
            q = HERE(m->mem.owner);
            break;
        case 0x4e15530:
            q = HERE(m->mem.settings);
            break;
        case 0x4e14008:
            q = HERE(m->mem.items);
            break;
        default:
            return false;
    }
    memcpy(v, &q, 8);
    return true;
}

static bool test_writable(uintptr_t p, size_t n) {
    return !m->forbidden
           && (in(p, n, &m->mem.other, sizeof(m->mem.other))
               || (p == HERE(m->mem.renderer) + 0x1205 && n == 1)
               || (m->menu_owner && p == HERE(m->mem.pilot) + PAINT
                   && n == PANELS * sizeof(Palette))
               || in(p, n, (void *)m->pin.slot, GUEST_STRIDE));
}

bool guest_recheck_seat(uintptr_t image, TandemRead read, const TandemIdentity *self,
                        const GuestSeat *p, uint32_t number) {
    return !m->deny_recheck && image == IMG && read == read_test && self == &m->self && p == &m->pin
           && (number == 1 || number == UINT32_MAX);
}

static bool send_test(uint16_t type, const void *v, size_t n, bool reliable) {
    assert(reliable == (type != BUILD_BAY && type != BUILD_ARMOR) && n <= sizeof(packet)
           && !packet_size);
    if (m->blocked) {
        --m->blocked;
        return false;
    }
    memcpy(packet, v, n);
    packet_size = n;
    kind = type;
    return true;
}

static void report_test(const char *s, int64_t a, int64_t b, int64_t c) {
    assert(a == m->c.mission || !strncmp(s, "assembly-swap", 13));
    if (!strcmp(s, "assembly-runtime"))
        assert(!b && !c);
    if (!strcmp(s, "assembly-levels"))
        assert(!b && !c);
    if (!strcmp(s, "assembly-source"))
        m->refused = (unsigned)b;
    if (!strcmp(s, "assembly-local"))
        m->omitted = (unsigned)c;
    if (!strcmp(s, "assembly-refused"))
        m->stage = (unsigned)b;
    if (!strcmp(s, "assembly-strike"))
        ++m->strikes;
    if (!strcmp(s, "assembly-guard"))
        ++m->blocks;
}

static void select_pilot(unsigned side) {
    if (m)
        memcpy(&m->saved, &pair, sizeof(pair));
    m = &pilots[side];
    memcpy(&pair, &m->saved, sizeof(pair));
}

/* Materialize a game-like tree. Roots use wrappers; group members do not. */
static uintptr_t materialize_piece(Visual *g, const Build *b, unsigned *cursor) {
    unsigned i = (*cursor)++;
    assert(i < NODES && i < b->nodes);
    const Layer *node = &b->layer[i];
    uint8_t *p = g->piece[i];
    u64(p, 0, IMG + (node->children ? GROUP_TYPE : PIECE_TYPE));
    memcpy(p + 16, &node->value, 20);
    if (node->children) {
        unsigned at = g->used_children;
        g->used_children += node->children;
        assert(g->used_children <= NODES);
        u64(p, 0x30, HERE(&g->children[at]));
        u64(p, 0x38, HERE(&g->children[g->used_children]));
        for (unsigned j = 0; j < node->children; ++j)
            g->children[at + j] = materialize_piece(g, b, cursor);
    }
    return HERE(p);
}

static uintptr_t bst(Visual *g, const unsigned *order, unsigned n) {
    if (!n)
        return HERE(g->head);
    unsigned mid = n / 2;
    uint8_t *node = g->art_node[order[mid]];
    u64(node, 0, bst(g, order, mid));
    u64(node, 16, bst(g, order + mid + 1, n - mid - 1));
    return HERE(node);
}

static void materialize(Visual *g, const Build *b) {
    memset(g, 0, offsetof(Visual, os));
    u64(g->emblem, 0, IMG + EMBLEM_TYPE);
    u32(g->emblem, 0x10, b->emblem);
    u64(g->decals, 0, IMG + DECAL_TYPE);
    u64(g->decals, 0x90, HERE(g->emblem));
    u64(g->decals, 0x98, HERE(g->book));
    memcpy(g->decals + 0x38, b->flag, sizeof(b->flag));
    memcpy(g->decals + 0x4c, b->mark, sizeof(b->mark));
    for (unsigned k = 0; k < GROUPS; ++k) {
        u64(g->decals, 16 + k * 8, HERE(g->groups[k]));
        u64(g->groups[k], 0x150, b->count[k]);
        for (unsigned j = 0; j < b->count[k]; ++j) {
            uint8_t *entry = g->at[k][j];
            u64(g->groups[k], 8 * j, HERE(entry));
            u64(entry, 0, IMG + PLACEMENT_TYPE);
            memcpy(entry + 16, &b->placement[k][j], sizeof(Placement));
        }
    }
    u64(g->book, 0, IMG + BOOK_TYPE);
    u64(g->book, 0x18, HERE(g->head));
    g->head[0x19] = 1;
    unsigned order[IMAGES], n = 0, root = 0;
    for (unsigned i = 0; i < b->pictures; ++i) {
        const Picture *p = &b->picture[i];
        uint8_t *image = g->image[i];
        unsigned cursor = p->first;
        u64(image, 0x70, HERE(&g->roots[root]));
        for (unsigned j = 0; j < p->roots; ++j) {
            assert(root < NODES);
            u64(g->wrapper[root], 0, IMG + LAYER_TYPE);
            u64(g->wrapper[root], 16, materialize_piece(g, b, &cursor));
            g->roots[root] = HERE(g->wrapper[root]);
            ++root;
        }
        assert(cursor == p->first + p->count);
        u64(image, 0x78, HERE(&g->roots[root]));
        if (p->id == PILOT_IMAGE)
            u64(g->emblem, 0x18, HERE(image));
        else {
            unsigned k = n++;
            while (k && b->picture[order[k - 1]].id > p->id) {
                order[k] = order[k - 1];
                --k;
            }
            order[k] = i;
            u32(g->art_node[i], 0x20, p->id);
            u64(g->art_node[i], 0x28, HERE(image));
        }
    }
    u64(g->head, 8, bst(g, order, n));
    u64(g->book, 0x20, n);
}

static void profile(uint8_t *p, Visual *g, bool local, const Build *b) {
    u64(p, 0, IMG + GUEST_PROFILE);
    u32(p, 8, local ? 0 : UINT32_MAX);
    u64(p, EQUIP, IMG + EQUIP_TYPE);
    u64(p, EQ_OWNER, HERE(p));
    p[LOCAL] = p[EQ_LOCAL] = (uint8_t)local;
    u64(p, EMBLEM, HERE(g->emblem));
    u64(p, DECALS, HERE(g->decals));
    u64(p, TUNING, HERE(g->os));
    for (unsigned i = 0; i < LEVELS; ++i)
        g->os[i] = b->os[i];
    memcpy(p + CALLSIGN, b->pilot, sizeof(b->pilot));
    memcpy(p + PAINT, b->paint, sizeof(b->paint));
    for (unsigned i = 0; i < PARTS; ++i)
        u32(p, PHYSICAL + slots[i] * 4, (uint32_t)b->part[i]);
    materialize(g, b);
}

static void setup(unsigned side, const Build *local, int32_t mission) {
    Sim *s = &pilots[side];
    memset(s, 0, sizeof(*s));
    Memory *g = &s->mem;
    s->self = (TandemIdentity){.world = HERE(g->world),
                               .manager = HERE(g->manager),
                               .actor = HERE(g->actor),
                               .mission = mission};
    s->state = (TandemState){.mission = mission, .gate = GATE_INACTIVE, .positioned = true};
    s->c = (Campaign){.image = IMG,
                      .read = read_test,
                      .self = &s->self,
                      .state = &s->state,
                      .room = 99 + side,
                      .epoch = 1000 + side,
                      .peer_epoch = 1001 - side,
                      .now = 100000,
                      .mission = mission,
                      .peer_mission = mission,
                      .world = true,
                      .linked = true,
                      .synced = true,
                      .engine = true,
                      .send = send_test,
                      .report = report_test,
                      .host = side == 0};
    g->flow[0xceb] = 1;
    s->pin = (GuestSeat){.world = HERE(g->world),
                         .actor = HERE(g->actor),
                         .manager = HERE(g->manager),
                         .primary = HERE(g->pilot),
                         .slot = HERE(g->pool[2]),
                         .base = HERE(g->pool),
                         .index = 2,
                         .owner = HERE(g->owner),
                         .flags = HERE(g->flags)};
    g->flags[2] = 1;
    u64(g->owner, 8, HERE(g->pilot));
    u64(g->owner, 16, HERE(g->pool));
    u64(g->owner, 24, HERE(g->flags));
    u64(g->actor, 0x4700, HERE(g->pilot));
    u64(g->manager, 0xa5a0, HERE(g->actor));
    u64(g->manager, 0x6538, IMG + AC6_PLAYER_BUCKET_TYPE);
    u32(g->manager, 0x6548, 9);
    u64(g->manager, 0x6550, HERE(g->actors));
    u64(g->actor, 16, HERE(g->actors));
    g->actors[0] = HERE(g->actor);
    u64(g->settings, 8, HERE(g->options));
    profile(g->pilot, &g->local, true, local);
    profile(g->pool[2], &g->other, false, local);
    unsigned n = 0;
    while (local->ac[n])
        ++n;
    memcpy(g->ac_text, local->ac, sizeof(g->ac_text));
    u64(g->pilot, AC_NAME + 0x10, HERE(g->ac_text));
    u64(g->pilot, AC_NAME + 0x20, n);
    u64(g->pilot, AC_NAME + 0x28, NAME_UNITS);
}

/* Native handle lifetime, readback and foreign-object guards. */
static inline uint32_t *make(uintptr_t manager, uint32_t *handle, const uint32_t *key) {
    assert(manager == HERE(m->mem.items) && *key != UINT32_MAX);
    ++m->created;
    *handle = *key ^ 0x8000000;
    return handle;
}

static inline void release(uint32_t *handle) {
    assert(*handle != UINT32_MAX && m->released < m->created);
    ++m->released;
    *handle = UINT32_MAX;
}

static inline void equip(uintptr_t eq, uint32_t slot, const uint32_t *handle, int32_t inventory,
                         int32_t force, uint8_t a, uint8_t b) {
    assert(eq == m->pin.slot + EQUIP && slot < 52 && inventory == -1 && !force && a == 1 && b == 1);
    uint32_t key = *handle == UINT32_MAX ? UINT32_MAX : *handle ^ 0x8000000;
    if (key != UINT32_MAX) {
        unsigned tag = slot == 23 ? 6 : slot == 24 ? 5 : slot == 25 ? 7 : slot >= 18 ? 1 : 0;
        assert((key >> 28) == tag);
    }
    m->keys[slot] = key;
    u32((void *)m->pin.slot, PHYSICAL + 4 * slot, key == UINT32_MAX ? key : key & 0xfffffff);
    u32((void *)m->pin.slot, INDICES + 4 * slot, UINT32_MAX);
    if (++m->calls == m->lose_owner)
        m->mem.flags[2] = 0;
}

static inline uint32_t *current(uintptr_t eq, uint32_t *out, uint32_t slot) {
    assert(eq == m->pin.slot + EQUIP && slot < 52);
    *out = m->keys[slot] ^ (m->wrong_tag == slot + 1 ? 0x10000000 : 0);
    return out;
}

static inline void tune(uintptr_t os, uint8_t index, int32_t level) {
    assert(os == HERE(m->mem.other.os) && index < LEVELS && level >= 0
           && level <= os_limits[index]);
    ++m->tunes;
    m->mem.other.os[index] = (uint32_t)level;
}

static inline void *init_text(void *p) {
    memset(p, 0, 64);
    return p;
}

static inline void *set_text(void *p, const uint16_t *text, size_t units) {
    assert(units < NAME_UNITS);
    memcpy(p, text, (units + 1) * 2);
    return p;
}

static inline void *copy_text(void *dst, const void *src) {
    assert(HERE(dst) == m->pin.slot + AC_NAME);
    memcpy(m->mem.guest_text, (const uint8_t *)src + 8, sizeof(m->mem.guest_text));
    return dst;
}

static inline void free_text(void *text) {
    memset(text, 0xaa, 64);
}

bool guest_pair_valid(uintptr_t image, TandemRead read, const TandemIdentity *self,
                      const GuestSeat *p) {
    return guest_recheck_seat(image, read, self, p, 1) && m->c.guest == &m->wing && m->c.pin == p;
}

static inline void select_slot(uintptr_t profile, uint32_t index, uint32_t choice) {
    assert(profile == m->pin.slot + 0x408 && index < 6 && !choice);
    u32((void *)profile, 4 + 4 * index, choice);
}

static inline uint8_t next_slot(uintptr_t mod, uint8_t slot) {
    assert(mod == HERE(m->mem.deployed.weapon) && slot < 4);
    return m->deny_next ? 255 : (uint8_t)(slot ^ 2u);
}

static void select_arm(Rig *rig, unsigned side, bool rack) {
    u32(rig->gear, 0xc + 4 * side, rack);
    rig->weapon[0x9010 + side] = (uint8_t)(side + (rack ? 2 : 0));
    rig->weapon[0x9012 + side] = (uint8_t)(side + (rack ? 0 : 2));
}

static inline void change_slot(uintptr_t mod, uint8_t current_slot) {
    assert(mod == HERE(m->mem.deployed.weapon) && current_slot < 4);
    select_arm(&m->mem.deployed, current_slot & 1u, current_slot < 2);
    ++m->swaps;
}

static inline void test_bank(uintptr_t slot) {
    assert(slot >= HERE(m->mem.deployed.weapon) + 0x10);
    unsigned off = (unsigned)(slot - HERE(m->mem.deployed.weapon) - 0x10);
    assert(!(off % 0x480) && off / 0x480 < MOUNTS && arm_part(&pair.peer, off / 0x480));
    uint8_t *pending = (uint8_t *)(slot + 0x26f);
    assert(!*pending);
    pending[0] = pending[1] = 1;
    ++m->banks;
}

static void rig_combat(Rig *r, uint8_t *actor, const Build *b);

static void rig(Rig *r, uint8_t *actor, const Build *b) {
    u64(actor, 0, IMG + AC6_PLAYER_TYPE);
    u64(actor, 0x320, HERE(r->modules));
    u64(actor, 0x47e0, HERE(r->gear));
    u64(r->gear, 0, IMG + LIVE_EQUIPMENT);
    u64(r->modules, 0x138, HERE(r->weapon));
    u64(r->modules, 0x28, HERE(r->act));
    u64(r->act, 0, IMG + ACT_TYPE);
    u64(r->act, 8, HERE(actor));
    u64(r->weapon, 0, IMG + WEAPON_TYPE);
    u64(r->weapon, 8, HERE(actor));
    for (unsigned i = 0; i < PARTS; ++i)
        u32(r->gear, 0xf4 + slots[i] * 4, b->part[i]);
    u32(r->fist, 4, UNARMED_VARIATION);
    r->fist[0x1b7] = 1;
    u32(r->fist, 0x398, UNARMED);
    for (unsigned i = 0; i < 4; ++i) {
        const Weapon *w = weapon(b->part[8 + i]);
        uint8_t *slot = r->weapon + 0x10 + 0x480 * i;
        u64(slot, 0, HERE(actor));
        slot[0x28] = (uint8_t)i;
        bool arm = (!w && i < 2) || arm_part(b, i);
        u32(slot, 0x260, arm ? 2 : 1);
        u32(slot, 0x264, !w && i < 2);
        if (arm) {
            slot[0x158] = 1;
            u32(slot, 0x158 + 12, UNARMED);
            u64(slot, 0x158 + 16, HERE(r->fist));
            u32(slot, 0x158 + 0x3c, UNARMED);
            u64(slot, 0x158 + 0x40, HERE(r->fist));
        }
        if (!w)
            continue;
        uint8_t *record = slot + 0x48;
        *record = 1;
        u32(record, 12, w->id);
        u64(record, 16, HERE(r->row[i]));
        u32(r->row[i], 4, w->variation);
        r->row[i][0x1b7] = arm;
        u32(r->row[i], 0x398, part_reference(w->id));
        u32(record, 0x3c, part_reference(w->id));
        u64(record, 0x40, HERE(r->row[i]));
    }
    select_arm(r, 0, false);
    select_arm(r, 1, false);
    rig_combat(r, actor, b);
}

static void publish(void) {
    m->wing = (CandidateIdentity){
        .actor = HERE(m->mem.wing), .data = m->pin.slot, .data_id = 1, .handle = 101};
    m->wing.controller.shape = CONTROL_NUMBERED;
    m->wing.binding.kind = BIND_NUMBERED;
    m->c.pin = &m->pin;
    m->c.guest = &m->wing;
    u32((void *)m->pin.slot, 8, 1);
    u64(m->mem.wing, 8, m->wing.handle);
    u64(m->mem.wing, 0x4700, m->pin.slot);
    u32(m->mem.wing, 0x90, 1);
    m->mem.actors[2] = HERE(m->mem.wing);
    rig(&m->mem.self, m->mem.actor, &pair.local);
    rig(&m->mem.deployed, m->mem.wing, &pair.peer);
}

static inline void *open_reader(void *target, const void *data, size_t n, uint32_t version) {
    Reader *r = target;
    *r = (Reader){.source = HERE(data),
                  .type = IMG + 0x4044820,
                  .base = HERE(data),
                  .length = n,
                  .version = version};
    ++m->opens;
    return target;
}

static inline void close_reader(void *p) {
    ++m->closed;
    memset(p, 0, sizeof(Reader));
}

static void take(Reader *r, void *out, size_t n) {
    assert(r->position <= r->length && n <= r->length - r->position);
    memcpy(out, (const void *)(r->base + r->position), n);
    r->position += n;
}

static uint32_t get_word(Reader *r) {
    uint32_t v;
    take(r, &v, 4);
    return v;
}

static uint32_t take_tag(Reader *r, const char *label) {
    char text[16];
    take(r, text, 16);
    assert(!strncmp(text, label, 16));
    uint32_t len = get_word(r);
    for (unsigned i = 0; i < 3; ++i)
        assert(!get_word(r));
    return len;
}

static void read_layer(Reader *r, Build *b, unsigned depth) {
    assert(depth <= DEPTH && b->nodes < NODES);
    Layer *node = &b->layer[b->nodes++];
    take(r, &node->value, 20);
    if ((node->value.piece & 0x3fff) >= 0x3f00) {
        uint32_t n = get_word(r);
        assert(n && n <= 128);
        node->children = (uint16_t)n;
        for (unsigned i = 0; i < n; ++i)
            read_layer(r, b, depth + 1);
    }
}

static void read_picture(Reader *r, uint32_t id) {
    Build *b = &m->rebuilt;
    assert(id >= 20000 && id <= 30000 && b->pictures < IMAGES);
    assert(!take_tag(r, "---- begin ----"));
    assert(take_tag(r, "Category") == 1);
    uint8_t category;
    take(r, &category, 1);
    assert(category == 3);
    uint32_t n = take_tag(r, "Image");
    size_t start = r->position;
    uint32_t h = get_word(r);
    assert(!(h & 0xffff) && (h >> 16) <= 128);
    Picture *p = &b->picture[b->pictures++];
    *p = (Picture){.id = (uint16_t)id, .first = b->nodes, .roots = (uint16_t)(h >> 16)};
    for (unsigned i = 0; i < p->roots; ++i) {
        assert(get_word(r) == 0x10003);
        read_layer(r, b, 0);
    }
    p->count = (uint16_t)(b->nodes - p->first);
    assert(n == r->position - start && !take_tag(r, "----  end  ----"));
}

static inline uint8_t load_emblem(uintptr_t obj, void *raw) {
    assert(obj == HERE(m->mem.other.emblem));
    Reader *r = raw;
    memset(&m->rebuilt, 0, sizeof(m->rebuilt));
    m->rebuilt.emblem = get_word(r);
    if (m->rebuilt.emblem == 30000)
        read_picture(r, 30000);
    return ++m->restores != m->fail_reader;
}

static inline uint8_t load_book(uintptr_t obj, void *raw) {
    assert(obj == HERE(m->mem.other.book));
    Reader *r = raw;
    uint32_t n = get_word(r);
    assert(n <= 99);
    for (unsigned i = 0; i < n; ++i)
        read_picture(r, get_word(r));
    return ++m->restores != m->fail_reader;
}

static inline uint8_t load_placements(uintptr_t obj, void *raw) {
    assert(*(uintptr_t *)obj == HERE(m->mem.other.decals));
    Reader *r = raw;
    assert(r->version == 1);
    for (unsigned i = 0; i < 5; ++i) {
        uint32_t count = get_word(r);
        assert(count <= 40);
        m->rebuilt.count[i] = (uint8_t)count;
        take(r, m->rebuilt.placement[i], count * 64);
    }
    materialize(&m->mem.other, &m->rebuilt);
    return ++m->restores != m->fail_reader;
}

static Build a, b;

static void baseline(Build *v, unsigned preset_id) {
    memset(v, 0, sizeof(*v));
    memcpy(v->part, forced[preset_id].part, sizeof(v->part));
    for (unsigned i = 0; i < PANELS; ++i) {
        Palette *p = &v->paint[i];
        p->selector = 255;
        p->weather = (uint16_t)i;
        p->scale = 1;
        p->material[5] = 92;
        p->pattern = (uint8_t)(2 * i);
        p->mask = 0x20;
        for (unsigned j = 0; j < 6; ++j)
            p->rgba[j] = 0xff004400 | (i << 16) | j;
        for (unsigned j = 0; j < 4; ++j)
            p->pattern_rgba[j] = 0xff00ff00 | j;
    }
    v->pilot[0] = 'A';
    v->pilot[1] = 0x03a9;
    v->pilot[2] = 0xd83d;
    v->pilot[3] = 0xde80;
    for (unsigned i = 0; i < 18; ++i)
        v->ac[i] = (uint16_t)('A' + i);
    v->emblem = 1001;
    v->mark[0] = 1001;
    assert(build_valid(v, forced[preset_id].mission));
}

static void custom(Build *v) {
    baseline(v, 0);
    v->pilot[0] = 'B';
    v->part[3] = 53340000;
    v->part[4] = -1;
    v->part[8] = 15010100;
    v->part[9] = 10020100;
    v->part[10] = 35020100;
    v->part[11] = 10000000;
    v->part[15] = 75020000;
    memcpy(v->os, os_limits, sizeof(v->os));
    v->paint[2].rgba[0] = 0xff709041;
    v->emblem = PILOT_IMAGE;
    v->mark[1] = 20000;
    v->flag[1] = 1;
    for (unsigned k = 0; k < GROUPS; ++k) {
        v->count[k] = PLACEMENTS;
        for (unsigned j = 0; j < PLACEMENTS; ++j) {
            unsigned ix = (k * PLACEMENTS + j) % 99;
            v->placement[k][j] = (Placement){.image = 20000 + ix,
                                             .transform = {.2f, .4f, -4.f, 1.f},
                                             .mask = 0x30,
                                             .opacity = 215,
                                             .enabled = 1,
                                             .mirror = (uint8_t)(j % 2)};
        }
    }
    /* All 99 custom images plus one pilot emblem, deepest authored
       group nesting and the editor's 128 root limit. */
    for (unsigned i = 0; i < IMAGES; ++i) {
        uint16_t key = (uint16_t)(i ? 20000 + i - 1 : PILOT_IMAGE);
        v->picture[i] = (Picture){key, v->nodes, 128, 160};
        for (unsigned k = 0; k < 160; ++k) {
            v->layer[v->nodes++] = (Layer){.value = {.piece = k < 32 ? 0x3f00 : 100,
                                                     .width = 1024,
                                                     .height = 2048,
                                                     .red = 127,
                                                     .blue = (uint8_t)i,
                                                     .green = (uint8_t)k,
                                                     .opacity = 100,
                                                     .angle = 45},
                                           .children = (uint16_t)(k < 32)};
        }
    }
    v->pictures = IMAGES;
    assert(build_valid(v, 4035));
}

static void exchange_builds(bool drop_receipt) {
    pilots[0].blocked = 1;
    bool saw_ack = false;
    for (unsigned i = 0; i < 160; ++i) {
        for (unsigned side = 0; side < 2; ++side) {
            select_pilot(side);
            m->c.now += 65;
            assert(!m->refused);
            assembly_tick(&m->c);
            if (m->refused)
                fprintf(stderr, "source rejected (%u)\n", m->refused);
            assert(!m->refused && !m->omitted);
            if (!packet_size)
                continue;
            bool drop = kind == BUILD_RECEIPT && drop_receipt && !saw_ack;
            if (!drop) {
                select_pilot(1 - side);
                Campaign net = m->c;
                net.engine = false;
                net.read = NULL;
                net.self = NULL;
                assert(assembly_receive(&net, kind, packet, packet_size));
            } else
                saw_ack = true;
            packet_size = 0;
        }
        select_pilot(0);
        if (!assembly_ready(&m->c))
            continue;
        select_pilot(1);
        if (assembly_ready(&m->c)) {
            assert(saw_ack == drop_receipt);
            return;
        }
    }
    assert(!"pair could not deploy");
}

static void connect(int32_t mission, bool drop_receipt) {
    m = NULL;
    setup(0, &a, mission);
    setup(1, &b, mission);
    exchange_builds(drop_receipt);
}

static uint64_t primary_hash(void) {
    return fingerprint(m->mem.pilot, sizeof(m->mem.pilot))
           ^ fingerprint((const uint8_t *)&m->mem.local, sizeof(m->mem.local));
}

static void verify_live(const Build *other) {
    assert(assembly_ready(&m->c));
    char name[100];
    if (other->pilot[0])
        assert(assembly_callsign(&m->c, true, name, sizeof(name)));
    uint64_t original = primary_hash();
    unsigned count = m->calls;
    if (!assembly_equip(&m->c, &m->pin)) {
        fprintf(stderr, "failed at %u, %u slots applied\n", m->stage, m->calls - count);
        abort();
    }
    assert(primary_hash() == original && m->calls == count + 52 && m->created == m->released);
    assert(m->opens == m->closed && m->opens == m->restores && m->restores >= 3);
    for (unsigned i = 0; i < PARTS; ++i) {
        uint32_t key = m->keys[slots[i]];
        assert(key == packed(slots[i], other->part[i]));
    }
    for (unsigned i = 0; i < LEVELS; ++i)
        assert(m->mem.other.os[i] == other->os[i]);
    assert(!memcmp(m->mem.guest_text, other->ac, sizeof(other->ac)));
    assert(!memcmp(m->mem.pool[2] + CALLSIGN, other->pilot, sizeof(other->pilot)));
    assert(!memcmp(m->mem.pool[2] + PAINT, other->paint, sizeof(other->paint)));
}

static inline void functional(void) {
    baseline(&a, 0);
    custom(&b);
    connect(4035, true);
    select_pilot(0);
    assert(assembly_behavior(&m->c, false, 1, 110110000));
    assert(!assembly_behavior(&m->c, false, 1, 110010100));
    assert(assembly_behavior(&m->c, false, 3, 130210000));
    assert(!assembly_behavior(&m->c, false, 3, 130215000));
    assert(assembly_behavior(&m->c, true, 2, 130215000));
    assert(!assembly_behavior(&m->c, true, 2, 130210000));
    assert(!assembly_expansion(&m->c, false, 170200000));
    assert(assembly_expansion(&m->c, true, 170200000));
    assert(!assembly_expansion(&m->c, true, 170100000));
    int32_t id;
    assert(assembly_weapon(&m->c, false, 2, &id) && id == -1);
    assert(!assembly_weapon(&m->c, false, 4, &id));
    char name[32];
    assert(assembly_callsign(&m->c, true, name, sizeof(name)) && !strcmp(name, "BΩ🚀"));
    memset(name, 0xff, sizeof(name));
    assert(assembly_callsign(&m->c, false, name, 4) && !strcmp(name, "AΩ"));
    assert(!assembly_callsign(&m->c, false, name, 1) && !name[0]);
    verify_live(&b);
    select_pilot(1);
    verify_live(&a);
    u32(m->mem.pool[2], 8, 1);
    verify_live(&a);
    /* A different deployment recaptures the actual current design, not
       cached art, weapon values or levels from the prior generation. */
    for (unsigned i = 0; i < LENGTH(forced); ++i) {
        baseline(&a, i);
        baseline(&b, i);
        b.pilot[0] = 'B';
        connect(forced[i].mission, false);
        select_pilot(0);
        verify_live(&b);
        publish();
        for (unsigned side = 0; side < 2; ++side) {
            uint32_t mount;
            assert(assembly_active(&m->c, true, side, &mount) && mount == side);
        }
        if (forced[i].mission == 4200) {
            assert(assembly_weapon(&m->c, true, 1, &id) && id == 95012000);
            assert(assembly_behavior(&m->c, true, 1, 110210000));
            assert(!ordinary(b.part));
            u32(m->mem.deployed.weapon, 0x10 + 0x480 + 0x264, 1);
            assert(!assembly_behavior(&m->c, true, 1, 110210000));
        }
    }
}

static void rejoin(bool changed) {
    /* observe_game clears per-frame guest/pin, not the deployed actor. */
    select_pilot(0);
    Campaign *c = &m->c;
    c->guest = NULL;
    c->pin = NULL;
    pilots[1].c.epoch += 8;
    c->peer_epoch = pilots[1].c.epoch;
    c->peer_mission = -1;
    assembly_tick(c);
    assert(!assembly_ready(c) && !assembly_reseat(c) && !packet_size);
    c->peer_mission = c->mission;
    assert(!assembly_reseat(c));
    exchange_builds(false);
    select_pilot(0);
    assert(assembly_reseat(c) == changed);
}

static inline void reseat_test(void) {
    baseline(&a, 0);
    baseline(&b, 0);
    connect(4035, false);
    select_pilot(0);
    verify_live(&b);
    publish();
    unsigned count = m->calls;
    assert(!assembly_reseat(&m->c));
    rejoin(false); /* identical record, no unnecessary rebuild */
    b.paint[0].rgba[0] ^= 1;
    u32(pilots[1].mem.pilot, PAINT + 8, b.paint[0].rgba[0]);
    rejoin(true);                                                 /* same size, different paint */
    assert(m->calls == count && !assembly_equip(&m->c, &m->pin)); /* still occupied */
    assert(assembly_reseat(&m->c));
    m->mem.actors[2] = 0; /* local owner acknowledged retirement */
    verify_live(&b);
    assert(!assembly_reseat(&m->c));
    publish();
    rejoin(false);
    b.part[9] = 10020100;
    u32(pilots[1].mem.pilot, PHYSICAL + 4, b.part[9]);
    rejoin(true);
    m->c.guest = &m->wing;
    m->c.pin = &m->pin;
    assert(!assembly_behavior(&m->c, true, 1, 110210000));
    assembly_sync(&m->c);
    assert(!packet_size);
    ++m->c.epoch;
    assert(!assembly_reseat(&m->c));
    puts("PASS same-room rejoin: identical build retained, paint/part changes need normal "
         "retirement, never live re-equip");
}

static inline void guards(void) {
    baseline(&a, 0);
    baseline(&b, 0);
    connect(2010, false);
    select_pilot(0);
    Memory *g = &m->mem;
    Campaign *c = &m->c;
    uint64_t original = primary_hash();
    CandidateIdentity foreign = {0};
#define REFUSE() assert(!assembly_equip(c, &m->pin) && !m->calls && !m->created)
    c->engine = false;
    REFUSE();
    c->engine = true;
    c->synced = false;
    REFUSE();
    c->synced = true;
    c->guest = &foreign;
    REFUSE();
    c->guest = NULL;
    ++c->peer_epoch;
    REFUSE();
    --c->peer_epoch;
    ++c->room;
    REFUSE();
    --c->room;
    ++c->epoch;
    REFUSE();
    --c->epoch;
    ++c->mission;
    REFUSE();
    --c->mission;
    m->forbidden = true;
    REFUSE();
    m->forbidden = false;
    m->deny_recheck = true;
    REFUSE();
    m->deny_recheck = false;
    for (unsigned i = 1; i <= LENGTH(signatures); ++i) {
        m->bad_signature = i;
        REFUSE();
    }
    m->bad_signature = 0;
    g->flags[2] = 0;
    REFUSE();
    g->flags[2] = 1;
    g->session[8] = 1;
    REFUSE();
    g->session[8] = 0;
    g->pool[2][LOCAL] = 1;
    REFUSE();
    g->pool[2][LOCAL] = 0;
    g->pool[2][EQ_LOCAL] = 1;
    REFUSE();
    g->pool[2][EQ_LOCAL] = 0;
    g->actors[16] = HERE(g->actor);
    REFUSE();
    g->actors[16] = 0;
    u32(g->pool[2], 8, 3);
    REFUSE();
    u32(g->pool[2], 8, 1);
    u64(g->pool[2], TUNING, HERE(g->local.os));
    REFUSE();
    u64(g->pool[2], TUNING, HERE(g->other.os));
    u64(g->other.decals, 0x10, HERE(g->local.groups[0]));
    REFUSE();
    u64(g->other.decals, 0x10, HERE(g->other.groups[0]));
    u32(g->pilot, PHYSICAL, 15010000);
    REFUSE();
    u32(g->pilot, PHYSICAL, a.part[8]);
#undef REFUSE
    m->lose_owner = 2;
    assert(!assembly_equip(c, &m->pin) && m->calls == 2 && m->stage == 2);
    assert(m->created == m->released);
    g->flags[2] = 1;
    m->lose_owner = 0;
    m->wrong_tag = 19;
    assert(!assembly_equip(c, &m->pin) && m->stage == 2 && !m->tunes);
    m->wrong_tag = 0;
    for (unsigned i = 1; i <= 3; ++i) {
        m->fail_reader = m->restores + i;
        assert(!assembly_equip(c, &m->pin) && m->stage == 5);
        assert(m->closed == m->opens && m->created == m->released);
    }
    m->fail_reader = 0;
    assert(primary_hash() == original);
    verify_live(&b);
    ++c->epoch;
    c->engine = false;
    assembly_tick(c);
    assert(!assembly_ready(c) && !pair.tx.size && !pair.remote);
    c->engine = true;
    g->options[0x172] = 1;
    assembly_tick(c);
    assert(!pair.local.pilot[0] && packet_size);
    packet_size = 0;
}

static inline void wire_errors(void) {
    baseline(&a, 0);
    baseline(&b, 0);
    connect(4035, false);
    select_pilot(1);
    Campaign *c = &m->c;
    size_t n = pair.tx.size;
    assert(n < CHUNK);
    Header h = outgoing(&pair.tx, 0);
    memcpy(packet, &h, sizeof(h));
    memcpy(packet + sizeof(h), pair.tx.bytes, n);
    n += sizeof(h);
    select_pilot(0);
    c = &m->c;
    assert(assembly_receive(c, BUILD_CHUNK, packet, n));
    assert(!assembly_receive(c, BUILD_CHUNK, packet, n - 1));
    assert(!assembly_receive(c, BUILD_CHUNK, packet, sizeof(h) - 1));
    assert(!assembly_receive(c, BUILD_CHUNK, packet, 12001));
    assert(!assembly_receive(c, BUILD_RECEIPT, packet, n));
    assert(!assembly_receive(c, 15, packet, n));
    for (unsigned i = 0; i < sizeof(h); ++i) {
        packet[i] ^= 1;
        assert(!assembly_receive(c, BUILD_CHUNK, packet, n));
        packet[i] ^= 1;
    }
    packet[n - 1] ^= 1;
    assert(!assembly_receive(c, BUILD_CHUNK, packet, n));
    packet[n - 1] ^= 1;
    ++c->epoch;
    assert(!assembly_receive(c, BUILD_CHUNK, packet, n));
    --c->epoch;
    pair.remote = false;
    pair.rx.offset = pair.rx.size = 0;
    packet[sizeof(h)] ^= 1;
    h.fingerprint = fingerprint(packet + sizeof(h), n - sizeof(h));
    memcpy(packet, &h, sizeof(h));
    assert(!assembly_receive(c, BUILD_CHUNK, packet, n) && !pair.remote);
    /* Semantically wrong slot, illegal upgrades, dangerous transform,
       malformed UTF16, unidentified image, impossible group structure. */
    a.part[8] = 10010100;
    assert(!build_valid(&a, 2010));
    a.part[8] = 20010000;
    a.part[15] = 75040000;
    assert(!build_valid(&a, 2010));
    a.part[15] = -1;
    a.os[6] = 1;
    assert(!build_valid(&a, 2010));
    a.os[6] = 0;
    Palette original = a.paint[0];
    a.paint[0].weather = 24;
    assert(!build_valid(&a, 2010));
    a.paint[0] = original;
    a.paint[0].pattern = 30;
    assert(!build_valid(&a, 2010));
    a.paint[0] = original;
    a.paint[0].material[0] = 40;
    assert(!build_valid(&a, 2010));
    a.paint[0] = original;
    a.paint[1].material[0] = 100;
    assert(!build_valid(&a, 2010));
    a.paint[1].material[0] = 0;
    a.pilot[1] = 0xd800;
    assert(!build_valid(&a, 2010));
    a.pilot[1] = 'A';
    a.mark[0] = 20010;
    assert(!build_valid(&a, 2010));
    a.mark[0] = 0;
    a.count[0] = 1;
    a.placement[0][0] = (Placement){.transform = {1, 1}};
    assert(build_valid(&a, 2010));
    u32(&a.placement[0][0].transform[6], 0, 0x7fc00001);
    assert(!build_valid(&a, 2010));
    custom(&a);
    a.layer[0].children = 2;
    assert(!build_valid(&a, 2010));
    a.layer[0].children = 1;
    a.layer[32] = a.layer[0];
    assert(!build_valid(&a, 2010));
    baseline(&a, 1);
    assert(!build_valid(&a, 2010));
}

static inline void bay_test(void) {
    baseline(&a, 0);
    custom(&b);
    connect(4035, false);
    select_pilot(0);
    uint8_t ranks[5] = {0};
    assert(!assembly_attack_levels(&m->c, ranks));
    verify_live(&b);
    publish();
    assert(!assembly_attack_levels(&m->c, ranks)); /* no live wing status */
    uint32_t mount = 10;
    assert(assembly_active(&m->c, true, 1, &mount) && mount == 1);
    assert(!assembly_behavior(&m->c, true, 3, 110000000));
    select_pilot(1);
    verify_live(&a);
    publish();
    select_arm(&m->mem.self, 1, true);
    assert(assembly_active(&m->c, false, 1, &mount) && mount == 3);
    assembly_sync(&m->c);
    assert(kind == BUILD_BAY && packet_size == sizeof(BayFrame));
    select_pilot(0);
    BayFrame f;
    memcpy(&f, packet, sizeof(f));
    packet_size = 0;
    assert(f.active[0] == 255 && f.active[1] == 3);
    ++f.to;
    assert(!assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    --f.to;
    f.active[1] = 2;
    assert(!assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    f.active[1] = 3;
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    assert(!assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    assert(f.primary_os == BAY_OS_LIVE);
    assert(assembly_attack_levels(&m->c, ranks) && !memcmp(ranks, b.os, 5));
    pair.reseat = true;
    assert(!assembly_attack_levels(&m->c, ranks));
    pair.reseat = false;
    Campaign previous = m->c;
    previous.peer_epoch++;
    assert(!assembly_attack_levels(&previous, ranks));
    m->wing.data_id = 0;
    assert(!assembly_attack_levels(&m->c, ranks));
    m->wing.data_id = 1;
    uint64_t local = fingerprint((const uint8_t *)&m->mem.self, sizeof(m->mem.self));
    m->mem.deployed.weapon[0x9031] = 1;
    assembly_sync(&m->c);
    assert(!m->swaps);
    m->mem.deployed.weapon[0x9031] = 0;
    m->deny_recheck = true;
    assembly_sync(&m->c);
    assert(!m->swaps);
    m->deny_recheck = false;
    m->deny_next = true;
    assembly_sync(&m->c);
    assert(!m->swaps);
    m->deny_next = false;
    m->mem.deployed.row[3][0x1b7] = 0;
    assembly_sync(&m->c);
    assert(!m->swaps);
    m->mem.deployed.row[3][0x1b7] = 1;
    assembly_sync(&m->c);
    assert(m->swaps == 1);
    assert(assembly_active(&m->c, true, 1, &mount) && mount == 3);
    assert(assembly_behavior(&m->c, true, 1, 110000000));
    assert(assembly_behavior(&m->c, true, 3, 110000000));
    assert(!assembly_behavior(&m->c, true, 1, 110210000));
    for (unsigned i = 0; i < 5; ++i) {
        m->c.now += 100;
        assembly_sync(&m->c);
    }
    assert(m->swaps == 1);
    ++f.sequence;
    f.active[1] = 1;
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    m->c.now += BAY_EXPIRE + 1;
    assembly_sync(&m->c);
    assert(m->swaps == 1);
    ++f.sequence;
    assert(assembly_receive(&m->c, BUILD_BAY, &f, sizeof(f)));
    assembly_sync(&m->c);
    assert(m->swaps == 2);
    assert(assembly_active(&m->c, true, 1, &mount) && mount == 1);
    assert(assembly_behavior(&m->c, true, 1, 110210000));
    assert(local == fingerprint((const uint8_t *)&m->mem.self, sizeof(m->mem.self)));
}

static inline void attack_status(void) {
    baseline(&a, 0);
    baseline(&b, 0);
    b.os[0] = 4;
    b.os[4] = 1;
    connect(4035, false);
    select_pilot(0);
    verify_live(&b);
    publish();
    select_pilot(1);
    verify_live(&a);
    publish();
    uint8_t levels[5] = {0};
    for (unsigned i = 0; i < 7; i++) {
        select_pilot(1);
        assert(!has_switch(&pair.local));
        m->c.now += 250;
        Rig *r = &m->mem.self;
        /* The special AC has ranks in its profile but no live component.
           No weapon-bay equipment is needed to carry this distinction. */
        m->c.peer_down = i != 0;
        m->mem.flow[0xceb] = (uint8_t)(i != 3);
        u64(m->mem.pilot, 0x1410, i == 1 ? HERE(r) : 0);
        u64(r->modules, 0x228, i == 1 ? 0 : HERE(r->tuning));
        u64(r->tuning, 8, i == 4 ? HERE(m->mem.wing) : HERE(m->mem.actor));
        m->mem.local.os[0] = i == 5 ? 3 : 4;
        assembly_sync(&m->c);
        assert(kind == BUILD_BAY && packet_size == sizeof(BayFrame));
        BayFrame frame;
        memcpy(&frame, packet, sizeof frame);
        packet_size = 0;
        bool enabled = i == 0 || i == 2 || i == 6;
        assert(frame.primary_os == (enabled ? BAY_OS_LIVE : BAY_OS_INACTIVE));
        assert(!assembly_attack_levels(&m->c, levels));
        select_pilot(0);
        m->c.now += 250;
        Campaign wire = m->c;
        wire.read = NULL;
        wire.engine = false;
        wire.self = NULL;
        wire.guest = NULL;
        BayFrame bad = frame;
        bad.primary_os = 3;
        assert(!assembly_receive(&wire, BUILD_BAY, &bad, sizeof bad));
        bad = frame;
        bad.scene++;
        assert(!assembly_receive(&wire, BUILD_BAY, &bad, sizeof bad));
        bad = frame;
        bad.tag++;
        assert(!assembly_receive(&wire, BUILD_BAY, &bad, sizeof bad));
        assert(assembly_receive(&wire, BUILD_BAY, &frame, sizeof frame));
        assert(assembly_attack_levels(&m->c, levels) == enabled);
        if (enabled)
            assert(!memcmp(levels, b.os, sizeof(levels)));
        assert(!assembly_receive(&wire, BUILD_BAY, &frame, sizeof frame));
    }
    m->c.now += BAY_OS_FRESH + 1;
    assert(!assembly_attack_levels(&m->c, levels));
    puts("PASS OS: real primary-module presence, special profile, suppressed mode, wrong owner, "
         "altered level, lease and spectator handoff.");
}

#include "tests/assembly/combat.inc"
#endif
