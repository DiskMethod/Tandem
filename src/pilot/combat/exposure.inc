/* Read and revoke the targetability lease for this pilot. */
static bool equal(TandemRead read, uintptr_t base, unsigned offset, uintptr_t wanted) {
    uintptr_t p;
    return GET(base, offset, p) && p == wanted;
}

static bool pilot(const Campaign *campaign, CRPilot *p, bool guest) {
    TandemRead read = campaign->read;
    p->actor = guest ? campaign->guest->actor : campaign->self->actor;
    p->handle = guest ? campaign->guest->handle : campaign->pin->local_handle;
    return p->actor && (uint32_t)p->handle != UINT32_MAX && equal(read, p->actor, 8, p->handle)
           && GET(p->actor, 0x320, p->modules) && GET(p->modules, 0, p->data)
           && GET(p->modules, 0xa0, p->damage)
           && equal(read, p->damage, 0, campaign->image + 0x3816528)
           && equal(read, p->damage, 8, p->actor) && GET(p->actor, 0x4710, p->ctrl)
           && equal(read, p->ctrl, 0,
                    campaign->image + (guest ? AC6_NETWORK_CONTROLLER : 0x37e0688u))
           && equal(read, p->ctrl, 0x170, p->actor)
           && (guest ? p->ctrl == campaign->guest->controller.control
                     : p->ctrl == campaign->guest->controller.local_effective)
           && vital_read(campaign->image, read, p->actor, AC6_PLAYER_TYPE, &p->vital)
           && p->vital.current > 0;
}

static bool current(const CRPair *v, const CRPilot *p) {
    TandemRead read = v->read;
    uint32_t active, phase;
    return equal(read, v->image, AC6_SESSION_RVA, v->session) && GET(v->session, 8, active)
           && !active && GET(v->session, 0x10, phase) && !phase
           && equal(read, v->image, AC6_WORLD_RVA, v->world)
           && equal(read, v->image, AC6_CHARS_RVA, v->manager)
           && equal(read, v->manager, 0xa5a0, v->ac[0].actor)
           && equal(read, p->actor, 0, v->image + AC6_PLAYER_TYPE)
           && equal(read, p->actor, 8, p->handle) && equal(read, p->actor, 0x320, p->modules)
           && equal(read, p->modules, 0, p->data) && equal(read, p->data, 8, p->actor)
           && equal(read, p->modules, 0xa0, p->damage) && equal(read, p->damage, 8, p->actor)
           && equal(read, p->actor, 0x4710, p->ctrl) && equal(read, p->ctrl, 0x170, p->actor);
}

static uint64_t lease_ticket(void) {
    return atomic_load_explicit(&lease.ticket, memory_order_acquire);
}

static bool lease_open(void) {
    return (lease_ticket() & CR_OPEN) != 0;
}

static bool lease_filter(void) {
    return (lease_ticket() & CR_FILTER) != 0;
}

static bool read_channel(const CRChannel *bus, CRPair *out) {
    uint64_t words[CR_WORDS];
    /* Never spin on a writer. A concurrent publication gets at most
       two retries. Atomic words also cover a reader descheduled through
       a complete two-bank wrap. Observing any overwritten word acquires
       the intervening ticket; reject before interpreting pointers. */
    for (unsigned pass = 0; pass < 3; pass++) {
        uint64_t ticket = atomic_load_explicit(&bus->ticket, memory_order_acquire);
        if (!(ticket & CR_OPEN))
            return false;
        unsigned bank = (ticket >> 2) & 1;
        for (unsigned j = 0; j < CR_WORDS; j++)
            words[j] = atomic_load_explicit(&bus->bank[bank][j], memory_order_acquire);
        if (atomic_load_explicit(&bus->ticket, memory_order_acquire) != ticket)
            continue;
        memcpy(out, words, sizeof words);
        return out->stamp && campaign_millis() < out->until;
    }
    return false;
}

static bool take(CRPair *out) {
    return read_channel(&lease, out);
}

static void unbind(void) {
    atomic_store_explicit(&lease.ticket, lease_ticket() & ~UINT64_C(3), memory_order_release);
}

static void write_channel(CRChannel *bus, const CRPair *v) {
    uint64_t ticket = (atomic_load_explicit(&bus->ticket, memory_order_acquire) & ~UINT64_C(3)) + 4;
    unsigned bank = (ticket >> 2) & 1;
    uint64_t words[CR_WORDS];
    memcpy(words, v, sizeof words);
    for (unsigned j = 0; j < CR_WORDS; j++)
        atomic_store_explicit(&bus->bank[bank][j], words[j], memory_order_release);
    if (v->campaign && (v->down || v->partner_down))
        ticket |= CR_FILTER;
    atomic_store_explicit(&bus->ticket, ticket | CR_OPEN, memory_order_release);
}

static void publish(const CRPair *v) {
    write_channel(&lease, v);
}

#include "pilot/combat/defeat_control.h"

enum { AI_CHR = 0x37aa458, AI_VALID = 0x5e3be0 };

/* This concerns AI target eligibility, not the actor's death state. Confirm the exact local roster
 * identity before allowing the ordinary candidate update to retire it. */
static uint8_t available_target(uintptr_t object) {
    uint8_t stock = api.available(object);
    CRPair v;
    if (!stock || !lease_filter() || !take(&v) || !v.campaign)
        return stock;
    TandemRead read = v.read;
    uint64_t handle;
    if (!GET(object, 8, handle) || !handle || (uint32_t)handle == UINT32_MAX)
        return stock;
    unsigned side;
    if (v.down && v.ac[0].handle == handle)
        side = 0;
    else if (v.partner_down && v.ac[1].handle == handle)
        side = 1;
    else
        return stock;
    if (!equal(read, object, 0, v.image + AI_CHR) || !current(&v, &v.ac[side])
        || !equal(read, object, 8, handle) || !lease_filter())
        return stock;
    atomic_fetch_add(&ignored[side], 1);
    return 0;
}

static void controls(uintptr_t self, float dt) {
    CRPair v;
    bool primary = take(&v) && self == v.ac[0].ctrl;
    if (primary && dt > 0 && dt <= 1.f)
        atomic_fetch_add(&local_updates, 1);
    if (primary && (v.down || knockout_id() == v.stamp || cockpit_editing()) && isfinite(dt)
        && dt >= 0 && dt <= 1.f && current(&v, &v.ac[0])) {
        /* Filter only the pilot's input path. The pause menu and campaign UI have separate input
         * dispatch. */
        api.clear(self);
        api.idle(self, dt);
        atomic_fetch_add(&neutrals, 1);
    } else if (!primary && isfinite(dt) && dt >= 0 && dt <= 1.f && defeat_idle(self)) {
        api.clear(self);
        api.idle(self, dt);
        atomic_fetch_add_explicit(&defeat_ticks, 1, memory_order_relaxed);
    } else
        api.normal(self, dt);
}
