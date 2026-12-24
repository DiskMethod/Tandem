#ifndef TANDEM_STORY_CALLBACKS_H
#define TANDEM_STORY_CALLBACKS_H

#include "runtime/dispatch.h"
#if defined(_WIN32) && !defined(STORY_TEST)
#include "ui/ac6/game.h"
#endif
#include "campaign/game/retail.h"
#include "campaign/events/moment.h"
#include "campaign/events/milestone.h"
#include "campaign/presentation/radio.h"
#include "campaign/events/wave.h"
#include <stdatomic.h>
#if defined(_WIN32) && !defined(STORY_TEST)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

static uint64_t callback_now(void) {
    return GetTickCount64();
}
#else
static uint64_t callback_clock;

static uint64_t callback_now(void) {
    return callback_clock;
}
#endif

typedef struct {
    _Atomic(uint64_t) token, handle, omitted;
} DoorReceipt;

/* A powered installation has a separate consumer of the operator's
   activation, in addition to the marker/prompt script. */
typedef struct {
    _Atomic(uint64_t) seen, at, inverse, used, approved, until;
} CircuitReceipt;

typedef struct {
    _Atomic(uintptr_t) node, event;
    _Atomic(uint64_t) waiting, returned;
    _Atomic(uint64_t) polled, polled_at, succeeded;
} PhaseHold;

typedef struct {
    _Atomic(uint64_t) polls, until, read, returned, timeout, enqueued;
} VisitReceipt;

enum { TRIP_SITES = 31 }; /* 32-bit receipt, one spare shift bit */

typedef struct {
    _Atomic(uint64_t) seen, local, permit, returned;
} TripWatch;

/* AC6 owns these callbacks, including their transient objects. Never wait,
   call a peer, re-enter story_tick or use its non-atomic state from here.
   Tokens include a local generation and area; queued observations from a
   racing old world cannot be accepted into a new one. */
typedef struct {
    _Atomic(uintptr_t) image;
    _Atomic(TandemRead) read;
    _Atomic(uint64_t) active, expires, pressed, armed, menu_expires;
    _Atomic(uint64_t) list_instance, list_mask, opening, opening_instance, opening_mask;
    _Atomic(uint64_t) listening, mechanic;
    _Atomic(uint64_t) capture_until, natural, invitation;
    _Atomic(bool) library;
    _Atomic(uint64_t) crew_until, crew_refused;
    _Atomic(uint32_t) unsupported;
    _Atomic(uint64_t) review;
#if !defined(_WIN32) || defined(STORY_TEST)
    _Atomic(uint64_t) review_screen; /* stub for the actual UI-thread query */
#endif
    _Atomic(uint64_t) raised[MAX_INPUTS], permit[MAX_INPUTS], used[MAX_INPUTS];
    _Atomic(uint64_t) watching[MAX_INPUTS], lock_held, lock_passed;
    _Atomic(uint64_t) level[MAX_INPUTS];
    _Atomic(uint64_t) inside_at[MAX_INPUTS], cross_before[MAX_INPUTS], passenger[MAX_INPUTS];
    _Atomic(uint64_t) traversed[MAX_INPUTS];
    VisitReceipt visit; /* at most one occupancy handoff in a map */
    TripWatch trips[TRIP_SITES];
    DoorReceipt doors[DOOR_SITES];
    CircuitReceipt circuits[TD_CIRCUITS + 1];
    _Atomic(uint64_t) encounter;
    _Atomic(uint64_t) outcome, outcome_until, result_path, loss_reads;
    _Atomic(uint64_t) cycle[MAX_INPUTS], positive[MAX_INPUTS], passed[MAX_INPUTS];
    _Atomic(uint64_t) native_only[MAX_INPUTS];
    PhaseHold phase[MAX_INPUTS];
    _Atomic(uint64_t) question, dialog, answer, release, taken;
    _Atomic(uint64_t) garage, garage_expires;
    _Atomic(uint64_t) lobby;
    _Atomic(uint64_t) garage_armed[2], garage_after[2], garage_moved[2], garage_open[2];
    _Atomic(uint64_t) prepared, clicked, confirmed, prompt, prompt_after, can_prompt;
    _Atomic(uint64_t) prepare_view, preparing_at;
    _Atomic(uint64_t) back_task, back_until, back_issued, back_outcome;
    _Atomic(uint64_t) order, order_until, order_seen, queued, permit_order, issued, withdraw;
    _Atomic(uint32_t) samples, outside;

    struct {
        _Atomic(uint64_t) token, until;
    } lookout[TD_OBSERVERS];

    MomentReader moments;
    MilestoneReader milestones;
    RadioReader radio;
    WaveReader waves;
} StoryBridge;

static StoryBridge bridge;
static _Atomic(bool) installed;
static _Atomic(StoryGarageHandler) extra_garage;

void story_garage_handler(StoryGarageHandler after) {
    atomic_store(&extra_garage, after);
}

#include "campaign/game/controls.h"
#include "campaign/interactions/reading_reader.h"
#include "campaign/presentation/screening.h"
#include "campaign/presentation/reel_reader.h"
#include "campaign/selection/queue.h"

static inline bool bridge_alive(uint64_t *token) {
    *token = atomic_load(&bridge.active);
    return *token && callback_now() < atomic_load(&bridge.expires);
}

/* A map can serve several contracts. Pin the mission to its full
   attempt token; never consult a main-thread pointer in a callback. */
static inline uint16_t bridge_mission(uint64_t token) {
    uint64_t held = atomic_load(&bridge.mechanic);
    return token && (held >> 16) == token ? (uint16_t)held : 0;
}

static inline const Area *bridge_area(uint64_t token) {
    unsigned i = (unsigned)(token & 255);
    return i && i <= AREAS ? &areas[i - 1] : NULL;
}

static inline uint32_t local_id(const Area *area, uint32_t raw) {
    uint32_t base = story_map_base(area);
    return raw > base && raw - base < 10000 ? raw - base : 0;
}

static inline uint32_t node_u32(uintptr_t ptr, unsigned offset) {
    uint32_t v;
    memcpy(&v, (const void *)(ptr + offset), sizeof v);
    return v;
}

static inline uint8_t node_u8(uintptr_t ptr, unsigned offset) {
    return *(const uint8_t *)(ptr + offset);
}

static inline bool is_node(uintptr_t ptr, uint32_t table) {
    uintptr_t vt;
    memcpy(&vt, (const void *)ptr, sizeof vt);
    return vt == atomic_load(&bridge.image) + table;
}

#include "campaign/events/moment_reader.h"
#include "campaign/events/lookout_reader.h"
#include "campaign/events/wave_reader.h"
#include "campaign/presentation/phrase.h"

/* Conditions run during registration and again while the script waits. Qualify the event, slot and
 * map before allowing this invocation's result bit. The game still combines all local conditions.
 */
#include "campaign/game/sensor_callbacks.inc"

#include "campaign/game/dialogue_callbacks.inc"

#include "campaign/game/selection_callbacks.inc"

#include "campaign/game/garage_callbacks.inc"

#include "campaign/game/briefing_callbacks.inc"

/* All slots are prechecked before the first exchange. Disarm every
   callback before rollback. Leave pass-through if a restore is refused. */
static const struct {
    uint32_t slot, rva;
    void *method;
} story_slots[] = {
    {0x3875ea0, 0xa801b0, (void *)trip_sensor},
    {0x387bf28, 0xa93f20, (void *)region_sensor},
    {0x38755f0, 0xa7df40, (void *)asset_sensor},
    {0x3877548, 0xa84fd0, (void *)range_sensor},
    {0x3878b38, 0xa89d60, (void *)access_sensor},
    {0x387c1a8, 0xa94710, (void *)film_sensor},
    {0x3b82e18, 0x1799fe0, (void *)story_predicate},
    {0x3b84110, 0x179f7d0, (void *)story_command},
    {0x3833ce8, 0x756930, (void *)story_actor_step},
    {0x381c2e8, 0x8a8030, (void *)story_actor_rate},
    {0x381c2e0, 0x8a80f0, (void *)story_prompt_unavailable},
    {0x39c4e08, 0xd3dde0, (void *)story_menu_press},
    {0x3905d98, 0xd3e480, (void *)garage_step},
    {0x3920748, 0xd3e480, (void *)xml_step},
    {0x39c2498, 0x1020760, (void *)preparation_step},
    {0x39c2570, 0x1021560, (void *)preparation_click},
    {0x3871ab8, 0xa64ea0, (void *)sortie_queue},
    {0x390c110, 0xd56c60, (void *)local_launch},
    {0x390c2c0, 0xd56dd0, (void *)local_retire},
    {0x39c4ef0, 0x102a670, (void *)native_row_action},
    {0x3879f08, 0xa8d520, (void *)target_sensor},
    {0x3876728, 0xa81f80, (void *)phase_shield},
    {0x3878e58, 0xa8a880, (void *)phase_effect},
    {0x3876348, 0xa81410, (void *)phase_health},
    {0x3876520, 0xa819d0, (void *)scene_points},
    {0x3875f88, 0xa807e0, (void *)scene_death},
    {0x387a8e8, 0xa8f1f0, (void *)scene_timer},
    {0x387b960, 0xa92ab0, (void *)scene_delay},
    {0x387b3c8, 0xa91a40, (void *)scene_break},
    {0x3877030, 0xa83e80, (void *)scene_group},
    {0x387cfd8, 0xa97be0, (void *)wave_step},
    {0x3875d20, 0xa7fb70, (void *)scene_resident},
    {0x38f2e70, 0xcd1a20, (void *)menu_step},
    {0x4e19c10, 0x126e930, (void *)reading_step},
    {0x3a5cf58, 0x126c0a0, (void *)map_job},
    {0x4e17d60, 0x11ed480, (void *)pilot_movie},
    {0x4e17d90, 0x11ed250, (void *)pilot_finish},
    {0x4f2edf0, 0x16f3310, (void *)reel_play},
    {0x4f2edc0, 0x16f3920, (void *)reel_retire},
};

enum { STORY_SLOTS = sizeof story_slots / sizeof *story_slots };

_Static_assert(STORY_SLOTS < 64, "dispatch mask capacity");
static uint64_t story_hooks;

static void disarm(void) {
    hangar_clear();
    back_disarm();
    order_cancel();
    cine_disarm();
    reel_disarm();
    atomic_store(&bridge.listening, 0);
    atomic_store(&bridge.active, 0);
    atomic_store(&bridge.armed, 0);
    atomic_store(&bridge.opening, 0);
    atomic_store(&bridge.lobby, 0);
    atomic_store(&bridge.garage, 0);
    atomic_store(&bridge.prepared, 0);
    atomic_store(&bridge.prompt, 0);
    atomic_store(&bridge.capture_until, 0);
    atomic_store(&bridge.natural, 0);
    atomic_store(&bridge.review, 0);
    atomic_store(&bridge.invitation, 0);
    atomic_store(&bridge.encounter, 0);
    atomic_store(&bridge.moments.armed, 0);
    atomic_store(&scan.live, 0);
    atomic_store(&scan.active, 0);
    release_controls();
}

void story_uninstall(void) {
    atomic_store(&control.wait, 0);
    retire_disarm();
    atomic_store(&installed, false);
    disarm();
    uintptr_t image = atomic_load(&bridge.image);
    for (unsigned i = STORY_SLOTS; i--;) {
        if ((story_hooks & (UINT64_C(1) << i))
            && campaign_slot(image, story_slots[i].slot, story_slots[i].rva, story_slots[i].method,
                             false))
            story_hooks &= ~(UINT64_C(1) << i);
    }
}

bool story_install(uintptr_t image, TandemRead read) {
    if (atomic_load(&installed))
        return image == atomic_load(&bridge.image);
    if (!image || !read || story_hooks || !access_image(read, image) || !reel_image(read, image)
        || !retire_image(read, image) || !reading_image(read, image))
        return false;
    for (unsigned i = 0; i < STORY_SLOTS; i++)
        if (!story_ptr(read, image, story_slots[i].slot, image + story_slots[i].rva))
            return false;
    disarm();
    atomic_store(&bridge.image, image);
    atomic_store(&bridge.read, read);
    for (unsigned i = 0; i < STORY_SLOTS; i++) {
        if (!campaign_slot(image, story_slots[i].slot, story_slots[i].rva, story_slots[i].method,
                           true)) {
            story_uninstall();
            return false;
        }
        story_hooks |= UINT64_C(1) << i;
    }
    atomic_store(&installed, true);
    return true;
}
#endif
