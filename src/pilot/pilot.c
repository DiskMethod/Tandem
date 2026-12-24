/* The partner owns the control stream. AC6 owns its interpolation, movement
   controller, parts and all their effects. Construct the two stock helper
   inputs locally, after the world has proved the exact numbered seat. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "pilot/pilot.h"
#include "pilot/camera/spectator.h"
#include "pilot/movement/tracking.h"
#include "campaign/campaign.h"
#include "pilot/movement/graph.h"
#include "pilot/streams/codec.h"
#include "pilot/movement/support.h"
#include "game/aim.h"
#include "pilot/checks.inc"
#include "pilot/weapons/launch.h"
#include "pilot/weapons/ballistic.h"
#include "pilot/movement/watch.h"

extern uint64_t campaign_millis(void);

typedef struct {
    MotionBus motion;
    NrBus actions;
    uint64_t epoch, start, handle, seq;
    uintptr_t actor, helper, action, control;
    float separation[3];
    unsigned fault;
    uint64_t departing;
    bool offset;
    MotionClock sim;
    WatchPace pace;
    bool schedule;
} PlayerRig;

static PlayerRig *rig;

static struct {
    uint64_t room, peer, epoch, last_sent, observed, last_diagnosis;
    uint32_t scene, peer_scene, sequence;
    unsigned failures, rejected, received, attached;
    int32_t last[3];
    CTrack track;
    CPoseContact contact;
    CPlayback visible;
    DeckTrack deck;
    DeckLead lead;
    unsigned contacts, rides, carried;

    struct {
        uint64_t at;
        uint32_t pilot, local, remote, lead;
        int32_t vertical, lag;
    } floor;

    CGestures gestures;
    TrackingWatch watch;
    uint64_t reattached;
} player;

/* Exposed references remain valid (closed and empty) until process exit.
   A late consumer cannot read the inputs of a subsequent guest. */
bool player_inputs(uintptr_t actor, const ControlIdentity *ctrl, uintptr_t motion,
                   uintptr_t action) {
    return rig && rig->actor == actor && rig->control == ctrl->control
           && rig->helper == ctrl->motion && rig->action == ctrl->action
           && (uintptr_t)&rig->motion.view == motion && (uintptr_t)&rig->actions.view == action;
}

bool player_linked(void) {
    return rig != NULL;
}

bool player_stranded(const Campaign *campaign) {
    if (!rig || !campaign->guest || !campaign->pin || !campaign->engine || !campaign->world
        || !campaign->synced || campaign->down || campaign->peer_down || story_paused()
        || rig->offset || campaign->guest->actor != rig->actor
        || campaign->guest->handle != rig->handle || campaign->now < rig->start
        || campaign->now - rig->start < 900 || !player.track.n) {
        tracking_clear(&player.watch);
        return false;
    }
    if (!motion_running(&rig->sim, campaign->now, recovery_simulation(),
                        atomic_load(&rig->motion.polls), campaign->state->xyz1000)) {
        tracking_clear(&player.watch);
        return false;
    }
    const CPoint *last = &player.track.v[player.track.n - 1];
    if (!tracking_stuck(&player.watch, campaign->now, player.track.received, last->pose.clock,
                        campaign->state->candidate_xyz, campaign->peer_xyz))
        return false;
    campaign->report(
        "rig.stranded",
        llround(sqrt(tracking_gap2(campaign->state->candidate_xyz, campaign->peer_xyz))),
        rig->motion.receipts, rig->motion.overwrites);
    return true;
}

void player_forget(void) {
    player.floor.at = 0;
    player.lead = (DeckLead){0};
    deck_leave(&player.deck);
    if (!rig)
        return;
    tracking_clear(&player.watch);
    motion_bus_close(&rig->motion);
    nr_close(&rig->actions);
    rig = NULL;
    cg_detach(&player.gestures);
}

void player_room(Campaign *campaign) {
    bool same = player.room == campaign->room && player.epoch == campaign->epoch
                && player.peer == campaign->peer_epoch;
    bool scope =
        !same || player.scene != campaign->scene || player.peer_scene != campaign->peer_scene;
    if (scope && rig) {
        /* The numbered seat can survive a scene change. Clearing the
           network queue is not sufficient: either reader may still
           contain an accepted sample from the previous local origin. */
        atomic_store(&rig->motion.retired, rig->seq);
        atomic_store(&rig->actions.retired, player.gestures.serial);
        rig->offset = false;
        rig->departing = 0;
        rig->sim = (MotionClock){0};
        rig->pace = (WatchPace){0};
    }
    if (player.room != campaign->room || player.epoch != campaign->epoch) {
        /* A seat can survive a short reconnect or an in-place map move.
           Never recycle its exposed reader, even in the same room. */
        unsigned serial = rig ? player.gestures.serial : 0;
        memset(&player, 0, sizeof(player));
        player.room = campaign->room;
        player.epoch = campaign->epoch;
        player.gestures.serial = serial;
    }
    if (scope) {
        tracking_clear(&player.watch);
        player.peer = campaign->peer_epoch;
        player.scene = campaign->scene;
        player.peer_scene = campaign->peer_scene;
        memset(&player.track, 0, sizeof(player.track));
        player.contact = (CPoseContact){0};
        player.lead = (DeckLead){0};
        deck_leave(&player.deck);
        player.floor.at = 0;
        if (same && rig)
            cg_rebase(campaign, &player.gestures, &rig->actions);
        else
            cg_detach(&player.gestures);
        player.gestures.abandoned += player.gestures.backlog;
        player.gestures.backlog = 0;
        player.gestures.reference = 0;
        player.observed = 0;
    }
    campaign->pose_path = player.contact.path;
    campaign->pose_data = player.contact.data;
    campaign->pose_sender = player.contact.sender;
}

static bool common(const Campaign *campaign) {
    return campaign->linked && campaign->room && campaign->epoch && campaign->peer_epoch
           && campaign->world && campaign->mission == campaign->peer_mission
           && campaign->scene == campaign->peer_scene
           && story_activity(campaign->mission) == STORY_CAMPAIGN;
}

bool player_target(Campaign *campaign) {
    campaign->synced = false;
    campaign->peer_down = false;
    campaign->tag_gap = campaign->watch_contact = false;
    if (!common(campaign) || player.track.room != campaign->room
        || player.track.epoch != campaign->peer_epoch)
        return false;
    if (!cp_play(&player.track, campaign->now, campaign->center, &player.visible)) {
        /* No play, coordinates, inputs or remote camera from an old
           packet. Fresh story receipts can keep a local tag or local
           follow shot on an already visible body, never both. */
        if (cp_label_gap(&player.track, campaign->now, campaign->state->replay)) {
            if (campaign->down)
                campaign->watch_contact = story_watch_live(campaign);
            else
                campaign->tag_gap = story_tag_live(campaign);
        }
        return false;
    }
    if (!!(player.visible.flags & CP_REPLAY) != !!campaign->state->replay)
        return false;
    for (unsigned j = 0; j < 3; j++)
        campaign->peer_xyz[j] = (int32_t)lround(player.visible.xyz[j] * 1000.);
    campaign->peer_down = !!(player.visible.flags & CP_DOWN);
    campaign->synced = !(player.visible.flags & CP_PAUSED);
    if (campaign->synced && campaign->down)
        campaign->watch_contact = story_watch_live(campaign);
    return campaign->synced;
}

bool player_receive(const Campaign *campaign, const TcHead *header, const void *data) {
    if (!common(campaign) || header->epoch != campaign->peer_epoch
        || header->mission != campaign->mission || header->scene != campaign->scene)
        return true;
    if (header->kind == CP_POSE) {
        if (header->bytes == sizeof(CPoseCheck) && !header->reliable) {
            CPoseCheck check;
            memcpy(&check, data, sizeof check);
            if (!check.clock || check.replay > 1)
                return false;
            if (check.replay == !!campaign->state->replay)
                cp_answer(&player.contact, check.clock, check.ack, true, header->sample_ms,
                          campaign->now);
            return true;
        }
        if ((header->bytes != CP_BASE && header->bytes != sizeof(CPose)) || header->reliable)
            return false;
        CPose pose = {0};
        memcpy(&pose, data, header->bytes);
        if (header->bytes != CP_BASE && !pose.deck.surface)
            return false;
        if (!!(pose.flags & CP_REPLAY) != !!campaign->state->replay)
            return true;
        if (!cp_append(&player.track, &pose, campaign->room, campaign->peer_epoch,
                       header->sample_ms, campaign->now)) {
            ++player.rejected;
            return false;
        }
        cp_answer(&player.contact, pose.clock, pose.ack, false, header->sample_ms, campaign->now);
        recovery_peer(&pose, campaign->now);
        ++player.received;
        return true;
    }
    if (header->kind == CP_EDGE || header->kind == CP_REFERENCE) {
        if ((header->kind == CP_EDGE) != !!header->reliable)
            return false;
        uint64_t due = cp_translate(&player.track, header->sample_ms, campaign->now)
                       + cp_buffer(&player.track) + (header->kind == CP_REFERENCE ? 25u : 0u);
        return cg_receive(campaign, &player.gestures, header, data, due);
    }
    if (header->kind == CP_CAMERA)
        return camera_receive(campaign, header, data,
                              cp_translate(&player.track, header->sample_ms, campaign->now)
                                  + cp_buffer(&player.track));
    if (header->kind == CP_LAUNCH) {
        if (!header->reliable)
            return false;
        ABTime t = ab_times(campaign, &player.track, header->sample_ms);
        return launch_timed(campaign, header->kind, data, header->bytes, t.display, t.combat,
                            header->sample_ms);
    }
    return recovery_receive(campaign, header->kind, data, header->bytes);
}

static bool track_out(Campaign *campaign) {
    if (player.last_sent && campaign->now - player.last_sent < 10)
        return true;
    TandemRead read = campaign->read;
    uintptr_t ctrl, pilot;
    float q[4], aim[4];
    double mag = 0, speed = 0;
    CPose p = {.clock = ++player.sequence, .flags = CP_HERE};
    if (campaign->state->replay)
        p.flags |= CP_REPLAY;
    if (campaign->guest && rig)
        p.flags |= CP_VISITOR;
    p.ack = player.contact.heard;
    if (!GET(campaign->self->physics, 0x50, q))
        return false;
    for (unsigned j = 0; j < 4; j++)
        mag += (double)q[j] * q[j];
    if (!(mag > .95 && mag < 1.05))
        return false;
    mag = sqrt(mag);
    for (unsigned j = 0; j < 4; j++)
        p.q[j] = (int16_t)lround(q[j] * 32767. / mag);
    campaign->look.at = 0;
    if (look_controller(campaign->image, read, campaign->self->actor, 0x37e0688, &ctrl)
        && GET(ctrl, 0x370, aim) && look_encode(campaign->state->xyz1000, aim, p.look)
        && !campaign->down) {
        campaign->look = (PlayLook){.epoch = campaign->epoch, .at = campaign->now};
        memcpy(campaign->look.point, aim, sizeof campaign->look.point);
    }
    campaign->sight[0] = p.look[0];
    campaign->sight[1] = p.look[2];
    uint64_t elapsed = player.observed ? campaign->now - player.observed : 0;
    double v[3] = {0};
    for (unsigned j = 0; j < 3; j++) {
        double mm = campaign->state->xyz1000[j] - 1000. * campaign->center[j];
        if (!isfinite(mm) || fabs(mm) > 250000000)
            return false;
        p.xyz[j] = (int32_t)lround(mm);
        if (elapsed >= 5 && elapsed <= 125)
            v[j] = (mm - player.last[j]) / elapsed;
        speed += v[j] * v[j];
    }
    if (speed < .04)
        p.flags |= CP_STILL;
    else if (speed < 1950. * 1950.)
        for (unsigned j = 0; j < 3; j++)
            p.vel[j] = (int16_t)lround(10. * v[j]);
    recovery_vitals(campaign, &p);
    if (!(p.flags & (CP_DOWN | CP_PAUSED)))
        p.deck = player.deck.frame;
    if (!cp_valid(&p) || !GET(campaign->self->manager, 0xa5a0, pilot)
        || pilot != campaign->self->actor)
        return false;
    memcpy(player.last, p.xyz, sizeof(p.xyz));
    player.observed = campaign->now;
    if (campaign->send(CP_POSE, &p, p.deck.surface ? sizeof p : CP_BASE, false)) {
        player.last_sent = campaign->now;
        tc_stamp(&player.contact.trail, p.clock, campaign->now, false);
    }
    return true;
}

void player_check(const Campaign *campaign) {
    if (campaign->engine || !common(campaign) || !campaign->send || !campaign->state
        || campaign->state->gate != GATE_INACTIVE || !story_check_motion()
        || campaign->now < player.last_sent || campaign->now - player.last_sent < 90)
        return;
    CPoseCheck ping = {++player.sequence, player.contact.heard, !!campaign->state->replay};
    if (ping.clock && campaign->send(CP_POSE, &ping, sizeof ping, false)) {
        tc_stamp(&player.contact.trail, ping.clock, campaign->now, true);
        player.last_sent = campaign->now;
    }
}

static bool writable(uintptr_t p, unsigned n) {
    MEMORY_BASIC_INFORMATION mem;
    return valid(p) && !(p & 7) && VirtualQuery((void *)p, &mem, sizeof(mem)) == sizeof(mem)
           && mem.State == MEM_COMMIT && mem.Protect == PAGE_READWRITE
           && p + n <= (uintptr_t)mem.BaseAddress + mem.RegionSize;
}

static bool idle(const Campaign *campaign) {
    TandemRead read = campaign->read;
    uintptr_t session, lo, hi;
    uint32_t active, phase;
    return GET(campaign->image, AC6_SESSION_RVA, session) && session == campaign->pin->session
           && GET(session, 8, active) && !active && GET(session, 0x10, phase) && !phase
           && GET(session, 0x68, lo) && GET(session, 0x70, hi) && lo == hi;
}

static bool actor_ready(const Campaign *campaign) {
    TandemRead read = campaign->read;
    const CandidateIdentity *guest = campaign->guest;
    const ControlIdentity *ctrl = &guest->controller;
    uintptr_t p;
    uint8_t ready;
    uint32_t tick;
    return campaign->pin && guest->actor != campaign->self->actor
           && guest->data == campaign->pin->slot && guest->data_id == 1
           && guest->handle != campaign->pin->local_handle && guest->binding.kind == BIND_NUMBERED
           && ctrl->control == ctrl->effective && ctrl->control != ctrl->local_control
           && ctrl->control != ctrl->local_effective && GET(guest->actor, 8, p)
           && p == guest->handle && GET(guest->actor, 0x3b2, ready) && ready == 1
           && GET(guest->actor, 0x4710, p) && p == ctrl->control && GET(ctrl->control, 0, p)
           && p == campaign->image + AC6_NETWORK_CONTROLLER && GET(ctrl->control, 0x170, p)
           && p == guest->actor && GET(ctrl->control, 0x1a0, p) && p == ctrl->motion
           && GET(ctrl->control, 0x1b0, p) && p == ctrl->action && GET(ctrl->control, 0x344, tick)
           && tick < 4 && idle(campaign);
}

static bool swap_view(uintptr_t where, uintptr_t a, uintptr_t b) {
    return __atomic_compare_exchange_n((uintptr_t *)where, &a, b, false, __ATOMIC_SEQ_CST,
                                       __ATOMIC_SEQ_CST);
}

static bool join_reader(const Campaign *campaign) {
    const CandidateIdentity *guest = campaign->guest;
    TandemRead read = campaign->read;
    uintptr_t original = guest->actor + 0x4720, motion = guest->controller.motion,
              action = guest->controller.action, p, vt;
    if (!matches(campaign->image, read) || !writable(motion, 0x70) || !writable(action, 8)
        || !GET(motion, 0x28, p) || p != original || !GET(action, 0, p) || p != original
        || !GET(original, 0x18, p) || p != guest->binding.descriptor || !GET(p, 0, vt)
        || vt != campaign->image + AC6_NUMBERED_TYPE || !actor_ready(campaign))
        return false;
    PlayerRig *player_rig = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*player_rig));
    if (!player_rig)
        return false;
    player_rig->schedule = writable(guest->actor + 0x190, 4);
    player_rig->actor = guest->actor;
    player_rig->handle = guest->handle;
    player_rig->action = action;
    player_rig->helper = motion;
    player_rig->control = guest->controller.control;
    player_rig->epoch = campaign->epoch;
    player_rig->start = campaign->now;
    motion_bus_open(&player_rig->motion, player_rig->epoch, campaign_millis);
    nr_open(&player_rig->actions, player_rig->epoch, campaign_millis);
    if (!swap_view(motion + 0x28, original, (uintptr_t)&player_rig->motion.view)) {
        HeapFree(GetProcessHeap(), 0, player_rig);
        return false;
    }
    rig = player_rig;
    if (!swap_view(action, original, (uintptr_t)&player_rig->actions.view)) {
        swap_view(motion + 0x28, (uintptr_t)&player_rig->motion.view, original);
        player_forget();
        return false;
    }
    double d = 0, between = 0;
    for (unsigned j = 0; j < 3; j++) {
        double a = campaign->state->candidate_xyz[j] * .001 - player.visible.xyz[j];
        double b = campaign->state->xyz1000[j] * .001 - player.visible.xyz[j];
        player_rig->separation[j] = (float)a;
        d += a * a;
        between += b * b;
    }
    player_rig->offset = between < 12. * 12. && d > 6. * 6. && d < 35. * 35.;
    ++player.attached;
    campaign->report("rig.bound", player.attached, player_rig->offset, campaign->epoch);
    return true;
}

static unsigned deliver(const Campaign *campaign) {
    const CandidateIdentity *guest = campaign->guest;
    if (!actor_ready(campaign))
        return 1;
    if (rig) {
        uintptr_t motion, action;
        TandemRead read = campaign->read;
        if (rig->actor != guest->actor || rig->handle != guest->handle
            || !GET(guest->controller.motion, 0x28, motion)
            || !GET(guest->controller.action, 0, action))
            return 2;
        if (!player_inputs(guest->actor, &guest->controller, motion, action)) {
            /* Map/animation changes can put both readers back on AC6's
               original descriptor. Retire only our old views; join_reader
               revalidates the entire controller before opening a new pair. */
            if (motion != guest->actor + 0x4720 || action != motion
                || (player.reattached && campaign->now - player.reattached < 1300))
                return 2;
            player.reattached = campaign->now;
            campaign->report("rig.reset", rig->motion.receipts, rig->actions.receipts,
                             campaign->epoch);
            player_forget();
        }
    }
    MotionCodec api = {(PackTurn)(campaign->image + 0x954cb0),
                       (PackMotion)(campaign->image + 0x952e70),
                       (ReadMotion)(campaign->image + 0x953230)};
    if (!rig && !matches(campaign->image, campaign->read))
        return 3;
    PilotPose pose = {.time =
                          (float)(((rig ? campaign->now - rig->start : 0) + 50) % 999000) * .001f};
    CPlayback *v = &player.visible;
    pose.angles[1] = v->yaw;
    double factor = 0;
    if (rig && rig->offset) {
        double d2 = 0;
        for (unsigned j = 0; j < 3; j++) {
            double delta = v->xyz[j] - campaign->state->xyz1000[j] * .001;
            d2 += delta * delta;
        }
        if (!rig->departing && (d2 > 9. * 9. || campaign->down || campaign->peer_down))
            rig->departing = campaign->now;
        factor = rig->departing ? fmax(0., 1. - (campaign->now - rig->departing) / 270.) : 1.;
        if (factor <= 0)
            rig->offset = false;
    }
    for (unsigned j = 0; j < 3; j++) {
        double shift = rig ? rig->separation[j] * factor : 0;
        pose.center[j] = campaign->center[j];
        pose.aim[j] = (float)(v->look[j] + shift);
        pose.world[j] = (float)(v->xyz[j] + shift);
        pose.velocity[j] = v->velocity[j];
    }
    /* Only the remote presentation is relative to this floor. Preserve
       the sampled world-space peer_xyz for scripts, vitals and hits. */
    if (rig && !rig->offset && !campaign->down && !campaign->peer_down
        && deck_present(&player.lead, &player.deck, v, campaign->state->xyz1000,
                        campaign->state->candidate_xyz, campaign->now, &pose))
        ++player.carried;
    else
        player.lead = (DeckLead){0};
    MotionPacket packet;
    if (!motion_bus_encode(&api, &pose, &packet))
        return 4;
    if (!rig) {
        if (!motion_bus_roundtrip(&api, &pose, &packet, campaign_millis))
            return 5;
        if (!join_reader(campaign))
            return 6;
        if (rig->offset)
            return 0; /* preserve the measured deployment on this tick */
    }
    if (!motion_bus_publish(&rig->motion, rig->epoch, ++rig->seq, campaign->now, &packet.helper,
                            packet.bytes, packet.len))
        return 7;
    int64_t height = (int64_t)campaign->state->candidate_xyz[1] - campaign->peer_xyz[1];
    if (height >= INT32_MIN && height <= INT32_MAX) {
        player.floor.at = campaign->now;
        player.floor.local = !!player.deck.frame.surface;
        player.floor.remote = !!v->deck.surface;
        player.floor.pilot = !!player.lead.count + 2u * rig->offset;
        player.floor.vertical = (int32_t)height;
        player.floor.lag = player.lead.lag;
        player.floor.lead = (uint32_t)lround(1000. * player.lead.advance);
    }
    bool fresh = player.track.received && campaign->now >= player.track.received
                 && campaign->now - player.track.received <= 180;
    watch_body(&rig->pace, campaign, &player.gestures, campaign->down && camera_following(),
               rig->schedule && fresh, (CadenceRequest)(campaign->image + 0x745870));
    cg_observe(&player.gestures, campaign->down ? recovery_spectator_id(campaign) : 0,
               campaign->now);
    cg_apply(campaign, &player.gestures, &rig->actions, rig->epoch);
    return 0;
}

void player_mark(const Campaign *campaign, uint32_t marker) {
    if (!campaign || !marker || !campaign->report || !campaign->linked || !player.floor.at
        || player.epoch != campaign->epoch || player.peer != campaign->peer_epoch
        || player.room != campaign->room || player.scene != campaign->scene
        || player.peer_scene != campaign->peer_scene || campaign->now < player.floor.at
        || campaign->now - player.floor.at > 60000)
        return;
    uint64_t flags = player.floor.local | (player.floor.remote << 1) | (player.floor.pilot << 2);
    uint64_t age =
        (campaign->now - player.floor.at) | (flags << 16) | ((uint64_t)player.floor.lead << 20);
    uint64_t gap =
        (uint32_t)player.floor.vertical | ((uint64_t)(uint16_t)(player.floor.lag / 10) << 32);
    campaign->report("rig.mark", marker, (int64_t)age, (int64_t)gap);
}

void player_tick(Campaign *campaign) {
    if (!campaign->engine || !campaign->world || !campaign->linked
        || campaign->state->gate != GATE_INACTIVE)
        return;
    /* Pose exchange bootstraps the seat before the two-pilot admission.
       Matching an Arena map is not a campaign attempt. Neither pilot
       needs to publish even a position in personal activities. */
    if (story_activity(campaign->mission) != STORY_CAMPAIGN)
        return;
    /* Read the local passenger frame on render turns too, not just
       on network sends. Otherwise 120 Hz can repeat a floor sample. */
    DeckReading surface;
    bool riding = !campaign->down && !story_paused() && deck_read(campaign, &surface);
    if (!riding || player.deck.read != campaign->now)
        deck_sample(&player.deck, riding ? &surface : NULL, campaign->state->xyz1000,
                    campaign->now);
    player.contacts += riding;
    player.rides += player.deck.frame.surface != 0;
    if (!track_out(campaign))
        ++player.failures;
    if (!campaign->synced || story_paused())
        return;
    cg_capture(campaign, &player.gestures);
    unsigned err = 0;
    if (campaign->guest) {
        err = deliver(campaign);
        if (err)
            ++player.failures;
    }
    if (!player.last_diagnosis || campaign->now - player.last_diagnosis >= 1900) {
        campaign->report("player.frames", player.sequence, player.received, player.rejected);
        campaign->report("player.playback", cp_buffer(&player.track), err, player.failures);
        if (rig) {
            watch_report(&rig->pace, campaign, &player.gestures);
            campaign->report("rig.consumer", recovery_simulation(), atomic_load(&rig->motion.polls),
                             atomic_load(&rig->motion.refused));
            campaign->report("rig.motion", rig->motion.receipts, rig->motion.overwrites,
                             rig->motion.expired);
            campaign->report("rig.action", rig->actions.receipts, player.gestures.applied,
                             player.gestures.refused);
            campaign->report("rig.drop", player.gestures.skipped, rig->actions.expired,
                             player.gestures.dropped);
            campaign->report("rig.lanes", player.gestures.deferred, player.gestures.unstalled,
                             player.gestures.unread);
            campaign->report("rig.resends", player.gestures.reposted, player.gestures.abandoned,
                             player.gestures.uncertain);
            if (player.gestures.backpressure || player.gestures.aged_out)
                campaign->report("rig.pressure", player.gestures.backpressure,
                                 player.gestures.aged_out, player.gestures.count);
            double err2 = 0;
            for (unsigned j = 0; j < 3; j++) {
                double delta = campaign->state->candidate_xyz[j] - (double)campaign->peer_xyz[j];
                err2 += delta * delta;
            }
            campaign->report("rig.distance", llround(sqrt(err2)),
                             campaign->now - player.track.received, rig->offset);
            if (player.contacts || player.rides || player.carried || player.visible.deck.surface) {
                campaign->report("rig.carrier", player.contacts, player.rides, player.carried);
                campaign->report("rig.support", player.deck.frame.surface,
                                 player.visible.deck.surface, llround(player.lead.advance * 1000.));
                campaign->report("rig.axes", player.lead.delta, player.lead.lag,
                                 (int64_t)campaign->state->candidate_xyz[1]
                                     - campaign->peer_xyz[1]);
                player.contacts = player.rides = player.carried = 0;
            }
        }
        player.last_diagnosis = campaign->now;
    }
}
