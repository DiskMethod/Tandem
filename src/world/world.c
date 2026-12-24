/* One stock game is the authority for NPCs. All wire input is data only.
   No peer-selected native addresses, registries, damage amounts, mission
   flags, scripts, rewards or player transformations. */
#include "world/combat/contact.h"
#include "world/controller/lifetime/wait.h"
#include "world/behavior/rivals.h"
#include "world/movement/glide.h"
#include "world/movement/playback.h"
#include "world/behavior/guidance.h"
#include "world/controller/lifetime/phase_lock.h"
#include "world/controller/animation/origin.h"
#include <stdlib.h>

#include "world/state.inc"
static bool w_index_objectives(void);
static bool w_proxy_current(const Campaign *, unsigned, WLive *);
static bool w_objective_event(const Campaign *, const WArea *, uint32_t);
static bool w_receive_objectives(const Campaign *, const WHeader *, const uint8_t *, size_t);
static bool w_receive_step(const Campaign *, const WHeader *, const uint8_t *, size_t, uint32_t);
static void w_goal_end(const Campaign *, const WProxy *, const WLive *);

#include "world/actors/build_index.inc"
static bool w_keep(const WRef *actor_ref, TandemRead read);
#include "world/actors/registration.h"
static void wm_offer(const Campaign *, unsigned, unsigned, unsigned, bool, bool, double);
static void oa_tick_seen(uintptr_t, float, uintptr_t);
#include "world/movement/steering.h"
#include "world/controller/controller.h"
static bool od_owns(unsigned, const WRef *);
static bool od_owner(unsigned, const WRef *, bool *body_translation);
static void wl_clear(void);
static void od_retire_zones(void);
static void od_enter(const Campaign *);

bool world_install(uintptr_t image, TandemRead read) {
    if (w_ready)
        return image == w_image && w_installed[0] && w_installed[1];
    if (!valid(image) || !read)
        return false;
    Campaign campaign = {.image = image, .read = read};
    WEngine api;
    if (!w_build_index() || !w_api(&campaign, &api) || !w_install(image, &api, read))
        return false;
    /* Recognition without an advisory preference is still functional. */
    w_bias_install(image, read);
    w_vision_install(image, read);
    steering_install(image, read);
    od_install(image, read);
    w_ready = true;
    return true;
}

bool world_director_available(void) {
    return atomic_load_explicit(&od.ready, memory_order_acquire);
}

void world_stop(void) {
    w_disarm();
    wl_clear();
    od_retire_zones();
    od_stop();
    w_bias_stop();
    w_vision_stop();
    steering_stop();
    w_disconnect();
    w_clear_service();
    memset(&w_run, 0, sizeof(w_run));
    memset(w_scaled, 0, sizeof(w_scaled));
    memset(w_choices, 0, sizeof(w_choices));
    w_ready = false;
}

static bool w_session(const Campaign *campaign) {
    return w_ready && w_domain(campaign) && w_contract(campaign) && campaign->image == w_image
           && campaign->room == ws.room && campaign->epoch == ws.epoch
           && campaign->peer_epoch == ws.peer_epoch && ws.host == campaign->host
           && ws.mission == campaign->mission && ws.scene == campaign->scene
           && ws.peer_scene == campaign->peer_scene && ws.primary == campaign->self->actor
           && ws.guest == campaign->guest->actor;
}

#include "world/combat/ledger.h"
#include "world/actors/registry_gap.h"
#include "world/updates/timeline.h"
#include "world/actors/cohort.h"
#include "world/movement/movement_owner.h"

static void wl_clear(void) {
    memset(&wl, 0, sizeof wl);
}

#include "world/actors/begin.inc"
static bool w_send(const Campaign *campaign, uint16_t type, WHeader *header, size_t width);
static bool w_current(const Campaign *campaign, unsigned i, WLive *live);
static int w_by_handle(uint64_t h);
#include "world/combat/challenge.h"
#include "world/actors/lifetime.inc"
#include "world/actors/placement.h"
#include "world/updates/viewer.h"
#include "world/updates/tempo.h"

#include "world/actors/discover.inc"
#include "world/actors/lookup.inc"
#include "world/behavior/encounters.inc"
#include "world/combat/weapons.inc"
#include "world/combat/impact.inc"
#include "world/updates/receive.inc"
#include "world/behavior/targeting.inc"
#include "world/behavior/attention.h"

/* ----- Authority: observe real outcomes, not predicted damage. ----- */
#include "world/combat/reaction.h"
static bool av_check(const Campaign *, unsigned, const WLive *, unsigned);
#include "world/updates/drain.h"
#include "world/updates/capture.inc"
#include "world/combat/limbs.h"
#include "world/behavior/phase.h"
#include "world/updates/cleanup.h"

#include "world/actors/retention.inc"
#include "world/controller/lifetime/spent.h"
#include "world/updates/withdrawal.h"
#include "world/actors/defeat.inc"
#include "world/updates/closure.h"
#include "world/actors/retire.inc"
#include "world/updates/schedule.inc"
#include "world/updates/transmit.inc"
#include "world/updates/health.inc"
#include "world/movement/presentation.inc"
#include "world/movement/choreography.h"
#include "world/behavior/focus_updates.inc"
#include "world/updates/refresh.inc"
#include "world/updates/apply.inc"
#include "world/updates/receiver.h"
#include "world/behavior/objectives.h"
#include "world/behavior/lookout.h"
#include "world/controller/scheduling/clock.h"
#include "world/behavior/authority_observe.h"
#include "world/controller/link.h"
#include "world/updates/presence.h"
#include "world/controller/lifetime/witness.h"
#include "world/diagnostics.inc"

/* Stop authorizing writes on missing context. A short gap can preserve the
   directory; a new room or game generation cannot inherit old actors. */
static bool w_tick_open(const Campaign *campaign) {
    if (!w_ready)
        return false;
    if (!w_domain(campaign) || campaign->image != w_image) {
        if (wl.room)
            wl_disconnect(campaign);
        oz_revoke(campaign);
        w_cancel();
        w_disarm();
        if (ws.room
            && (!campaign || !campaign->linked || !campaign->world || campaign->room != ws.room
                || campaign->epoch != ws.epoch || campaign->peer_epoch != ws.peer_epoch)) {
            uint32_t serial = ws.serial, spawn = ws.spawn;
            w_clear_service();
            ws.serial = serial;
            ws.spawn = spawn;
        }
        return false;
    }
    if (w_run.epoch == campaign->epoch && !w_contract(campaign)) {
        oz_revoke(campaign);
        w_cancel();
        w_disarm();
        return false;
    }
    if (!campaign->engine) {
        ws.audience.advised = ws.audience.sent = 0;
        if (atomic_exchange(&steering.until, 0))
            for (unsigned k = 0; k < ws.units; k++)
                steer_retire(ws.active[k]);
        od_revoke();
        w_bias_clear();
        w_disarm();
        return false;
    }
    if (!w_assume(campaign) || !w_anchors(campaign)) {
        oz_revoke(campaign);
        w_cancel();
        w_disarm();
        return false;
    }
    if (!w_session(campaign) || campaign->now < ws.now)
        w_begin(campaign);
    if (md_intermission(campaign))
        return false;
    ws.now = campaign->now;
    wl.now = campaign->now;
    ++ws.watch_turn;
    wc_begin();
    if (!campaign->host)
        atomic_store(&steering.turn, campaign->now);
    w_bias_prune();
    if (atomic_load(&w_vision.expires) && w_clock() >= atomic_load(&w_vision.expires))
        atomic_store(&w_vision.expires, 0);

    return true;
}

/* A new spectator changes who can be targeted, even if no NPC moved. */
static void w_invalidate_attention(const Campaign *campaign) {
    unsigned down_mask = (unsigned)campaign->down | ((unsigned)campaign->peer_down << 1);
    if (down_mask != ws.down_mask) {
        ws.audience.advised = ws.audience.sent = 0;
        w_bias_clear();
        ws.down_mask = down_mask;
        for (unsigned j = 0; j < ws.units; j++) {
            WTrack *track = w_track(ws.active[j]);
            track->play.fired = track->play.pressure = track->play.checked = 0;
            track->attention = (WAttention){0};
            steer_retire(ws.active[j]);
            track->checked_focus = track->diverged = track->tracking = track->tracked =
                track->disabled = track->last_target = 0;
        }
    }
}

static bool w_update_population(const Campaign *campaign) {
    bool renew = ((ws.rescan || !w_recent(campaign->now, ws.scan, W_SCAN)) && ws.visit == ws.queued)
                 || !maps_same(campaign->image, campaign->read, &ws.index);
    if ((renew && !w_census(campaign)) || !w_discover(campaign)) {
        oz_revoke(campaign);
        w_cancel();
        w_disarm();
        ws.units = ws.count = ws.queued = ws.visit = 0;
        ws.scan = 0;
        return false;
    }
    w_rival_update(campaign);
    wt_tick(campaign);

    return true;
}

/* Burst size follows the observed simulation cadence, not the render rate. */
static void w_publish_changes(const Campaign *campaign) {
    if (w_recent(campaign->now, ws.post, W_PERIOD - 1))
        return;
    ws.audience.step =
        w_recent(campaign->now, ws.post, 46) ? (unsigned)(campaign->now - ws.post) : 17;
    unsigned extra = !ws.post || w_recent(campaign->now, ws.post, 19) ? 0
                     : w_recent(campaign->now, ws.post, 27)           ? 4
                                                                      : W_BURST;
    ws.post = campaign->now;
    w_drain(campaign);
    w_retire(campaign);
    wl_closure(campaign);
    /* Small catch-up batch at 40–50 Hz (and 80–100 Hz alternating
       updates), a full one at 30 Hz. Never repeat a row this tick. */
    if (ws.units)
        w_pulse(campaign, W_BURST + extra);
}

static void w_apply_changes(const Campaign *campaign) {
    if (!ws.units)
        return;
    ws.effect_budget = 4;
    wr_process(campaign);
    w_parts_apply(campaign);
    wp_feedback(campaign);
}

static void w_publish_party_lease(const Campaign *campaign) {
    bool changed = !atomic_load_explicit(&w_live_lease, memory_order_acquire)
                   || ws.published_down != campaign->peer_down
                   || ws.published_group != campaign->staged;
    if (changed || ws.coverage.sweep != ws.sweep || !w_recent(campaign->now, ws.lease, 66)) {
        if (w_publish_party(campaign)) {
            ws.lease = campaign->now;
            ws.published_down = campaign->peer_down;
            ws.published_group = campaign->staged;
        } else {
            ws.lease = 0; /* retry a busy publisher next turn; never date a refused send */
            if (changed)
                w_cancel(); /* role changes cannot keep a stale map lease */
        }
    }
}

void world_tick(const Campaign *campaign) {
    if (!w_tick_open(campaign))
        return;
    w_invalidate_attention(campaign);
    if (!w_update_population(campaign))
        return;
    if (campaign->host)
        w_publish_changes(campaign);
    else
        w_apply_changes(campaign);

    /* Resolve identity and authority before dependent actions. Publish
       the resulting party view only after the last consumer has run. */
    w_end_observe(campaign);
    wl_exchange(campaign);
    od_run(campaign);
    md_report(campaign);
    oa_sample(campaign);
    w_tick_objectives(campaign);
    wb_relay(campaign);
    w_lookout_tick(campaign);
    if (ws.cleanup.team)
        w_cleanup_tick(campaign);

    w_publish_party_lease(campaign);
    wc_publish(campaign);
    if (campaign->host)
        w_post_totals(campaign);

    w_report_tick(campaign);
}
