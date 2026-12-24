#ifndef TANDEM_WORLD_RIVALS_H
#define TANDEM_WORLD_RIVALS_H

/* Opt-in hostility for the two human seats, never via a global "allies
   are enemies" change. The game gives the local and numbered pilots
   different teams: 1 (Host) and 2 (Guest). This is independent of who
   leads the Tandem room. Both teams' interactions with every other team
   are identical. Neither an actor's team nor an attack row is changed.

   Only four pointers to rule objects in .data are borrowed. The game's
   two immutable rule implementations choose flags[1] (ally) or flags[0]
   (enemy), and both retain flags[2] for self. Our object has process
   lifetime, even on a failed rollback. Its default is always the former. */
enum { W_FRIEND = 0x4cb0d80, W_ENEMY = 0x4cb0d88, W_CONSENT_MS = 155 };

static const uint32_t w_cross_seat[] = {0x4cb32e0, 0x4cb33e8, 0x4cb0ec0, 0x4cb0fc8};
typedef uint8_t (*WJudge)(const void *, const uint8_t *, uint8_t);

typedef struct {
    const WJudge *methods;
} WCriterion;

typedef struct {
    TandemRead read;
    uintptr_t image, world, session, manager, flow, roster, rows;
    uintptr_t actor[2], control[2], profile[2], damage;
    uint64_t handle[2], room, epoch, peer;
    uint32_t scene;
} WRivals;

static WRivals w_rivals;
static atomic_flag w_rival_guard = ATOMIC_FLAG_INIT;
static atomic_uint_fast64_t w_deadline;
static atomic_uint w_pair_revision;
static unsigned w_borrowed;
static bool w_enabled;
static unsigned w_duel_status;
static uint64_t w_sight_at;
static unsigned w_sights, w_targeted;

/* An active target points to a target point, not directly to the owning actor. Verify the entire
 * chain twice. */
static uint64_t w_selected(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t system, entry, point, again;
    uint8_t active, flags;
    uint64_t handle, copy;
    if (!GET(campaign->image, 0x4e14790, system) || !GET(system, 0x3180, active) || active != 1
        || !GET(system, 0x3030, entry) || !GET(entry, 0xa0, point) || !GET(point, 0x75, flags)
        || !(flags & 1) || !GET(point, 0x80, handle) || ((handle >> 28) & 15) != 1
        || !GET(point, 0x80, copy) || copy != handle || !GET(entry, 0xa0, again) || again != point
        || !GET(system, 0x3030, again) || again != entry || !GET(system, 0x3180, active)
        || active != 1 || !GET(campaign->image, 0x4e14790, again) || again != system)
        return UINT64_MAX;
    return handle;
}

/* Diagnostics only, no trigger for any hit. Report counts, never a
   local handle or location. Distinguish an ineligible point from a
   candidate rejected later by range, view, stealth or aim selection. */
static void w_sight_sample(const Campaign *campaign) {
    if (!campaign->report || w_recent(campaign->now, w_sight_at, 245))
        return;
    w_sight_at = campaign->now;
    if (w_selected(campaign) == campaign->guest->handle)
        ++w_targeted;
    if (++w_sights % 16)
        return;
    TandemRead read = campaign->read;
    unsigned flags = 0;
    for (unsigned pass = 0; pass < 2; pass++) {
        uintptr_t base, cursor;
        if (!GET(campaign->image, pass ? 0x4e14790 : 0x4e146f8, base) || !GET(base, 0x10, cursor))
            continue;
        for (unsigned j = 0; cursor && j < 256; j++) {
            uintptr_t point = cursor, next;

            struct {
                uint64_t handle;
                uintptr_t next;
            } row;

            if (pass && (!GET(cursor, 0x98, next) || !GET(cursor, 0xa0, point)))
                break;
            if (!GET(point, 0x80, row))
                break;
            if (row.handle == campaign->guest->handle) {
                uint8_t active;
                flags |= pass ? 4u : 1u;
                if (GET(point, 0x75, active) && (active & 1))
                    flags |= pass ? 8u : 2u;
            }
            cursor = pass ? next : row.next;
        }
    }
    campaign->report("npc.sights", flags, w_targeted, w_sights);
}

static uint8_t w_relationship(const void *rule, const uint8_t *flags, uint8_t self) {
    (void)rule;
    if (self)
        return flags[2];
    uint64_t until = atomic_load_explicit(&w_deadline, memory_order_acquire);
    return until && w_clock() < until ? flags[0] : flags[1];
}

static const WJudge w_criterion_methods[] = {w_relationship};
static const WCriterion w_conditional = {w_criterion_methods};

/* No address, value or method selection from traffic. Fail closed if any
   entry was changed by the game or a different extension. */
static bool w_original_rules(uintptr_t image, TandemRead read) {
    uintptr_t rules[2], tables[2];
    uint64_t ally[2], enemy[2];
    return GET(image, W_FRIEND, rules) && rules[0] == image + 0x38400a8
           && rules[1] == image + 0x38400b0 && GET(image, 0x38400a8, tables)
           && tables[0] == image + 0x993050 && tables[1] == image + 0x993060
           && GET(image, 0x993050, ally) && GET(image, 0x993060, enemy)
           && ally[0] == UINT64_C(0x42b60f0574c08445) && ally[1] == UINT64_C(0xccc30142b60fc302)
           && enemy[0] == ally[0] && enemy[1] == UINT64_C(0xf2ccc302b60fc302);
}
#ifdef WORLD_TEST
static uintptr_t w_test_rules[4];
static unsigned w_fail_rule = 4;
#endif
static bool w_exchange_rule(unsigned i, bool install) {
    if (i >= W_COUNT(w_cross_seat))
        return false;
    uintptr_t original = w_image + W_FRIEND, ours = (uintptr_t)&w_conditional;
    uintptr_t prior = install ? original : ours, after = install ? ours : original;
#ifdef WORLD_TEST
    if (w_test_rules[i] != prior || w_fail_rule == i)
        return false;
    w_test_rules[i] = after;
    return true;
#elif defined(_WIN32)
    if (w_image != (uintptr_t)GetModuleHandleW(NULL))
        return false;
    void *volatile *p = (void *volatile *)(w_image + w_cross_seat[i]);
    MEMORY_BASIC_INFORMATION info;
    if (VirtualQuery((const void *)p, &info, sizeof(info)) != sizeof(info)
        || info.State != MEM_COMMIT || info.Type != MEM_IMAGE
        || info.AllocationBase != (void *)w_image
        || (info.Protect != PAGE_READWRITE && info.Protect != PAGE_WRITECOPY
            && !(info.AllocationProtect == PAGE_EXECUTE_WRITECOPY
                 && (info.Protect == PAGE_EXECUTE_READWRITE
                     || info.Protect == PAGE_EXECUTE_WRITECOPY))))
        return false;
    return InterlockedCompareExchangePointer(p, (void *)after, (void *)prior) == (void *)prior;
#else
    (void)prior;
    (void)after;
    return false;
#endif
}

static bool w_rules_are(TandemRead read, bool enabled) {
    uintptr_t rule, want = enabled ? (uintptr_t)&w_conditional : w_image + W_FRIEND;
    for (unsigned i = 0; i < W_COUNT(w_cross_seat); i++)
        if (!GET(w_image, w_cross_seat[i], rule) || rule != want)
            return false;
    return true;
}

static void w_revoke_rivals(void) {
    if (atomic_exchange_explicit(&w_deadline, 0, memory_order_acq_rel))
        atomic_fetch_add_explicit(&w_pair_revision, 1, memory_order_acq_rel);
}

static void w_disarm(void) {
    w_revoke_rivals();
    w_enabled = false;
    w_sight_at = 0;
    w_sights = w_targeted = 0;
    for (unsigned i = 0; i < W_COUNT(w_cross_seat); i++)
        if ((w_borrowed & (1u << i)) && w_exchange_rule(i, false))
            w_borrowed &= ~(1u << i);
}

static bool w_arm(TandemRead read) {
    if (w_enabled)
        return w_rules_are(read, true);
    if (w_borrowed || !w_original_rules(w_image, read) || !w_rules_are(read, false))
        return false;
    for (unsigned i = 0; i < W_COUNT(w_cross_seat); i++) {
        if (!w_exchange_rule(i, true))
            return false;
        w_borrowed |= 1u << i;
    }
    w_enabled = w_rules_are(read, true);
    return w_enabled;
}

/* Roster order is not bucket order. Revalidate both independently, plus
   the offline scene and both profile/control owners, including at impact. */
static bool w_rival_pair(const WRivals *v) {
    TandemRead read = v->read;
    uintptr_t p, participants[2];
    uint32_t a, phase;

    struct {
        uint64_t handle;
        uint32_t role;
        uint8_t other[20];
    } roster[9];

    struct {
        uintptr_t type;
        uint64_t key;
        uint32_t count, pad;
        uintptr_t rows;
    } bucket;

    WSlot rows[9];
    if (!read || !GET(v->image, AC6_SESSION_RVA, p) || p != v->session || !GET(p, 8, a) || a
        || !GET(p, 0x10, phase) || phase || !GET(p, 0x68, participants)
        || participants[0] != participants[1] || !GET(v->image, AC6_WORLD_RVA, p) || p != v->world
        || !GET(v->image, AC6_FLOW_RVA, p) || p != v->flow || !GET(v->flow, 0xe88, p)
        || p != v->roster || !GET(p, 0x20, roster) || !GET(v->image, AC6_CHARS_RVA, p)
        || p != v->manager || !GET(p, 0xa5a0, p) || p != v->actor[0]
        || !GET(v->manager, 0x6538, bucket) || bucket.type != v->image + AC6_PLAYER_BUCKET_TYPE
        || (uint32_t)bucket.key > 255 || bucket.count != 9 || bucket.rows != v->rows
        || !GET(v->rows, 0, rows))
        return false;
    uint64_t local = UINT64_C(0xffffffff10000000) | ((uint64_t)(uint32_t)bucket.key << 20);
    unsigned guest = (unsigned)(v->handle[1] & 0xfffff), found = 0;
    if (!guest || guest >= 9 || v->handle[0] != local || v->handle[1] != (local | guest))
        return false;
    for (unsigned k = 0; k < 9; k++) {
        if (rows[k].actor != (k == 0 ? v->actor[0] : k == guest ? v->actor[1] : 0))
            return false;
        if ((uint32_t)roster[k].handle == UINT32_MAX)
            continue;
        unsigned role = roster[k].role;
        if (role > 1 || roster[k].handle != v->handle[role] || (found & (1u << role)))
            return false;
        found |= 1u << role;
    }
    if (found != 3)
        return false;
    for (unsigned k = 0; k < 2; k++) {
        uintptr_t actor = v->actor[k];
        WHead h;
        WState state;

        struct {
            uint32_t role, pad;
            uintptr_t team;
            uint8_t tag;
        } r;

        if (!GET(actor, 0, h) || h.table != v->image + AC6_PLAYER_TYPE || h.id != v->handle[k]
            || h.slot != v->rows + (k ? guest * 16 : 0) || !GET(actor, 0x90, r) || r.role != k
            || r.team != v->image + 0x37766e8 || r.tag != k + 1 || !GET(actor, 0x320, state)
            || (state.retiring & 0x40) || (state.ended & 0x27) || !GET(actor, 0x4700, p)
            || p != v->profile[k] || !GET(actor, 0x4710, p) || p != v->control[k] || !GET(p, 0, p)
            || p != v->image + (k ? AC6_NETWORK_CONTROLLER : 0x37e0688u)
            || !GET(v->control[k], 0x170, p) || p != actor)
            return false;
        if (!k
            && (!GET(state.modules, 0xa0, p) || p != v->damage
                || !w_owned(v->image, read, p, W_AC_DAMAGE, actor)))
            return false;
    }
    return GET(v->profile[1], 8, a) && a == 1 && GET(v->flow, 0xe88, p) && p == v->roster
           && GET(v->image, AC6_SESSION_RVA, p) && p == v->session;
}

bool world_rival(uintptr_t damage, uintptr_t source) {
    if (!damage || !source || atomic_load_explicit(&w_deadline, memory_order_acquire) <= w_clock()
        || atomic_flag_test_and_set_explicit(&w_rival_guard, memory_order_acquire))
        return false;
    unsigned revision = atomic_load_explicit(&w_pair_revision, memory_order_acquire);
    WRivals v = w_rivals;
    atomic_flag_clear_explicit(&w_rival_guard, memory_order_release);
    if (source != v.actor[1] || damage != v.damage)
        return false;
    if (!w_rival_pair(&v) || !w_rules_are(v.read, true)) {
        w_revoke_rivals();
        return false;
    }
    return atomic_load_explicit(&w_deadline, memory_order_acquire) > w_clock()
           && atomic_load_explicit(&w_pair_revision, memory_order_acquire) == revision;
}

static unsigned w_rival_tick(const Campaign *campaign) {
    const GuestSeat *pin = campaign->pin;
    const CandidateIdentity *guest = campaign->guest;
    TandemRead read = campaign->read;
    if (!campaign->friendly_fire && !(campaign->duel && campaign->mission == 9100))
        return 0;
    if (campaign->down || campaign->peer_down || campaign->scene != campaign->peer_scene
        || !campaign->engine || !pin || campaign->state->gate != GATE_INACTIVE
        || campaign->state->world.slots != SLOTS_PAIR || campaign->state->world.roster != ROWS_PAIR
        || campaign->state->secondary != SECONDARY_CANDIDATE
        || campaign->state->controller != CONTROL_NUMBERED || guest->binding.kind != BIND_NUMBERED
        || guest->controller.shape != CONTROL_NUMBERED || pin->actor != campaign->self->actor
        || pin->manager != campaign->self->manager || pin->world != campaign->self->world
        || pin->slot != guest->data || guest->roster != pin->roster || guest->data_id != 1)
        return 2;
    WRivals v = {.image = campaign->image,
                 .read = read,
                 .world = pin->world,
                 .session = pin->session,
                 .manager = pin->manager,
                 .flow = pin->flow,
                 .roster = pin->roster,
                 .rows = guest->rows,
                 .actor = {pin->actor, guest->actor},
                 .control = {guest->controller.local_effective, guest->controller.control},
                 .profile = {pin->primary, pin->slot},
                 .handle = {pin->local_handle, guest->handle},
                 .room = campaign->room,
                 .epoch = campaign->epoch,
                 .peer = campaign->peer_epoch,
                 .scene = campaign->scene};
    uintptr_t modules;
    if (!GET(pin->actor, 0x320, modules) || !GET(modules, 0xa0, v.damage) || !w_rival_pair(&v))
        return 3;
    if (!w_arm(read))
        return 4;
    if (atomic_flag_test_and_set_explicit(&w_rival_guard, memory_order_acquire))
        return 5;
    if (w_rivals.actor[0] != v.actor[0] || w_rivals.actor[1] != v.actor[1]
        || w_rivals.handle[0] != v.handle[0] || w_rivals.handle[1] != v.handle[1]
        || w_rivals.damage != v.damage || w_rivals.room != v.room || w_rivals.scene != v.scene
        || w_rivals.epoch != v.epoch || w_rivals.peer != v.peer)
        w_revoke_rivals();
    w_rivals = v;
    atomic_store_explicit(&w_deadline, w_clock() + W_CONSENT_MS, memory_order_release);
    atomic_flag_clear_explicit(&w_rival_guard, memory_order_release);
    /* The native check still honors any temporary allegiance override. */
    if (w_path.opponents(v.actor[0], v.actor[1]) != 1
        || w_path.opponents(v.actor[1], v.actor[0]) != 1)
        return 6;
    return 1;
}

static void w_rival_update(const Campaign *campaign) {
    unsigned status = w_rival_tick(campaign);
    if (status != 1)
        w_disarm();
    else
        w_sight_sample(campaign);
    if (campaign->report && status != w_duel_status)
        campaign->report("npc.rivals", status, campaign->mission, w_borrowed);
    w_duel_status = status;
}
#endif
