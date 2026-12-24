/* Observe the current local condition and consume at most one matching permission. */
static uint64_t sensor_occurrence(uint64_t token, unsigned i, bool initial) {
    /* Registration starts a new occurrence. Per-frame polls of that wait are not fresh requests,
     * and a cooldown cannot distinguish two consecutive waits. */
    uint64_t current = atomic_load(&bridge.cycle[i]);
    if ((current >> 8) != token || initial) {
        unsigned n = (current >> 8) == token ? (unsigned)(current & 255) + 1 : 1;
        if (n > 255 || (!(current & 255) && (current >> 8) == token))
            n = 0;
        current = (token << 8) | n;
        atomic_store(&bridge.cycle[i], current);
    }
    return current;
}

static void film_input(uint64_t token, unsigned i, bool initial, volatile uint8_t *result) {
    /* Only delay a real 'not playing' value. A prior showing of this
       wait, another slot or a new attempt cannot authorize it. Never
       hold a native thread, launch a movie, or force a negative true. */
    uint64_t current = sensor_occurrence(token, i, initial);
    if (!(current & 255) || !(*result & 1) || atomic_load(&bridge.active) != token)
        return;
    atomic_store(&bridge.inside_at[i], callback_now());
    atomic_store(&bridge.positive[i], current);
    if (atomic_load(&bridge.passed[i]) != current)
        *result &= (uint8_t)~1u;
    else
        atomic_store(&bridge.used[i], current);
}

static void encounter_input(uint64_t token, int i, unsigned kind, bool initial, uintptr_t node,
                            uintptr_t event, volatile uint8_t *result) {
    if ((!initial && node_u8(node, 0x19)) || (node_u8(node, 0x24) & 1))
        return;
    uint64_t current = sensor_occurrence(token, i, initial);
    if (!(current & 255))
        return;
    PhaseHold *p = bridge.phase + i;
    bool local = !!(*result & 1);
    if (atomic_load(&p->returned) == current)
        return;
    bool waiting = atomic_load(&p->waiting) == current;
    if (waiting && (atomic_load(&p->node) != node || atomic_load(&p->event) != event))
        return;
    if (local) {
        atomic_store(&p->succeeded, current);
        atomic_store(&bridge.positive[i], current);
    }
    /* A registration is not a poll. A single observed success is final
       for negative evidence, even if the worker could not publish it.
       Current = 32-bit token serial, area byte, registration byte. */
    if (!initial && atomic_load(&bridge.active) == token
        && atomic_load(&bridge.cycle[i]) == current) {
        uint64_t now = callback_now();
        atomic_store(&p->polled_at, now);
        atomic_store(&p->polled, (current << 16) | (uint16_t)now);
    }
    if (atomic_load(&bridge.encounter) != token || atomic_load(&bridge.native_only[i]) == current) {
        /* The original condition can be true on exactly one frame. If we
           withheld THAT success ourselves, stopping the hold must actually
           return it to the same local MAIN node, even after a quiet peer.
           No partner evidence, later registration or other body qualifies. */
        if (waiting && atomic_load(&bridge.active) == token
            && atomic_load(&bridge.cycle[i]) == current
            && atomic_exchange(&p->returned, current) != current)
            *result |= 1;
        return;
    }
    if (atomic_load(&bridge.passed[i]) != current) {
        if (local) {
            if (!waiting) {
                atomic_store(&p->node, node);
                atomic_store(&p->event, event);
                atomic_store(&p->waiting, current);
            }
            if (atomic_load(&bridge.active) == token && atomic_load(&bridge.cycle[i]) == current)
                *result &= (uint8_t)~1u;
        }
        return;
    }
    /* A wave kill count or AP threshold can be held, never invented.
       For transient host effects require an active, locally bound receiver. */
    if ((kind != BOSS_HEALTH && kind != WAVE_COUNT) || local || waiting) {
        if (atomic_load(&bridge.active) == token && atomic_load(&bridge.cycle[i]) == current
            && atomic_exchange(&p->returned, current) != current)
            *result |= 1;
    }
}

/* The inverse can be true as soon as an earlier visitor or a spectator
   gets the one-shot entry. Hold only the matching real inverse, not the
   flag itself. Time asleep/paused is not proof that the game read it.
   Limit the wait in actual native evaluations even without a reader. */
static bool delay_inverse(uint64_t token) {
    VisitReceipt *v = &bridge.visit;
    uint64_t word = atomic_load(&v->polls);
    if (word >> 8 != token || atomic_load(&v->returned) == token)
        return false;
    unsigned checks = (unsigned)(word & 255);
    if (checks < 90) {
        if (!atomic_compare_exchange_strong(&v->polls, &word, word + 1))
            return word >> 8 == token;
        if (checks < 3 || callback_now() < atomic_load(&v->until) || atomic_load(&v->read) != token)
            return true;
    }
    if (atomic_load(&v->read) != token)
        atomic_store(&v->timeout, token);
    atomic_store(&v->returned, token);
    return false;
}

static void share_input(uintptr_t node, uintptr_t event, unsigned kind, uint32_t table,
                        bool initial) {
    uint64_t token;
    bool quiet = !bridge_alive(&token);
    if (quiet) {
        /* A transient gap revokes all remote effects. Still record
           locally observed button presses and don't let a momentary
           loss turn a paired transfer into a solo one. */
        token = atomic_load(&bridge.listening);
        if (!token || callback_now() >= atomic_load(&bridge.expires)
            || !(story_access(kind) || kind == ASSET_BUTTON || kind == REGION))
            return;
    }
    const Area *area = bridge_area(token);
    TandemRead read = atomic_load(&bridge.read);
    uint32_t map, raw;
    uint16_t slot;
    if (!area || (story_encounter(kind) && !td_encounter(bridge_mission(token))) || !read || !node
        || !is_node(node, table) || !GET(event, 0x88, map) || !GET(event, 0x28, raw)
        || !GET(event, 0x2c, slot))
        return;
    bool physical = !map_key(area, map);
    if (physical && (kind != ASSET_BUTTON || slot || (map >> 24) <= 1))
        return;
    atomic_fetch_add(&bridge.samples, 1);
    uint32_t key = physical ? raw % 10000u : local_id(area, raw);
    if (!key || slot > 255) {
        atomic_fetch_add(&bridge.outside, 1);
        return;
    }
    InputRule q = {.event = (uint16_t)key, .slot = (uint8_t)slot, .kind = (uint8_t)kind};
    bool leaving = false;
    if (kind == ASSET_BUTTON) {
        /* The script's action button and the physical asset form a pair.
           Do not normalize this entity against the mission-script map.
           Two different events can use the same asset and button. */
        if (node_u8(node, 0x19) || node_u32(node, 0x30)
            || (node_u32(node, 0x34) & 0xffffu) != 0xffffu)
            return;
        q.threshold = node_u32(node, 0x28);
        q.object = node_u32(node, 0x2c);
        if (physical) {
            if (raw / 10000u != q.object / 10000u || map != ride_cell(&q))
                return;
            q.kind = MAP_RIDE;
        }
    } else if (kind == FILM_END) {
        if (node_u32(node, 0x28) != UINT32_MAX || node_u8(node, 0x2c) || node_u8(node, 0x2d))
            return;
    } else if (kind == BOSS_EFFECT) {
        if (node_u8(node, 0x28) || node_u8(node, 0x29) != 1 || node_u8(node, 0x3c)
            || node_u32(node, 0x40) != 0x3f800000 || node_u8(node, 0x44))
            return;
        q.object = (uint16_t)local_id(area, node_u32(node, 0x2c));
        q.test = 1;
        q.threshold = node_u32(node, 0x38);
    } else if (kind == BOSS_SHIELD || kind == BOSS_HEALTH) {
        if (node_u8(node, 0x44))
            return;
        q.object = (uint16_t)local_id(area, node_u32(node, 0x28));
        q.test = node_u8(node, 0x34);
        q.threshold = node_u32(node, 0x38);
        if (kind == BOSS_HEALTH && node_u8(node, 0x3c) == 4) {
            if (q.test || q.threshold)
                return;
            q.kind = WAVE_COUNT;
            q.threshold = node_u32(node, 0x40);
        } else if (node_u8(node, 0x3c) || node_u32(node, 0x40) != 0x3f800000)
            return;
    } else if (kind == TARGET_INPUT) {
        uint32_t pilot = node_u32(node, 0x34);
        if ((pilot != 10000 && pilot != 20000) || node_u8(node, 0x40) > 3)
            return;
        q.test = (uint8_t)(4 * (pilot / 10000) + node_u8(node, 0x40));
        q.object = (uint16_t)local_id(area, node_u32(node, 0x28));
    } else if (kind == REGION || kind == RANGE_INPUT) {
        uint32_t pilot = node_u32(node, 0x2c);
        leaving = kind == REGION && !node_u8(node, 0x29);
        if (node_u8(node, 0x28) || (!leaving && node_u8(node, 0x29) != 1))
            return;
        unsigned count = kind == REGION ? 0x44 : 0x48;
        if (node_u32(node, count) != 0x3f800000 || node_u8(node, count + 4))
            return;
        if (kind == REGION && local_id(area, pilot)) {
            q.kind = WAVE_REGION;
            q.test = 1;
            q.object = (uint16_t)local_id(area, pilot);
            q.threshold = local_id(area, node_u32(node, 0x38));
        } else {
            if (pilot != 10000 && pilot != 20000)
                return;
            q.test = (uint8_t)(pilot / 10000);
            q.object = (uint16_t)local_id(area, node_u32(node, 0x38));
            if (kind == RANGE_INPUT)
                q.threshold = node_u32(node, 0x44);
        }
    } else {
        uint8_t variant = node_u8(node, 0x28);
        if (variant > 2)
            return;
        q.kind = variant == 2 ? ACCESS_DONE : variant ? ACCESS_RATIO : ACCESS_INT;
        q.test = node_u8(node, 0x38);
        q.object = (uint16_t)local_id(area, node_u32(node, 0x2c));
        q.threshold = node_u32(node, variant == 1 ? 0x40 : 0x3c);
    }
    /* On a coupled ride even the first bit of Access progress can
       close the entrance. The sibling condition is not another wire
       input. Let the local script see it only after this same copy has
       consumed its single bilateral departure, also on the non-presser. */
    int lock = lift_lock(area, &q);
    if (lock >= 0) {
        if (quiet) {
            if (atomic_load(&bridge.listening) != token || atomic_load(&bridge.active)
                || !atomic_load(&installed) || !control_local(read, atomic_load(&bridge.image)))
                return;
        } else if (atomic_load(&bridge.active) != token)
            return;
        volatile uint8_t *value = (volatile uint8_t *)(node + 0x18);
        if (atomic_load(&bridge.used[lock]) == token) {
            atomic_store(&bridge.lock_passed, token);
            *value |= 1;
        } else {
            if (*value & 1)
                atomic_store(&bridge.lock_held, token);
            *value &= (uint8_t)~1u;
        }
        return;
    }
    int i = rule_index(area, &q);
    if (i < 0)
        return;
    if (kind == FILM_END) {
        if (!quiet)
            film_input(token, (unsigned)i, initial, (volatile uint8_t *)(node + 0x18));
        return;
    }
    const InputRule *rule = &sensors[area->input + i];
    if (leaving) {
        if (story_occupancy(rule) && (node_u8(node, 0x18) & 1)
            && (quiet ? atomic_load(&bridge.listening) == token
                      : atomic_load(&bridge.active) == token)
            && atomic_load(&bridge.used[i]) == token && delay_inverse(token))
            *(volatile uint8_t *)(node + 0x18) &= (uint8_t)~1u;
        return;
    }
    if (story_phrase(rule) || phase_member(rule))
        return; /* relay the complete group, not its parts */
    if (quiet) {
        if (kind == REGION && !story_boundary(rule))
            return;
        if (atomic_load(&bridge.listening) != token || atomic_load(&bridge.active)
            || !atomic_load(&installed) || !control_local(read, atomic_load(&bridge.image)))
            return;
        volatile uint8_t *value = (volatile uint8_t *)(node + 0x18);
        if (story_boundary(rule)) {
            if (story_occupancy(rule) && (*value & 1))
                atomic_store(&bridge.raised[i], token);
            *value &= (uint8_t)~1u;
            return;
        }
        if (*value & 1)
            atomic_store(&bridge.raised[i], token);
        if (story_travel(rule) || story_unlock(rule))
            *value &= (uint8_t)~1u;
        return;
    }
    if (atomic_load(&bridge.active) != token)
        return;
    /* A real entry may be noted, never made true or held for a peer.
       Do this before consulting either the pulse or occupancy cache. */
    if (kind == REGION && personal_exposure(area, (unsigned)i)) {
        if (node_u8(node, 0x18) & 1)
            atomic_store(&bridge.raised[i], token);
        return;
    }
    if (story_travel(rule))
        atomic_store(&bridge.inside_at[i], callback_now());
    if (story_access(q.kind) || q.kind == MAP_RIDE || story_cabin(rule))
        atomic_store(&bridge.watching[i], token);
    volatile uint8_t *result = (volatile uint8_t *)(node + 0x18);
    if (story_encounter(q.kind)) {
        if (!td_permits(td_encounter(bridge_mission(token)), area->mst, (unsigned)i))
            return;
        encounter_input(token, i, q.kind, initial, node, event, result);
        return;
    }
    bool local = (*result & 1) != 0;
    if (story_unlock(rule)) {
        /* A single scan, two ordered predicates. Never leave this
           registration on an ordinary mirrored pulse or an old lease. */
        uint64_t now = callback_now(), grant = token;
        atomic_store(&bridge.inside_at[i], now);
        if (local)
            atomic_store(&bridge.raised[i], token);
        if (now < atomic_load(&bridge.cross_before[i]) && atomic_load(&bridge.active) == token
            && atomic_compare_exchange_strong(&bridge.permit[i], &grant, 0)
            && atomic_exchange(&bridge.used[i], token) != token)
            *result |= 1;
        else
            *result &= (uint8_t)~1u;
        return;
    }
    if (story_boundary(rule)) {
        /* Broad solid barriers need presence on the actual closing frame.
           Thin strips can have local far-side proof on the current poll.
           A one-shot non-solid visit requires the local pilot to have
           crossed, not to fly backwards if the two visits didn't overlap. */
        unsigned gate = boundary_key(area, (unsigned)i);
        uint64_t now = callback_now();
        atomic_store(&bridge.inside_at[i], now);
        bool visit = story_occupancy(rule);
        bool combat = field_crossing(area, rule) == FIRST_CROSSING;
        if (local || (!visit && !combat))
            atomic_store(&bridge.raised[i], local ? token : 0);
        atomic_store(&bridge.watching[i], token);
        uint64_t grant = token;
        bool ready = local || combat || (visit && atomic_load(&bridge.raised[i]) == token)
                     || atomic_load(&bridge.traversed[i]) == token
                     || atomic_load(&bridge.passenger[gate]) == token;
        if (ready && now < atomic_load(&bridge.cross_before[gate])
            && atomic_load(&bridge.active) == token
            && atomic_compare_exchange_strong(&bridge.permit[gate], &grant, 0)
            && atomic_exchange(&bridge.used[gate], token) != token) {
            if (visit) {
                atomic_store(&bridge.visit.until, now + 360);
                atomic_store(&bridge.visit.polls, token << 8);
            }
            *result |= 1;
        } else
            *result &= (uint8_t)~1u;
        return;
    }
    if (local)
        atomic_store(&bridge.raised[i], token);
    uint64_t available = atomic_load(&bridge.permit[i]);
    if (story_travel(rule)) {
        /* Delay this specific pilot transition, not the whole event engine.
           A grant is single-use and specific to the active generation. */
        if (available == token && callback_now() < atomic_load(&bridge.cross_before[i])
            && atomic_load(&bridge.active) == token
            && atomic_compare_exchange_strong(&bridge.permit[i], &available, 0)
            && atomic_exchange(&bridge.used[i], token) != token) {
            *result |= 1;
        } else
            *result &= (uint8_t)~1u;
    } else {
        bool level = story_level(kind) && atomic_load(&bridge.level[i]) == token;
        if (!local && (available == token || level) && kind == TARGET_INPUT
            && !target_live(read, atomic_load(&bridge.image), area, &sensors[area->input + i]))
            return;
        bool pulse =
            available == token && atomic_compare_exchange_strong(&bridge.permit[i], &available, 0);
        if (!local && (pulse || level) && atomic_load(&bridge.active) == token) {
            *result |= 1;
            if (pulse)
                atomic_store(&bridge.used[i], token);
        }
    }
}

typedef void (*StorySensor)(uintptr_t, uintptr_t, uintptr_t);
#ifdef _MSC_VER
#include <intrin.h>
#define STORY_CALLER ((uintptr_t)_ReturnAddress())
#else
#define STORY_CALLER ((uintptr_t)__builtin_return_address(0))
#endif
#include "campaign/interactions/hazard_reader.h"
#include "campaign/interactions/circuit_reader.h"
#define STORY_SENSOR(fn, rva, table, kind, moment)                                             \
    static void fn(uintptr_t node, uintptr_t time, uintptr_t event) {                          \
        uintptr_t image = atomic_load(&bridge.image), caller = STORY_CALLER - image;           \
        uint32_t start =                                                                       \
            (moment) == MOMENT_DELAY && caller == MOMENT_FIRST && node && is_node(node, table) \
                ? node_u32(node, 0x28)                                                         \
                : 0;                                                                           \
        ((StorySensor)(image + (rva)))(node, time, event);                                     \
        if ((moment) == MOMENT_EFFECT) {                                                       \
            lookout_observe(node, event, caller);                                              \
            if (circuit_read(node, event, caller))                                             \
                return;                                                                        \
        }                                                                                      \
        if ((moment) == MOMENT_GROUP && phrase_observe(node, event, caller))                   \
            return;                                                                            \
        if ((moment) && moment_observe(node, event, moment, table, caller, start))             \
            return;                                                                            \
        if ((kind)                                                                             \
            && (!story_encounter(kind) || atomic_load(&bridge.encounter)                       \
                || atomic_load(&bridge.active)))                                               \
            share_input(node, event, (kind), (table), caller == MOMENT_FIRST);                 \
    }

/* AC6 condition 3:24 only ORs a success bit. Don't report a previously
   mirrored success as a new press if the node survives another update. */
static void asset_result(uintptr_t node, uintptr_t event, bool already) {
    if (!already)
        share_input(node, event, ASSET_BUTTON, 0x38755e8, false);
}

static void asset_sensor(uintptr_t node, uintptr_t time, uintptr_t event) {
    bool already = node && (node_u8(node, 0x18) & 1);
    ((StorySensor)(atomic_load(&bridge.image) + 0xa7df40))(node, time, event);
    asset_result(node, event, already);
}
STORY_SENSOR(region_sensor, 0xa93f20, 0x387bf20, REGION, MOMENT_REGION)
STORY_SENSOR(range_sensor, 0xa84fd0, 0x3877540, RANGE_INPUT, MOMENT_RANGE)
STORY_SENSOR(access_sensor, 0xa89d60, 0x3878b30, ACCESS_INT, 0)
STORY_SENSOR(film_sensor, 0xa94710, 0x387c1a0, FILM_END, 0)
STORY_SENSOR(target_sensor, 0xa8d520, 0x3879f00, TARGET_INPUT, 0)
STORY_SENSOR(phase_shield, 0xa81f80, 0x3876720, BOSS_SHIELD, MOMENT_SHIELD)
STORY_SENSOR(phase_effect, 0xa8a880, 0x3878e50, BOSS_EFFECT, MOMENT_EFFECT)
STORY_SENSOR(phase_health, 0xa81410, 0x3876340, BOSS_HEALTH, MOMENT_HEALTH)
STORY_SENSOR(scene_points, 0xa819d0, 0x3876518, 0, MOMENT_POINTS)
STORY_SENSOR(scene_death, 0xa807e0, 0x3875f80, 0, MOMENT_DEAD)
STORY_SENSOR(scene_timer, 0xa8f1f0, 0x387a8e0, 0, MOMENT_CLOCK)
STORY_SENSOR(scene_delay, 0xa92ab0, 0x387b958, 0, MOMENT_DELAY)
STORY_SENSOR(scene_break, 0xa91a40, 0x387b3c0, 0, MOMENT_BREAK)
STORY_SENSOR(scene_group, 0xa83e80, 0x3877028, 0, MOMENT_GROUP)
STORY_SENSOR(scene_resident, 0xa7fb70, 0x3875d18, 0, MOMENT_RESIDENT)
#undef STORY_SENSOR
