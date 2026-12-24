#ifndef TANDEM_WORLD_CONTACT_H
#define TANDEM_WORLD_CONTACT_H
#include "world/engine.h"
#include "pilot/pilot.h"
#include <stdatomic.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/* AC6 owns every collision. No message calls this path and the mod never
   creates a damage object, supplies a hit amount or changes the attacker.
   The global slots are immutable passthroughs unless an exact, local,
   in-world proof grants a short lease. The actor's other operations keep
   their engine-owned dispatch; no AOI/virtual engine code is replaced. */
typedef struct {
    uintptr_t image;
    TandemRead read;
    TandemIdentity pilot;
    CandidateIdentity partner;
    ActiveMaps maps;
    unsigned count;
    int32_t mission;
    bool host, peer_down;
    uint8_t ranks[5];
    uint64_t expires;
    const StagedGroup *staged;
    WArea areas[W_MAPS];
} WLease;

typedef struct {
    WRef ref, receiver;
    TandemRead read;
    unsigned referral;
    bool inherited, pilot_contact;
    WLive before;
    unsigned revision;
    uintptr_t hit;
    uintptr_t primary, profile;
    uint64_t shooter, expiry;
    uint8_t ranks[5];
} WContact;

typedef struct {
    WLive observed;
    uint64_t handle, at;
    unsigned index, revision;
    uint8_t pilots;
} WSignal;

enum WDispatch { W_ORIGINAL, W_HOST_HIT, W_GUARDED, W_DUPLICATE, W_WATCH, W_OBSERVE, W_DORMANT };

/* Covers a full map seat table even when a wave is killed in one update. */
enum { W_CUES = 256 };

static WSignal w_signals[W_CUES];
static unsigned w_signals_in;
static WLease w_lease;

/* Local, brief permission for a named script component that AC6 is
   actually testing for zero AP. No ordinary NPCs, escorts or pilots. */
typedef struct {
    uint64_t handle, until;
    unsigned revision;
} WStepLease;

static WStepLease w_step_lease[W_COUNT(w_proxies)];
static _Atomic(uint64_t) w_protected[W_MAX]; /* local body only, paired with a dated receipt */
static atomic_flag w_guard = ATOMIC_FLAG_INIT;
static atomic_bool w_live_lease;
static atomic_uint w_revision, w_collisions, w_observed_loss, w_floor_events;
static atomic_uint w_indirect, w_loss_seen, w_end_seen;
static atomic_uint w_before_scan;
static WEngine w_path;
static uintptr_t w_image;
static bool w_installed[2];

#ifdef WORLD_TEST
static uint64_t w_test_time;

static uint64_t w_clock(void) {
    return w_test_time;
}
#elif defined(_WIN32)
static uint64_t w_clock(void) {
    return GetTickCount64();
}
#else
static uint64_t w_clock(void) {
    return 0;
}
#endif

static void w_cancel(void) {
    if (atomic_exchange_explicit(&w_live_lease, false, memory_order_acq_rel))
        atomic_fetch_add_explicit(&w_revision, 1, memory_order_acq_rel);
}

#include "world/controller/combat/coverage.h"
#include "world/combat/release.h"
#include "world/combat/credits.h"
#include "world/movement/tuning.h"
#include "world/actors/referrals.h"

/* An enabled body in the map is not necessarily an encounter. Require
   both a locally authored, not-yet-released group and an independently
   disabled controller on this exact placement. Read the same enable bit
   as the native order verifier; missing or changing proof is stock. */
static bool w_staged_member(const StagedGroup *g, unsigned index) {
    if (g && g->count <= W_COUNT(g->slot))
        for (unsigned j = 0; j < g->count; j++)
            if (g->slot[j] == index)
                return true;
    return false;
}

static bool w_dormant(const Campaign *campaign, const WRef *actor_ref, unsigned i) {
    if (!w_staged_member(campaign->staged, i) || actor_ref->ac || actor_ref->map >= W_MAPS
        || w_maps[actor_ref->map].first + actor_ref->index != i || !valid(actor_ref->control))
        return false;
    TandemRead read = campaign->read;
    uintptr_t actor, control, table;
    uint64_t handle;
    uint8_t ai, again;
    return GET(actor_ref->control, 0x118, ai) && !(ai & 1) && GET(actor_ref->actor, 0x80, control)
           && control == actor_ref->control && GET(control, 0, table)
           && table == campaign->image + W_CAI && GET(control, 0x10, actor)
           && actor == actor_ref->actor && GET(actor, 8, handle) && handle == actor_ref->handle
           && GET(actor_ref->slot, 0, actor) && actor == actor_ref->actor
           && GET(control, 0x118, again) && again == ai;
}

static enum WDispatch w_claim(unsigned ac, uintptr_t damage, uintptr_t source, uintptr_t hit,
                              WContact *out, uintptr_t caller) {
    if (!atomic_load_explicit(&w_live_lease, memory_order_acquire) || !valid(damage) || !valid(hit)
        || atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return W_ORIGINAL;
    const unsigned revision = atomic_load_explicit(&w_revision, memory_order_acquire);
    bool ready =
        w_lease.count && w_lease.count <= W_MAPS && w_lease.expires > w_clock() && w_lease.read;
    WLease local;
    if (ready)
        memcpy(&local, &w_lease, offsetof(WLease, areas) + w_lease.count * sizeof(WArea));
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    if (!ready)
        return W_ORIGINAL;

    TandemRead read = local.read;
    Campaign campaign = {.image = local.image,
                         .read = read,
                         .self = &local.pilot,
                         .guest = &local.partner,
                         .staged = local.staged};
    uintptr_t actor, slot;
    uint8_t exceptional;
    if (!GET(damage, 8, actor) || !valid(actor) || actor == local.partner.actor || actor == source
        || !GET(hit, 0x288, exceptional) || exceptional)
        return W_ORIGINAL;
    if (ac && (!GET(hit, 0x17d, exceptional) || (exceptional & 8)))
        return W_ORIGINAL;
    if (actor == local.pilot.actor)
        return ac && !local.host
                       && w_direct(&local, &campaign, revision, damage, source, hit, actor)
                   ? W_DUPLICATE
                   : W_ORIGINAL;
    if (!GET(actor, 0x10, slot) || !valid(slot) || !w_anchors(&campaign))
        return W_ORIGINAL;
    for (unsigned i = 0; i < local.count; i++) {
        const WArea *area = &local.areas[i];
        if (area->map >= W_MAPS || slot < area->slots)
            continue;
        uintptr_t delta = slot - area->slots;
        if (delta % 16 || delta / 16 >= w_maps[area->map].count)
            continue;
        WSlot row;
        WRef actor_ref;
        WLive live;
        unsigned index = w_maps[area->map].first + (unsigned)(delta / 16);
        const WProxy *endpoint = w_proxy(index);
        if (endpoint) {
            /* Only a short lease already resolved on the engine thread.
               No direct script lookup from inside the collision sink. */
            if (ac || !w_area_same(campaign.image, read, &local.maps, area)
                || w_probe_endpoint(&campaign, area, endpoint, &actor_ref, &live) != WE_OK
                || actor_ref.actor != actor
                || !w_area_same(campaign.image, read, &local.maps, area))
                return W_ORIGINAL;
        } else if (!w_area_same(campaign.image, read, &local.maps, area) || !GET(slot, 0, row)
                   || row.actor != actor
                   || !w_bind(&campaign, area, (unsigned)(delta / 16), &row, &actor_ref)
                   || !w_live(&campaign, &actor_ref, &live)
                   || !w_area_same(campaign.image, read, &local.maps, area))
            return W_ORIGINAL;
        if (actor_ref.ac != ac || actor_ref.damage != damage || !w_playing(&live)
            || (live.blocked & 1))
            return W_ORIGINAL;
        /* Do not spend AP on a parked body even on the copy which can
           normally author damage. Not a floor, repair, or synthetic hit.
           Only a direct pilot source, never another actor or a proxy. */
        bool pilot = source == local.pilot.actor, partner = source == local.partner.actor;
        if (!ac && !endpoint && (pilot || partner) && w_dormant(&campaign, &actor_ref, index)) {
            if (!atomic_load_explicit(&w_live_lease, memory_order_acquire)
                || revision != atomic_load_explicit(&w_revision, memory_order_acquire)
                || local.expires <= w_clock())
                return W_ORIGINAL;
            return W_DORMANT;
        }
        if (!local.host || endpoint) {
            /* Wing floors, and both roles for attached endpoints, require
               the exact incarnation verified in the latest publication. */
            if (!wc_matches(index, actor_ref.handle)) {
                /* Observe a local contact for a previously identified
                   ordinary body even when it has no current AP lease.
                   This is a plain native dispatch, never authority. */
                if (!local.host && !ac && !endpoint && pilot && revision == atomic_load(&w_revision)
                    && atomic_load(&w_live_lease))
                    *out = (WContact){.ref = actor_ref,
                                      .read = read,
                                      .before = live,
                                      .revision = revision,
                                      .hit = hit,
                                      .pilot_contact = true};
                return W_ORIGINAL;
            }
            if (!local.host && endpoint && source == local.pilot.actor) {
                if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
                    return W_ORIGINAL;
                const WStepLease *v = w_step_lease + (endpoint - w_proxies);
                bool original = v->handle == actor_ref.handle && v->revision == revision
                                && v->until > w_clock();
                atomic_flag_clear_explicit(&w_guard, memory_order_release);
                if (original)
                    return W_ORIGINAL;
            }
        }
        /* Native NPC-vs-NPC and environmental outcomes matter too. A
           disappearing escort can leave the map between two polls. Keep
           these contacts strictly stock: no role change, no pilot credit. */
        bool child = local.host && partner && endpoint && w_forward
                     && w_inherited(read, caller, &actor_ref, source, hit, revision);
        /* An ordinary passive recipient need not itself be hostile.
           Authorization is for one synchronous handoff from the exact
           enemy controller; it is not a standing override for neutrals. */
        if (local.host && partner && w_forward && endpoint && w_forward->endpoint.actor == actor
            && !child)
            return W_ORIGINAL;
        bool passive =
            local.host
            && ((!pilot && !partner) || (!child && !w_hostile(read, local.pilot.actor, actor)));
        const WReferral *referral = NULL;
        WRef target = {0};
        bool watch = local.host && !passive && source == local.pilot.actor;
        if (local.host && !watch && !passive) {
            /* Only the proven role matrix cell: assigned remote human to
               locally owned map actor. Do not change a fall, another pilot,
               mission-script damage, or an unclassified linked hit. */
            uint64_t linked;
            uintptr_t status;
            uint8_t check;
            if (local.peer_down && !child
                && !w_direct(&local, &campaign, revision, damage, source, hit, actor)) {
                atomic_fetch_add_explicit(&w_unproven, 1, memory_order_relaxed);
                return W_ORIGINAL;
            }
            if (!GET(damage, 0x230, linked) || !GET(actor_ref.status, 0x10, status)
                || !GET(status, 0x68, check) || !GET(actor_ref.effect, 0x10c, check)
                || w_path.role(source) != 2 || w_path.role(actor) != (ac ? 3 : 5))
                return W_ORIGINAL;
            if ((uint32_t)linked != UINT32_MAX) {
                if (ac || endpoint || !w_unreferred(read, hit)
                    || !(referral = w_referral(&local, &campaign, area, index, linked, &target)))
                    return W_ORIGINAL;
            }
        }
        if (!atomic_load_explicit(&w_live_lease, memory_order_acquire)
            || revision != atomic_load_explicit(&w_revision, memory_order_acquire)
            || local.expires <= w_clock())
            return W_ORIGINAL;
        if ((!local.host || endpoint) && !wc_matches(index, actor_ref.handle))
            return W_ORIGINAL;
        *out = (WContact){.ref = actor_ref,
                          .read = read,
                          .before = live,
                          .revision = revision,
                          .hit = hit,
                          .pilot_contact = !endpoint && (pilot || partner)};
        if (passive)
            return W_OBSERVE;
        if (child) {
            w_forward->seen = true;
            out->inherited = true;
        }
        if (referral) {
            out->receiver = target;
            out->referral = (unsigned)(referral - w_referrals) + 1;
            out->expiry = local.expires;
        }
        if (local.host && !watch && !child && local.partner.data
            && memcmp(local.ranks, (uint8_t[5]){0}, 5)) {
            out->shooter = local.partner.handle;
            out->expiry = local.expires;
            out->primary = local.pilot.actor;
            out->profile = local.partner.data;
            memcpy(out->ranks, local.ranks, sizeof(out->ranks));
        }
        if (local.host && !watch && !child && local.peer_down)
            atomic_fetch_add_explicit(&w_landing, 1, memory_order_relaxed);
        return watch ? W_WATCH : local.host ? W_HOST_HIT : W_GUARDED;
    }
    return W_ORIGINAL;
}

/* A body can leave the draw pool before the next scan. Preserve the
   game-observed terminal edge only if the post-contact AP AND death bit
   already agree for that same owner. A nonterminal cue only promotes a
   fresh game-thread sample. It is never used as a damage amount. */
static void w_observe_contact(const WContact *contact, enum WDispatch kind) {
    const WRef *actor_ref = &contact->ref;
    TandemRead read = contact->read;
    uintptr_t owner;
    uint64_t handle;
    WLive result = contact->before;
    bool wing = kind == W_HOST_HIT;
    if (kind == W_OBSERVE)
        atomic_fetch_add_explicit(&w_indirect, 1, memory_order_relaxed);
    if (!GET(actor_ref->damage, 8, owner) || owner != actor_ref->actor || !GET(owner, 8, handle)
        || handle != actor_ref->handle || !GET(actor_ref->actor, 0x320, owner)
        || owner != actor_ref->modules || !GET(owner, 0xa0, owner) || owner != actor_ref->damage
        || !GET(actor_ref->modules, 0, owner) || owner != actor_ref->data
        || !GET(actor_ref->data, 8, owner) || owner != actor_ref->actor
        || !GET(actor_ref->data, 0x278, result.ap) || result.ap.current < 0
        || result.ap.current > result.ap.maximum || contact->before.ap.maximum != result.ap.maximum
        || contact->before.ap.base != result.ap.base || !GET(actor_ref->actor, 0x366, result.ended)
        || !GET(actor_ref->actor, 8, handle) || handle != actor_ref->handle)
        return;
    if (kind != W_OBSERVE)
        w_record_collision(contact, &result, wing);
    if (result.ap.current >= contact->before.ap.current)
        return;
    if (wing)
        atomic_fetch_add_explicit(&w_observed_loss, 1, memory_order_relaxed);
    WSignal signal = {result,
                      handle,
                      w_clock(),
                      w_maps[actor_ref->map].first + actor_ref->index,
                      contact->revision,
                      (uint8_t)(kind == W_OBSERVE ? 0
                                : wing            ? 2
                                                  : 1)};
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return;
    if (atomic_load_explicit(&w_live_lease, memory_order_acquire) && w_lease.host
        && w_lease.expires > signal.at
        && contact->revision == atomic_load_explicit(&w_revision, memory_order_acquire)) {
        if (kind == W_OBSERVE) {
            atomic_fetch_add_explicit(&w_loss_seen, 1, memory_order_relaxed);
            if (!result.ap.current) {
                WCredit *credit = w_run.credit + signal.index;
                if (credit->actor == actor_ref->actor && credit->handle == actor_ref->handle) {
                    credit->finisher = 0;
                    credit->zero_at = 0;
                }
                if (result.ended & 7)
                    atomic_fetch_add_explicit(&w_end_seen, 1, memory_order_relaxed);
            }
        }
        unsigned j = 0;
        while (j < w_signals_in && w_signals[j].index != signal.index)
            j++;
        if (j < W_CUES) {
            if (j < w_signals_in && signal.revision == w_signals[j].revision
                && signal.handle == w_signals[j].handle
                && w_recent(signal.at, w_signals[j].at, W_AUTH_MS))
                signal.pilots |= w_signals[j].pilots;
            w_signals[j] = signal;
            if (j == w_signals_in)
                w_signals_in++;
        }
    }
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
}

#include "world/controller/combat/vital.h"
#include "world/combat/charge_authority.h"

/* Let the actual AC6 parent do its normal prediction and transfer.
   Re-check the 2 -> 5 prediction cell AFTER the primary, so a special
   route or a changed owner can never price the parent twice. */
static void w_forward_cost(const WContact *contact, uintptr_t source) {
    const WReferral *r = w_referrals + contact->referral - 1;
    WForward frame = {.endpoint = contact->receiver,
                      .rule = r,
                      .original = contact->hit,
                      .source = source,
                      .expires = contact->expiry,
                      .revision = contact->revision};
    TandemRead read = contact->read;
    uint64_t link, owner;
    uintptr_t actor;
    if (w_forward || contact->expiry <= w_clock() || contact->revision != atomic_load(&w_revision)
        || !atomic_load(&w_live_lease) || !GET(contact->ref.damage, 8, actor)
        || actor != contact->ref.actor || !GET(contact->ref.actor, 8, owner)
        || owner != contact->ref.handle || !GET(contact->ref.damage, 0x230, link)
        || link != contact->receiver.handle || !GET(contact->receiver.actor, 8, owner)
        || owner != link || !w_unreferred(read, contact->hit)
        || !w_read_cost(read, contact->hit, &frame) || w_path.role(source) != 2
        || w_path.role(contact->ref.actor) != 5) {
        w_referral_note(r, 5);
        return;
    }
    w_referral_note(r, 0);
    if (frame.ap > 0)
        w_referral_note(r, 1);
    w_forward = &frame;
    w_path.hit[0](contact->ref.damage, source, contact->hit);
    w_forward = NULL;
    if (!frame.seen)
        w_referral_note(r, 5);
}

#include "world/controller/combat/contacts.h"

static inline void oc_settle(unsigned ac, uintptr_t damage, uintptr_t source, uintptr_t hit,
                             WContact contact, enum WDispatch d) {
    if (d == W_DORMANT) {
        atomic_fetch_add_explicit(&w_before_scan, 1, memory_order_relaxed);
        return;
    }
    if (d == W_DUPLICATE) {
        atomic_fetch_add_explicit(&w_dropped, 1, memory_order_relaxed);
        return;
    }
    if (d == W_ORIGINAL || d == W_WATCH || d == W_OBSERVE) {
        if (!ac || !recovery_contact(damage, source, hit))
            w_path.hit[ac](damage, source, hit);
        if (d != W_ORIGINAL)
            w_observe_contact(&contact, d);
        return;
    }
    if (d == W_GUARDED) {
        ChargePrediction shield = charge_pre(&contact);
        enum AVShape borrowed = av_borrow(&contact);
        w_path.hit[ac](damage, source, hit);
        av_return(&contact, borrowed);
        charge_post(&contact, &shield);
        return;
    }
    if (contact.referral) {
        /* No shadow tally for the shell and its receiver: only count
           real damage lost on the authored recipient below. */
        w_resolve_wing_hit(&contact, source);
        w_forward_cost(&contact, source);
        return;
    }
    atomic_fetch_add_explicit(&w_collisions, 1, memory_order_relaxed);
    /* Exactly one invocation of the ordinary non-predicted AC6 sink,
       preserving all result arguments, armor, stagger and AP checks. */
    w_resolve_wing_hit(&contact, source);
    if (contact.inherited && w_forward) {
        TandemRead read = contact.read;
        int32_t ap;
        w_referral_note(w_forward->rule, 2);
        if (GET(contact.ref.data, 0x278, ap) && ap >= 0 && ap < contact.before.ap.current)
            w_referral_note(w_forward->rule, 3);
    }
    w_observe_contact(&contact, W_HOST_HIT);
}

static void w_contact(unsigned ac, uintptr_t damage, uintptr_t source, uintptr_t hit,
                      uintptr_t caller) {
    WContact contact = {0};
    enum WDispatch d = w_claim(ac, damage, source, hit, &contact, caller);
    OCHit note = oc_begin(&contact, source, d);
    oc_settle(ac, damage, source, hit, contact, d);
    oc_end(&contact, note);
}

static void w_enemy_hit(uintptr_t damage, uintptr_t source, uintptr_t hit) {
    w_contact(0, damage, source, hit, (uintptr_t)__builtin_return_address(0));
}

static void w_ac_hit(uintptr_t damage, uintptr_t source, uintptr_t hit) {
    w_contact(1, damage, source, hit, 0);
}

static void w_disconnect(void) {
    w_cancel();
    w_switch_factors(false);
    w_switch_bonus(false);
    for (unsigned i = 0; i < 2; i++)
        if (w_installed[i]) {
            if (campaign_slot(w_image, (i ? W_AC_DAMAGE : W_DAMAGE) + 0x38, i ? 0x8889c0 : 0x86fa60,
                              i ? (void *)w_ac_hit : (void *)w_enemy_hit, false))
                w_installed[i] = false;
        }
}

static bool w_install(uintptr_t image, const WEngine *api, TandemRead read) {
    if (w_image && w_image != image)
        return false;
    if (!w_image) {
        w_image = image;
        w_path = *api;
    }
    for (unsigned i = 0; i < 2; i++)
        if (!w_installed[i]) {
            w_installed[i] =
                campaign_slot(image, (i ? W_AC_DAMAGE : W_DAMAGE) + 0x38, i ? 0x8889c0 : 0x86fa60,
                              i ? (void *)w_ac_hit : (void *)w_enemy_hit, true);
            if (!w_installed[i]) {
                w_disconnect();
                return false;
            }
        }
    w_switch_bonus(true);
    if (!w_load_tuning(image, read) || !w_switch_factors(true)) {
        w_disconnect();
        return false;
    }
    return true;
}

static bool w_publish(const Campaign *campaign, const ActiveMaps *maps, const WArea *areas,
                      unsigned count, const WAugment *mods, unsigned num) {
    if (!campaign->engine || !count || count > W_MAPS || !maps->count
        || !maps_same(campaign->image, campaign->read, maps) || !w_anchors(campaign)
        || w_image != campaign->image || !w_installed[0] || !w_installed[1]) {
        w_cancel();
        return false;
    }
    if (atomic_flag_test_and_set_explicit(&w_guard, memory_order_acquire))
        return false;
    w_lease.image = campaign->image;
    w_lease.read = campaign->read;
    w_lease.pilot = *campaign->self;
    w_lease.partner = *campaign->guest;
    w_lease.maps = *maps;
    w_lease.count = count;
    w_lease.mission = campaign->mission;
    w_lease.staged = campaign->staged;
    w_lease.host = campaign->host;
    w_lease.peer_down = campaign->peer_down;
    if (!campaign->host || !assembly_attack_levels(campaign, w_lease.ranks))
        memset(w_lease.ranks, 0, sizeof(w_lease.ranks));
    w_count = num <= W_COUNT(w_augments) ? num : 0;
    if (w_count)
        memcpy(w_augments, mods, w_count * sizeof(*mods));
    atomic_store_explicit(&w_adjusted, w_count != 0, memory_order_release);
    memcpy(w_lease.areas, areas, sizeof(*areas) * count);
    w_lease.expires = w_clock() + W_AUTH_MS;
    atomic_flag_clear_explicit(&w_guard, memory_order_release);
    atomic_store_explicit(&w_live_lease, true, memory_order_release);
    return true;
}
#endif
