#ifndef TANDEM_CHARGE_AUTHORITY_H
#define TANDEM_CHARGE_AUTHORITY_H

/* AC6 has separate AP and Pulse Armor consumers. Taking the NET
   movement branch does not change the shield's NPC damage role.
   Only the actor that already accepted this host gauge may defer its
   own prediction. No rollback to an arbitrary value from a packet. */
typedef struct {
    _Atomic(uint64_t) handle, read_at, levels;
    atomic_uintptr_t module;
    atomic_uint version, revision;
} ChargeReceipt;

typedef struct {
    uintptr_t module;
    unsigned index, version;
    float before, capacity;
    uint8_t state;
} ChargePrediction;

static ChargeReceipt charge_receipts[W_MAX];
static atomic_uint charge_guarded, charge_conflict;
static _Atomic(uint64_t) charge_changed[W_MAX];

static inline uint64_t charge_bits(float capacity, float level) {
    uint32_t a, b;
    memcpy(&a, &capacity, 4);
    memcpy(&b, &level, 4);
    return ((uint64_t)a << 32) | b;
}

/* The serialized world update is the only publisher. A collision
   reads a version twice; a conflicting read always stays native. */
static void charge_forget(unsigned i) {
    if (i >= W_MAX)
        return;
    ChargeReceipt *x = charge_receipts + i;
    if (!atomic_load(&x->read_at))
        return;
    atomic_fetch_add(&x->version, 1);
    atomic_store(&x->read_at, 0);
    atomic_fetch_add(&x->version, 1);
}

static void charge_confirm(unsigned i, uint64_t handle, uintptr_t module, uint64_t when,
                           unsigned revision, float capacity, float level) {
    if (i >= W_MAX || !handle || !module || !when || !(level > 0.f && level <= capacity))
        return;
    ChargeReceipt *x = charge_receipts + i;
    atomic_fetch_add(&x->version, 1);
    atomic_store(&x->handle, handle);
    atomic_store(&x->module, module);
    atomic_store(&x->read_at, when);
    atomic_store(&x->levels, charge_bits(capacity, level));
    atomic_store(&x->revision, revision);
    atomic_fetch_add(&x->version, 1);
}

static inline bool charge_live(const WContact *contact, const ChargePrediction *t) {
    const ChargeReceipt *r = charge_receipts + t->index;
    return t->module && contact->revision == atomic_load(&w_revision)
           && wc_matches(t->index, contact->ref.handle)
           && atomic_load(&r->revision) == contact->revision
           && atomic_load(&r->handle) == contact->ref.handle && atomic_load(&r->module) == t->module
           && w_recent(wc_now(), atomic_load(&r->read_at), W_AUTH_MS)
           && atomic_load(&r->levels) == charge_bits(t->capacity, t->before)
           && atomic_load(&r->version) == t->version;
}

static ChargePrediction charge_pre(const WContact *contact) {
    const WRef *actor_ref = &contact->ref;
    if (!contact->pilot_contact || contact->inherited || contact->referral
        || actor_ref->map >= W_MAPS || actor_ref->index >= w_maps[actor_ref->map].count
        || !w_path.barrier_read || !w_path.barrier_write)
        return (ChargePrediction){0};
    unsigned i = w_maps[actor_ref->map].first + actor_ref->index;
    const ChargeReceipt *s = charge_receipts + i;
    ChargePrediction a = {.index = i, .version = atomic_load(&s->version)};
    TandemRead read = contact->read;
    if ((a.version & 1u) || !atomic_load(&s->read_at) || !GET(actor_ref->modules, 0x148, a.module)
        || !w_owned(w_image, read, a.module, W_BARRIER, actor_ref->actor)
        || !GET(a.module, 0x60, a.capacity) || !GET(a.module, 0x84, a.before)
        || !(a.before > 0 && a.before <= a.capacity && a.capacity <= 1.e7f)
        || !GET(a.module, 0x7c, a.state) || a.state > 3 || a.state == 1
        || !av_identity(actor_ref, read) || !charge_live(contact, &a))
        return (ChargePrediction){0};
    return a;
}

static void charge_post(const WContact *contact, const ChargePrediction *a) {
    if (!a->module)
        return;
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    uintptr_t module;
    int32_t hp;
    float cap, value, again;
    uint8_t state;
    if (!charge_live(contact, a) || !GET(actor_ref->modules, 0x148, module) || module != a->module
        || !w_owned(w_image, read, module, W_BARRIER, actor_ref->actor) || !GET(module, 0x60, cap)
        || cap != a->capacity || !GET(module, 0x84, value)
        || !(value >= -.000101f && value < a->before))
        return;
    /* Never revive a body or replace a native transition. Only defer
       the synchronous scalar debit, before the next native mode tick.
       Leave all timed contact effects, timers, attribution and state
       transitions to the engine and the existing event coordinator. */
    _Alignas(16) uint8_t temporary[0x90] = {0}, encoded[16] = {0};
    memcpy(temporary + 0x84, &a->before, 4);
    uint32_t used = 0;
    if (w_path.barrier_write(temporary, encoded, sizeof encoded, &used) && used == 4
        && !memcmp(encoded, &a->before, 4) && av_identity(actor_ref, read)
        && GET(actor_ref->data, 0x278, hp) && hp > 0 && hp == contact->before.ap.current
        && GET(actor_ref->modules, 0x148, module) && module == a->module && GET(module, 0x7c, state)
        && state == a->state && GET(module, 0x84, again) && again == value && GET(module, 0x60, cap)
        && cap == a->capacity && charge_live(contact, a)
        && w_path.barrier_read(module, encoded, used) && GET(module, 0x84, again)
        && again == a->before)
        atomic_fetch_add(&charge_guarded, 1);
    else
        atomic_fetch_add(&charge_conflict, 1);
}
#endif
