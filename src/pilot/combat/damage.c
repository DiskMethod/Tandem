/* Damage is processed by AC6. During a linked sortie, the same stock AP
   floor as a scripted survival beat is set only inside an ordinary pilot
   hit and removed synchronously. A disabled pilot uses AC6's own neutral
   controller branch. No save, item or currency modification. */
#include "pilot/combat/lifeline.h"
#include "ui/cockpit.h"
#include "runtime/dispatch.h"
#include "assembly/assembly.h"
#include "campaign/campaign.h"
#include "game/vital.h"
#include <stdatomic.h>
extern uint64_t campaign_millis(void);

typedef struct {
    uintptr_t actor, modules, data, damage, ctrl;
    uint64_t handle;
    Vital vital;
} CRPilot;

typedef struct {
    TandemRead read;
    uintptr_t image, manager, world, session;
    CRPilot ac[2];
    uint64_t until, stamp;
    bool down, partner_down, rivals, campaign;
} CRPair;

typedef void (*CRUpdate)(uintptr_t, float);

typedef struct {
    CRUpdate normal, idle;
    uint8_t (*available)(uintptr_t);
    void (*clear)(uintptr_t);
    void (*hit)(uintptr_t, uintptr_t, uintptr_t);
    void (*direct)(uintptr_t, uintptr_t, uintptr_t, uint8_t, uint32_t);
    void (*floor)(uintptr_t, int32_t);
    void (*ap)(uintptr_t, int32_t, uint8_t);
} CRActions;

static CRActions api;
/* Engine/receive serialization only. No wing reader is kept alive by
   this copy. Re-check the local identity before publishing every tick. */
static CRPair local_ko;

/* Serialized game/receive coordinator: one publisher. Concurrent AI,
   pilot control and damage callbacks: read-only. A target query must not
   temporarily turn off the KO guard for a simultaneous incoming hit.
   Ticket bits 0/1: valid and filtering. Bit 2 selects a complete bank.
   The serial advances even for two publications of identical objects. */
enum { CR_OPEN = 1, CR_FILTER = 2, CR_WORDS = sizeof(CRPair) / sizeof(uint64_t) };

_Static_assert(sizeof(CRPair) == CR_WORDS * sizeof(uint64_t) && ATOMIC_LLONG_LOCK_FREE == 2,
               "lock-free pilot snapshot");

typedef struct {
    _Atomic(uint64_t) ticket, bank[2][CR_WORDS];
} CRChannel;

static CRChannel lease, control_ticket;
static atomic_uint ignored[2];
static uint64_t last_filter;
static atomic_uint saved, neutrals, friendly, local_updates;

unsigned recovery_simulation(void) {
    return atomic_load(&local_updates);
}

static uint64_t stamp;
static uint64_t settled;
static CLife life;
static bool loaded;

/* One open latch per *life*, not just per mission. The engine consuming
   the first KO must NOT open a gap for a simultaneous second impact to
   queue a new KO for the checkpoint. Only an actual recovery or attempt
   replacement changes generation. Old callbacks cannot claim a new one.
   Low 3 bits are diagnostic only. No damage callback writes a report. */
#define TD_KO_CHANNEL 1

enum { CR_KNOCKED = 8 };

static atomic_uint_fast64_t knocked;

static void next_pilot_life(void) {
    settled = 0;
    if (++stamp > UINT64_MAX >> 4)
        stamp = 1;
    atomic_store(&knocked, stamp << 4);
}

static uint64_t knockout_id(void) {
    uint64_t value = atomic_load(&knocked);
    return value & CR_KNOCKED ? value >> 4 : 0;
}

static bool latch_ko(uint64_t generation, unsigned route) {
    uint_fast64_t before = generation << 4;
    uint_fast64_t after = before | CR_KNOCKED | (route & 7);
    if (!generation || !atomic_compare_exchange_strong(&knocked, &before, after))
        return false;
    atomic_fetch_add(&saved, 1);
    return true;
}

/* The amount requested is NOT necessarily the amount subtracted. Keep
   only the first owner's confirmed lethal call. Do not write a report
   on the damage thread, block it or attach a later hit to a new life. */
typedef struct {
    uint64_t life;
    uint32_t before, request;
} CRLoss;

static CRLoss cost;
static atomic_flag cost_guard = ATOMIC_FLAG_INIT;

static bool record_ko(uint64_t generation, unsigned path, int32_t before, uint32_t request) {
    if (!latch_ko(generation, path))
        return false;
    if (before > 0 && request >= (uint32_t)before
        && !atomic_flag_test_and_set_explicit(&cost_guard, memory_order_acquire)) {
        if (knockout_id() == generation)
            cost = (CRLoss){generation, (uint32_t)before, request};
        atomic_flag_clear_explicit(&cost_guard, memory_order_release);
    }
    return true;
}

static void report_ko(const Campaign *campaign) {
    if (!life.down || !campaign->report
        || atomic_flag_test_and_set_explicit(&cost_guard, memory_order_acquire))
        return;
    CRLoss sample = cost;
    cost = (CRLoss){0};
    atomic_flag_clear_explicit(&cost_guard, memory_order_release);
    if (sample.life && sample.life == stamp && sample.life == knockout_id())
        campaign->report("pilot.lethal-ap", sample.before, sample.request, campaign->mission);
}

#include "pilot/combat/exposure.inc"
#include "pilot/combat/impact_history.h"
#include "pilot/combat/debit.h"
#include "pilot/combat/down_visual.h"
#include "pilot/combat/hits.inc"
#include "pilot/combat/knockout.inc"

#include "pilot/combat/survival.inc"

void recovery_tick(Campaign *campaign) {
    campaign->owner_ap = PILOT_UNREAD;
    campaign->held_life = 0;
    if (!loaded || !campaign->engine)
        return;
    scope(campaign);
    renew_defeat(campaign);
    report_ko(campaign); /* a concurrent receipt may have missed the first sample */
    ci_take(campaign);
    debit_report(campaign);
    if (!campaign->linked || !campaign->world || !campaign->synced || !campaign->guest
        || !campaign->pin || !player_linked() || !cr_fresh(campaign->now, life.last_seen, CR_LIVE)
        || !(life.latest.flags & CP_VISITOR)) {
        ap_sample.when = 0;
        if (!sustain_local(campaign)
            && (life.down || !campaign->linked || !cr_fresh(campaign->now, life.paired, CR_LEASE)))
            unbind();
        life.confirmed_at = 0;
        life.checkpoint = 0;
        return;
    }
    CRPair v = {.image = campaign->image,
                .read = campaign->read,
                .manager = campaign->self->manager,
                .world = campaign->self->world,
                .session = campaign->pin->session,
                .stamp = stamp,
                .until = campaign->now + CR_LEASE};
    if (!pilot(campaign, &v.ac[0], false) || !pilot(campaign, &v.ac[1], true)
        || !current(&v, &v.ac[0]) || !current(&v, &v.ac[1])) {
        report_zero(campaign, &v);
        if (!sustain_local(campaign))
            unbind();
        life.confirmed_at = 0;
        life.checkpoint = 0;
        return;
    }
    if (!life.ready) {
        campaign->report("pair.ready", campaign->mission, campaign->epoch, campaign->peer_epoch);
        life.ready = true;
    }
    life.paired = campaign->now;
    life.rally_since = 0;
    const CRPilot *me = &v.ac[0], *wing = &v.ac[1];
    observe_knockout(campaign, me);
    v.stamp = stamp;
    ap_sample.when = 0;
    if (!life.down && campaign->mission > 0 && campaign->mission != 9100) {
        campaign->owner_ap = PILOT_POSITIVE;
        /* Active owner's already-validated AP. No added game reads and
           no assumption that the difference is a particular weapon. */
        static uint64_t observed, when;
        static int32_t hp;
        if (campaign->report
            && (observed != stamp
                || (me->vital.current != hp && !cr_fresh(campaign->now, when, 480)))) {
            hp = me->vital.current;
            when = campaign->now;
            observed = stamp;
            campaign->report("pilot.ap", hp, me->vital.maximum, campaign->mission);
        }
        ap_sample.generation = stamp;
        ap_sample.peer = campaign->peer_epoch;
        ap_sample.mission = campaign->mission;
        ap_sample.handle = me->handle;
        ap_sample.actor = me->actor;
        ap_sample.data = me->data;
        ap_sample.maximum = me->vital.maximum;
        ap_sample.positive = me->vital.current;
        ap_sample.when = campaign->now;
    }
    /* The interpolated pose can lag behind a KO by several frames.
       Either fresh owner channel can retire a target immediately. A
       single late pre-KO pose must not clear a current KO beacon. */
    campaign->peer_down =
        campaign->peer_down || (life.latest.flags & CP_DOWN)
        || (life.remote.down && cr_fresh(campaign->now, life.last_notice, CR_LIVE));
    /* A scripted supply heal is not a new attempt. A normal mission
       reload resets life in scope(); only a newly observed team
       checkpoint can release this disabled controller in-place. */
    campaign->down = life.down;
    uint16_t marker = life.down ? story_recovery(campaign) : 0;
    bool practice = campaign->mission == 9100 && life.down && life.practice_return
                    && campaign->now >= life.practice_return;
    bool confirmed = campaign->mission != 9100 && cr_checkpoint(&life, campaign, marker);
    bool allowed =
        life.down && settled != stamp && !campaign->peer_down && campaign->mission != 9100
        && recovery_landing(campaign, life.attempt, confirmed ? marker : 0, life.confirmed_at);
    if ((practice || allowed) && current(&v, me)) {
        int32_t ap = practice ? me->vital.maximum : (me->vital.maximum + 2) / 3;
        if (ap > 1) {
            if (me->vital.current > ap)
                ap = me->vital.current;
            api.ap(me->data, ap, 0);
            Vital check;
            if (vital_read(campaign->image, campaign->read, me->actor, AC6_PLAYER_TYPE, &check)
                && check.current == ap) {
                next_pilot_life();
                v.stamp = stamp;
                life.down = false;
                life.confirmed_at = 0;
                life.checkpoint = 0;
                if (!practice)
                    ++campaign->rescues;
                life.practice_return = 0;
                campaign->notice(practice ? "AC restarted." : "Checkpoint reached. AC back online.",
                                 3000);
                campaign->report("pilot.revive", ap, life.attempt, campaign->mission);
                if (!practice)
                    campaign->report("pilot.checkpoint", campaign->mission, marker, life.attempt);
            }
        }
    }
    /* AP received from the partner may only describe their own AC.
       Zero is held for the game's defeat route, never replayed remotely. */
    if (life.latest.capacity == (unsigned)wing->vital.maximum && life.latest.hp
        && life.latest.hp <= life.latest.capacity && life.latest.hp != (unsigned)wing->vital.current
        && current(&v, wing))
        api.ap(wing->data, (int32_t)life.latest.hp, 0);
    if (cr_fresh(campaign->now, life.impulse_time, 220) && life.mirrored != life.impulse.seq
        && !campaign->peer_down && world_restore_impact(campaign, &life.impulse.gauge))
        life.mirrored = life.impulse.seq;
    v.down = life.down;
    v.partner_down = campaign->peer_down;
    v.campaign = campaign->mission > 0 && campaign->mission != 9100 && !campaign->duel;
    local_ko = v;
    local_ko.ac[1] = (CRPilot){0};
    local_ko.partner_down = false;
    if (campaign->report
        && (!last_filter || !cr_fresh(campaign->now, last_filter, 1700)
            || lease_filter() != (v.campaign && (v.down || v.partner_down)))) {
        unsigned mine = atomic_exchange(&ignored[0], 0), other = atomic_exchange(&ignored[1], 0);
        if (mine || other || v.down || v.partner_down)
            campaign->report("pilot.excluded", mine, other, (unsigned)v.down + 2u * v.partner_down);
        unsigned hidden = atomic_exchange(&crv.hidden, 0),
                 reject = atomic_exchange(&crv.rejected, 0);
        unsigned watching = atomic_exchange(&crv.watching, 0);
        if (watching)
            campaign->report("pilot.viewer-body", watching, life.attempt, campaign->mission);
        unsigned redrawn = atomic_exchange(&crv.redrawn, 0);
        if (redrawn)
            campaign->report("pilot.viewer-rack", redrawn, life.attempt, campaign->mission);
        if (hidden || reject || v.partner_down)
            campaign->report("pilot.presentation", hidden, reject, crv.installed);
        last_filter = campaign->now;
    }
    v.rivals = campaign->friendly_fire || (campaign->mission == 9100 && campaign->duel);
    publish(&v);
    campaign->down = life.down;
    if (life.down)
        campaign->held_life = stamp;
    team(campaign);
}
