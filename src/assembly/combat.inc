/* Only the owner can describe its two native armor gauges. AC6's authored
   graph still starts and ends attacks, shields, barriers and expansions.
   No projectile, contact, damage, life or transform is fabricated here. */
enum {
    DAMAGE_TYPE = 0x3816528,
    GUARD_TYPE = 0x381a4b0,
    PA_TYPE = 0x381ab60,
    STAY_TYPE = 0x381c060,
    HAS_PA = 1,
    PA_ON = 2,
    HAS_STAY = 4,
    ARMOR_SCHEMA = 1,
    ARMOR_FAST = 65,
    ARMOR_IDLE = 260,
    ARMOR_EXPIRY = 390,
    GRAPH_GRACE = 175
};

typedef struct {
    uintptr_t pa, stay, list;
    uint8_t flags;
    uint16_t capacity;
    float energy, wall;
} Armor;

static bool owned_module(const Campaign *campaign, const Live *v, unsigned index, unsigned type,
                         uintptr_t *out) {
    TandemRead read = campaign->read;
    uintptr_t modules;
    return pointer(read, v->actor, 0x320, &modules) && pointer(read, modules, index, out)
           && points_to(read, *out, 0, campaign->image + type)
           && points_to(read, *out, 8, v->actor);
}

static uint32_t pulse_capacity(const Build *build) {
    const TDCore *core = core_for(build->part[15]);
    return core ? core->capacity : 0;
}

static bool equipped_wall(const Build *build, const TDWall *source) {
    return source->slot < PARTS && build->part[source->slot] == source->part;
}

static bool has_barrier(const Build *build) {
    for (unsigned i = 0; i < LENGTH(td_walls); i++)
        if (equipped_wall(build, td_walls + i))
            return true;
    return false;
}

static bool barrier(const Build *build, float cap) {
    /* Compare before any integer conversion. No arbitrary cap, NaN or
       fractional capacity can pass as one of the allowed wall types. */
    for (unsigned i = 0; i < LENGTH(td_walls); i++)
        if (cap == (float)td_walls[i].capacity && equipped_wall(build, td_walls + i))
            return true;
    return false;
}

static bool energy_ok(float n, uint32_t cap) {
    uint32_t bits;
    memcpy(&bits, &n, 4);
    return bits < 0x7f800000u && n <= (float)cap;
}

/* Pending records can already report state 1100. Require the exact expansion effect to distinguish
 * it from a map effect. */
static bool aura(TandemRead read, uintptr_t list, bool *present) {
    uint64_t mask, verify;
    uintptr_t node, head;
    if (!GET(list, 0x28, mask) || !GET(list, 8, head))
        return false;
    *present = false;
    if (mask & state_hint(PA_STATE)) {
        node = head;
        for (unsigned i = 0; node && i < 256; ++i) {
            uint16_t state;
            int32_t effect;
            uintptr_t row, next;
            if (!GET(node, 8, row) || !GET(row, 0x15e, state) || !GET(node, 0x38, next)
                || next == node)
                return false;
            if (state == PA_STATE) {
                if (!GET(node, 0, effect) || effect != PA_EFFECT)
                    return false;
                *present = true;
            }
            node = next;
        }
        if (node)
            return false;
    }
    return points_to(read, list, 8, head) && GET(list, 0x28, verify) && mask == verify;
}

static bool pulse_read(const Campaign *campaign, const Live *v, const Build *build, uint32_t cap,
                       Armor *out) {
    TandemRead read = campaign->read;
    /* Pulse Armor uses armory index 13, profile slot 11. Neither the display mount nor a behavior
     * ID identifies the live row. */
    uintptr_t slot = v->weapon + 0x10 + 13 * 0x480, entry, row, pa;
    int32_t id, physical, variation;
    uint32_t index, limit, again;
    uint8_t which, loaded, state;
    float maximum;
    bool active;
    if (!owned_module(campaign, v, 0x148, PA_TYPE, &pa) || !points_to(read, slot, 0, v->actor)
        || !GET(slot, 0x28, which) || which != 13 || !GET(slot, 0x264, index) || index > 1)
        return false;
    entry = slot + 0x48 + index * 0x110;
    const Weapon *part = weapon(build->part[15]);
    if (!part || !GET(v->gear, 0xf4 + 4 * 11, physical) || physical != part->id
        || !GET(entry, 0, loaded) || !loaded || !points_to(read, pa, 0x40, entry + 8)
        || !GET(entry, 12, id) || id != part->id || !GET(entry, 16, row) || !valid(row) || (row & 3)
        || !GET(row, 4, variation) || variation != part->variation || !GET(row, 0x44c, limit)
        || limit != cap || !GET(pa, 0x60, maximum) || maximum != (float)cap || !GET(pa, 0x7c, state)
        || state > 3 || !GET(pa, 0x84, out->energy) || !energy_ok(out->energy, cap)
        || !pointer(read, v->actor, 0x308, &out->list) || !aura(read, out->list, &active)
        || !points_to(read, v->actor, 0x308, out->list) || !GET(slot, 0x264, again)
        || again != index)
        return false;
    out->pa = pa;
    out->flags = HAS_PA | (active ? PA_ON : 0);
    return true;
}

static Armor armor(const Campaign *campaign, const Live *v, const Build *build) {
    Armor a = {0};
    uint32_t cap = pulse_capacity(build);
    if (cap && !pulse_read(campaign, v, build, cap, &a))
        memset(&a, 0, sizeof(a));
    if (has_barrier(build)) {
        TandemRead read = campaign->read;
        uintptr_t stay;
        float full, value;
        uint8_t on;
        /* Only a matching field that AC6 has already created can have a gauge. Never create one
         * from this observation. */
        if (owned_module(campaign, v, 0x250, STAY_TYPE, &stay) && GET(stay, 0x44, on) && on == 1
            && GET(stay, 0x24, full) && barrier(build, full) && GET(stay, 0x48, value)
            && energy_ok(value, (uint32_t)full)) {
            a.stay = stay;
            a.flags |= HAS_STAY;
            a.capacity = (uint16_t)full;
            a.wall = value;
        }
    }
    return a;
}

static bool receive_armor(const Campaign *campaign, const void *data, size_t n) {
    if (!data || n != sizeof(ArmorSample) || !same_sortie(campaign) || !pair.remote)
        return false;
    ArmorSample f;
    memcpy(&f, data, sizeof(f));
    Combat *s = &pair.combat;
    if (f.format != ARMOR_SCHEMA || f.reserved || f.scene != campaign->scene
        || f.scene != campaign->peer_scene || f.from != pair.peer_epoch || f.to != pair.epoch
        || f.tag != pair.rx.tag || !f.sequence || f.sequence <= s->peer.sequence || !f.flags
        || (f.flags & ~(HAS_PA | PA_ON | HAS_STAY)))
        return false;
    if (f.flags & HAS_PA) {
        uint32_t cap = pulse_capacity(&pair.peer);
        if (!cap || !energy_ok(f.pa, cap))
            return false;
    } else if ((f.flags & PA_ON) || !energy_ok(f.pa, 0))
        return false;
    if (f.flags & HAS_STAY) {
        if (!barrier(&pair.peer, f.stay_capacity) || !energy_ok(f.stay, f.stay_capacity))
            return false;
    } else if (f.stay_capacity || !energy_ok(f.stay, 0))
        return false;

    if (!s->peer.sequence || s->peer.scene != f.scene || campaign->now - s->received > ARMOR_EXPIRY
        || ((s->peer.flags ^ f.flags) & (HAS_PA | PA_ON))) {
        s->changed = campaign->now;
        s->first = f.sequence;
        s->attempted = false;
    }
    s->peer = f;
    s->received = campaign->now;
    return true;
}

static void send_armor(const Campaign *campaign, const Armor *a) {
    Combat *s = &pair.combat;
    if (!campaign->send || !a->flags || s->sent.sequence == UINT32_MAX)
        return;
    uint64_t interval = (a->flags & (PA_ON | HAS_STAY)) ? ARMOR_FAST : ARMOR_IDLE;
    if (s->sent_at && s->sent.scene == campaign->scene && s->sent.flags == a->flags
        && s->sent.stay_capacity == a->capacity && campaign->now - s->sent_at < interval)
        return;
    ArmorSample f = {pair.epoch,
                     pair.peer_epoch,
                     pair.tx.tag,
                     s->sent.sequence + 1,
                     ARMOR_SCHEMA,
                     a->flags,
                     a->capacity,
                     a->energy,
                     a->wall,
                     campaign->scene,
                     0};
    if (campaign->send(BUILD_ARMOR, &f, sizeof(f), false)) {
        s->sent = f;
        s->sent_at = campaign->now;
    }
}

static bool same_armor_owner(const Campaign *campaign, const Live *other, const Armor *target,
                             bool pa) {
    TandemRead read = campaign->read;
    Live check;
    if (!guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)
        || !live(campaign, true, &check) || check.actor != other->actor || check.gear != other->gear
        || check.weapon != other->weapon || compare_deployment(read, &check, &pair.peer) != 0)
        return false;
    Armor a = armor(campaign, &check, &pair.peer);
    if (pa) {
        uintptr_t own;
        return (a.flags & HAS_PA) && a.pa == target->pa && a.list == target->list
               && pointer(read, campaign->self->actor, 0x308, &own) && own != target->list
               && ((a.flags ^ target->flags) & PA_ON) == 0 && a.energy == target->energy;
    }
    return (a.flags & HAS_STAY) && a.stay == target->stay && a.capacity == target->capacity
           && a.wall == target->wall;
}

static bool update_energy(const Campaign *campaign, ReadEnergy set, uintptr_t module, unsigned off,
                          float x) {
    TandemRead read = campaign->read;
    float check;
    /* Pack exactly four little-endian bytes, range-checked against the local part on each pilot's
     * machine. */
    set(module, &x, sizeof(x));
    return GET(module, off, check) && check == x;
}

static void restore_armor(const Campaign *campaign, const Live *other, const Armor *target) {
    Combat *s = &pair.combat;
    const ArmorSample *f = &s->peer;
    if (!f->sequence || s->applied == f->sequence || f->scene != campaign->scene
        || campaign->now - s->received > ARMOR_EXPIRY)
        return;
    bool pulse = (target->flags & f->flags & HAS_PA) != 0;
    bool wall = (target->flags & f->flags & HAS_STAY) != 0 && target->capacity == f->stay_capacity;
    bool desired = (f->flags & PA_ON) != 0;
    bool edge = pulse && ((target->flags ^ f->flags) & PA_ON) != 0 && !s->attempted
                && f->sequence > s->first && campaign->now - s->changed >= GRAPH_GRACE
                && (!desired || f->pa > 0.f);
    bool energy = pulse && f->pa != target->energy;
    bool stay = wall && target->wall != f->stay;
    if (!energy && !stay && !edge) {
        /* Do not restore an older matching sample on a later decay tick.
           A field that did not exist yet may still be born from its shot. */
        if (pulse || wall)
            s->applied = f->sequence;
        return;
    }
    Native api;
    if (!bind_native(campaign, &api))
        return;
    if (stay && same_armor_owner(campaign, other, target, false)) {
        if (!update_energy(campaign, api.stay, target->stay, 0x48, f->stay) && campaign->report)
            campaign->report("assembly-pa-refused", campaign->mission, 2, 0);
    }
    if ((energy || edge) && same_armor_owner(campaign, other, target, true)) {
        if (energy && !update_energy(campaign, api.pa, target->pa, 0x84, f->pa)) {
            if (campaign->report)
                campaign->report("assembly-pa-refused", campaign->mission, 1, 0);
            s->applied = f->sequence;
            return;
        }
        if (edge) {
            /* Give TAE 2/302 first refusal. If multiple fresh samples
               still disagree, derive ONLY the equipped core's type-2
               behavior locally. Do not create a shot or a terminal-death
               protection effect. The engine owns transitions and expiry. */
            TandemRead read = campaign->read;
            uintptr_t game_mode;
            uint32_t mode;
            const TDCore *core = core_for(pair.peer.part[15]);
            int32_t behavior = core ? (desired ? core->on : core->off) : 0;
            bool active;
            if (pointer(read, campaign->image, AC6_SESSION_RVA, &game_mode)
                && GET(game_mode, 0x10, mode) && !mode && behavior > 0
                && assembly_expansion(campaign, true, behavior) && aura(read, target->list, &active)
                && active != desired && points_to(read, other->actor, 0x308, target->list)
                && guest_pair_valid(campaign->image, read, campaign->self, campaign->pin)) {
                s->attempted = true;
                api.core(other->actor, behavior, other->actor);
                bool ok = aura(read, target->list, &active) && active == desired;
                if (campaign->report)
                    campaign->report("assembly-pa-edge", campaign->mission, behavior, ok);
            }
        }
    }
    s->applied = f->sequence;
}

/* Passive diagnostics are intentionally not a combat source. An active
   0x48-byte slot is evidence that AC6 armed a contact, not that it hit
   anything. Reporting an edge never invokes the damage or bullet API.
   The game can both arm and retire a short event between observations. */
static void observe_strikes(const Campaign *campaign, const Live *v, Observation *o, bool remote) {
    TandemRead read = campaign->read;
    uintptr_t damage, first, end;
    if (!owned_module(campaign, v, 0xa0, DAMAGE_TYPE, &damage)
        || !pointer(read, damage, 0x18, &first) || !GET(damage, 0x20, end) || end < first
        || end - first > STRIKE_SLOTS * 0x48 || (end - first) % 0x48)
        return;
    uint8_t data[STRIKE_SLOTS][0x48];
    unsigned n = (unsigned)((end - first) / 0x48);
    if ((n && !field(read, first, 0, data, n * 0x48)) || !points_to(read, damage, 0x18, first)
        || !points_to(read, damage, 0x20, end))
        return;
    for (unsigned i = 0; i < n; ++i) {
        int32_t behavior = 0;
        if (data[i][0] == 1)
            memcpy(&behavior, data[i] + 0x38, 4);
        if (behavior < 0 || behavior >= 200000000)
            behavior = 0;
        if (behavior && behavior != o->armed[i]) {
            int slot = (int)i + 1;
            campaign->report("assembly-strike", campaign->mission, remote ? -slot : slot, behavior);
        }
        o->armed[i] = behavior;
    }
    memset(o->armed + n, 0, (STRIKE_SLOTS - n) * sizeof(*o->armed));
}

static void observe_combat(const Campaign *campaign, const Live *v, const Build *build, bool remote,
                           const Armor *a) {
    if (!campaign->report)
        return;
    Observation *o = &pair.combat.view[remote ? 1 : 0];
    if (o->actor != v->actor) {
        memset(o, 0, sizeof(*o));
        o->actor = v->actor;
    }
    observe_strikes(campaign, v, o, remote);
    if (part_in(td_guards, LENGTH(td_guards), build->part[10])) {
        TandemRead read = campaign->read;
        uintptr_t guard;
        uint8_t flags, held;
        /* Shields occupy the left-back slot. Use its resolved level before AC6 clears the
         * activation pulse. */
        if (owned_module(campaign, v, 0x140, GUARD_TYPE, &guard)
            && points_to(read, guard, 0x78, v->actor) && GET(guard, 0xb8, flags)
            && GET(guard, 0xb0, held)) {
            uint8_t on = (flags | held) & 1u;
            if (!o->seen || o->guard != on)
                campaign->report("assembly-guard", campaign->mission, remote, on);
            o->guard = on;
        }
    }
    if (a->flags != o->armor || (!o->seen && pulse_capacity(build)))
        campaign->report("assembly-armor", campaign->mission, remote, a->flags);
    o->armor = a->flags;
    o->seen = true;
}

static void sync_combat(const Campaign *campaign, const Live *self, const Live *other) {
    Armor local = armor(campaign, self, &pair.local);
    Armor guest = armor(campaign, other, &pair.peer);
    observe_combat(campaign, self, &pair.local, false, &local);
    observe_combat(campaign, other, &pair.peer, true, &guest);
    send_armor(campaign, &local);
    if (guest.flags)
        restore_armor(campaign, other, &guest);
}
