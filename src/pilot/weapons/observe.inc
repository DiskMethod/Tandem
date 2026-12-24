/* Record distinct physical launches, not button presses. */
/* A torn read can be retried once during this scan. A declined permit or failed submission cannot.
 */
static bool same_birth(TandemRead read, uintptr_t group, uint32_t code, uint64_t who,
                       const LaunchMembers *seen) {
    uintptr_t pool;
    uint32_t serial;
    uint64_t owner;
    uint8_t flags;
    LaunchMembers now;
    if (!GET(state.manager, 0, pool) || pool != state.pool
        || !group_identity(read, state.manager, group, code) || !GET(group, 0x418, serial)
        || serial != code || !GET(group, 0x434, flags) || (flags & 9) != 1
        || !GET(group, 0x490, owner) || owner != who || !cr_keys(read, group, &now)
        || !cr_same(&now, seen))
        return false;
    for (unsigned j = 0; j < seen->count; j++) {
        uint64_t key;
        unsigned ix = (unsigned)seen->ids[j] & CS_KEY_BITS;
        if (ix >= CAP_GROUPS || !GET(pool, ix * SHOT_BYTES + 8, key) || key != seen->ids[j])
            return false;
    }
    return true;
}

static bool sample_launch(TandemRead read, uintptr_t group, uint32_t code, uint64_t who,
                          const LaunchMembers *seen, LaunchView *view) {
    if (launch_read(read, state.manager, group, who, view))
        return view->serial == code;
    ++state.retried;
    LaunchView fresh = {0};
    if (!same_birth(read, group, code, who, seen)
        || !launch_read(read, state.manager, group, who, &fresh) || fresh.serial != code
        || !same_birth(read, group, code, who, seen)) {
        ++state.unreadable;
        return false;
    }
    *view = fresh;
    ++state.recovered;
    return true;
}

static uint32_t sequence(uint32_t group, uint64_t owner, uint64_t now) {
    Sequence *p = &state.source[(group & CS_KEY_BITS) % CAP_GROUPS];
    if (!p->series || p->group != group || p->owner != owner) {
        if (state.sequence >= CS_SERIES)
            return 0;
        *p = (Sequence){owner, now, group, ++state.sequence};
    }
    p->updated = now;
    return p->series;
}

static Shadow *remember(const CShot *shot, uint64_t now) {
    Shadow *p = &state.observed[state.shadows++ % CS_CACHE];
    *p = (Shadow){.actor = shot->actor,
                  .time = now,
                  .order = shot->order,
                  .revision = world_launch_revision(),
                  .behavior = shot->behavior,
                  .dummy = shot->dummy,
                  .match = shot->match,
                  .target = other_seat(shot->target),
                  .kind = shot->target_kind,
                  .node = shot->node,
                  .hand = shot->hand,
                  .slot = shot->slot,
                  .port = shot->port,
                  .bone = shot->bone,
                  .component = !!(shot->flags & CS_OFFSET)};
    for (unsigned i = 0; i < 3; i++) {
        p->xyz[i] = shot->origin[i] + shot->muzzle[i];
        p->front[i] = shot->front[i];
    }
    return p;
}

#include "pilot/weapons/ordnance.h"

/* The scanner normally ignores the remote pilot: echoing an observed
   effect would turn the two pilots into each other's input device.
   Look only for equipped, native expansion groups. This is diagnostic
   evidence, not a requirement for advancing the delivery queue. */
static void pilot_core_view(const Campaign *campaign, uintptr_t group, uint32_t code,
                            uint64_t owner, bool first) {
    TandemRead read = campaign->read;
    int32_t behavior;
    if (!campaign->report || code == UINT32_MAX || !GET(group, 0x480, behavior)
        || !td_core_action(behavior) || !assembly_expansion(campaign, true, behavior))
        return;
    uint64_t head;
    if (!GET(group, 0x18, head) || !head)
        return;
    for (unsigned i = 0; i < 16; i++) {
        const Witness *v = &state.core_view[i];
        if (v->seen && v->group == code && v->who == owner && v->key == head)
            return;
    }
    LaunchView view = {0};
    uint32_t count;
    uint64_t again;
    if (!launch_read(read, state.manager, group, owner, &view) || view.serial != code
        || view.behavior != behavior || view.bullet <= 0 || !launch_instance(read, &view, &count)
        || !GET(group, 0x18, again) || again != head || !GET(group, 0x490, again) || again != owner)
        return;
    state.core_view[state.core_samples++ % 16] = (Witness){head, owner, code, true};
    if (!first)
        campaign->report("pilot.core-local", count, behavior, view.bullet);
}

static void emit(const Campaign *campaign, CSalvo *batch) {
    if (!batch->count)
        return;
    if (!campaign->send(CP_LAUNCH, batch, cs_bytes(batch->count), true))
        state.lost += batch->count;
    batch->count = 0;
}

static bool scan(const Campaign *campaign, bool first) {
    TandemRead read = campaign->read;
    uintptr_t group;
    CSalvo batch = {.to = campaign->peer_epoch, .version = CS_VERSION};
    if (!GET(state.manager, 0x28, group))
        return false;
    bool walked = true;
    for (unsigned n = 0; n < CS_SWEEP && valid(group); n++) {
        uintptr_t next;
        uint32_t code;
        uint64_t who;
        LaunchMembers seen;
        bool whole = false;
        uint8_t flags;
        if (!GET(group, 0, next) || !GET(group, 0x434, flags)) {
            walked = false;
            break;
        }
        if (next == group)
            break;
        if ((flags & 9) != 1) {
            group = next;
            continue;
        }
        if (!GET(group, 0x418, code) || !GET(group, 0x490, who)) {
            walked = false;
            group = next;
            continue;
        }
        if (who == campaign->guest->handle)
            pilot_core_view(campaign, group, code, who, first);
        else if (code != UINT32_MAX && (uint32_t)who != UINT32_MAX
                 && new_group(read, group, code, who, &seen, first, &whole)) {
            uint64_t key = participant(campaign, who);
            if (key && !(key == CS_PILOT && campaign->down)) {
                LaunchView view = {0};
                CShot shot = {0};
                uint32_t series = sequence(code, who, campaign->now), check;
                bool sampled = sample_launch(read, group, code, who, &seen, &view);
                bool accepted = sampled && shape(campaign, &view, key, series, &shot)
                                && GET(group, 0x418, check) && check == code
                                && GET(group, 0x434, flags) && (flags & 9) == 1;
                if (accepted && key >= CS_NPC && campaign->host) {
                    WorldCut cut = {0};
                    if (!campaign->release_cut
                        || campaign->release_cut(campaign, key, &cut) != CUT_READY
                        || !cs_depend(&shot, &cut)) {
                        ++state.skipped_cut;
                        accepted = false;
                    }
                }
                if (accepted && key >= CS_NPC
                    && (view.hand < 4 || view.hand == CS_NO_MOUNT
                        || td_core_action(shot.behavior))) {
                    shot.order = world_launch_order(campaign, key, cy_lane(&shot), true);
                    if (shot.order)
                        ++state.stamped;
                }
                if (sampled)
                    od_birth(campaign, &view, seen.count, series, accepted);
                if (!accepted) {
                    if (key == CS_PILOT)
                        ++state.unmatched;
                    else {
                        ++state.skipped;
                        cy_unrouted(campaign, sampled ? &view : NULL, key, &seen, whole);
                    }
                } else if (key != CS_PILOT && !campaign->host) {
                    if (world_note_local(campaign, key, code)) {
                        Shadow *birth = remember(&shot, campaign->now);
                        if (whole)
                            birth->observation = cy_local(campaign, &shot, &view, &seen, 0);
                        if (td_core_action(shot.behavior)) {
                            ++state.native_births;
                            cy_trace(campaign, &shot, CY_BIRTH, 0);
                        } else if (td_volley(shot.behavior)) {
                            ++state.rack_births;
                            cy_trace(campaign, &shot, CY_BIRTH, 0);
                        }
                    }
                } else {
                    shot.serial = ++state.tx;
                    if (key == CS_PILOT && campaign->report && td_core_action(shot.behavior)
                        && assembly_expansion(campaign, false, shot.behavior))
                        campaign->report("pilot.core-source", shot.serial, shot.behavior,
                                         view.bullet);
                    if (key >= CS_NPC && whole)
                        cy_local(campaign, &shot, &view, &seen, shot.serial);
                    if (key >= CS_NPC
                        && (td_core_action(shot.behavior) || td_volley(shot.behavior)))
                        cy_trace(campaign, &shot, CY_SOURCE, 0);
                    if (!campaign->host && key == CS_PILOT && campaign->report) {
                        campaign->report("oc.survey", shot.serial, shot.behavior, view.bullet);
                        if (whole)
                            world_wing_origin(campaign, code, shot.serial, shot.behavior,
                                              view.bullet, &seen);
                    }
                    if (!campaign->host && key == CS_PILOT && shot.target >= CS_NPC
                        && shot.target_kind && shot.target_kind < 4)
                        world_release_target(campaign, shot.target);
                    if (key >= CS_NPC && campaign->host)
                        world_trace_aim(campaign, key, shot.serial, WA_SOURCE, shot.target_kind,
                                        shot.target == CS_PILOT     ? campaign->pin->local_handle
                                        : shot.target == CS_PARTNER ? campaign->guest->handle
                                                                    : 0);
                    ++state.releases;
                    batch.v[batch.count++] = shot;
                    if (batch.count == CS_BATCH)
                        emit(campaign, &batch);
                }
            }
        }
        group = next;
    }
    emit(campaign, &batch);
    return walked;
}
