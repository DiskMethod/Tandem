/* Flight coordinator. The game invokes retail methods on its own threads.
   Steam and disk are worker-only; no file or networking wait in a game
   callback. All per-room modules use a single serialized, generation-bound
   context. Damage, script and presentation consumers use private snapshots. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdatomic.h>
#include "runtime/context.h"
#include "content/live.h"
#include "runtime/markers.h"
#include "field/field.h"
#include "pilot/seat.h"
#include "runtime/dispatch.h"
#include "network/transport.h"
#include "network/previous.h"
#include "network/outbox.h"
#include "ui/cockpit.h"
#include "ui/ac6/game.h"
#include "ui/version.h"
#include "assembly/assembly.h"
#include "pilot/pilot.h"
#include "pilot/camera/spectator.h"
#include "pilot/combat/stock.h"
#include "pilot/weapons/launch.h"
#include "world/world.h"
#include "campaign/campaign.h"
#include "recovery/bridge.h"

enum { FLIGHT_POSTS = 512 };

typedef struct {
    const char *name;
    uint64_t ms, room;
    int64_t x, y, z;
    unsigned role;
} Post;

typedef void (*Step)(uintptr_t, uintptr_t);
typedef void (*Menu)(uintptr_t, float, uintptr_t);
static SRWLOCK guard = SRWLOCK_INIT;
static WingLink link;
static MarkLog marks;

static struct {
    Campaign c;
    TDWatch content;
    StoryDecision pending_decision;
    uint64_t action_epoch, action_peer;
    TandemState s;
    TandemContinuity history;
    TandemIdentity identity;
    uint64_t handle;
    uint64_t start, last_engine, last_map, last_menu, checked, heartbeat, report, sampled;
    uint64_t pending_until, last_online, stock;
    unsigned action, steps, skipped, invalid, loss, eligible;
    unsigned registrations;
    bool installed, menu, world, panel, focus, recovery, story, ready, exit_requested, paired,
        unloaded, field;
    atomic_uint missed;
    TcOutbox outgoing;
    Post posts[FLIGHT_POSTS];
    unsigned written, logged, overrun;
} flight;

static struct {
    uint64_t ticks, frequency, start;
} timebase;

uint64_t campaign_millis(void) {
    LARGE_INTEGER now;
    if (!timebase.frequency || !QueryPerformanceCounter(&now)
        || (uint64_t)now.QuadPart < timebase.ticks)
        return GetTickCount64();
    uint64_t delta = (uint64_t)now.QuadPart - timebase.ticks;
    return timebase.start + delta / timebase.frequency * 1000
           + delta % timebase.frequency * 1000 / timebase.frequency;
}

static void stamp(void) {
    LARGE_INTEGER freq, now;
    if (QueryPerformanceFrequency(&freq) && freq.QuadPart >= 1000
        && QueryPerformanceCounter(&now)) {
        timebase.start = GetTickCount64();
        timebase.ticks = now.QuadPart;
        timebase.frequency = freq.QuadPart;
    }
}

#include "runtime/diagnostics.inc"

#include "runtime/messages.inc"

#include "runtime/update.inc"

#include "runtime/callbacks.inc"

#include "runtime/status.inc"

static void cycle(void) {
    Campaign *campaign = &flight.c;
    uint64_t now = campaign_millis();
    flight.heartbeat = now;
    synchronize(now);
    if (!flight.checked || now - flight.checked > 1500) {
        if (flight.registrations != 63 || !flight.field || !flight.focus || !camera_available())
            registration();
        flight.checked = now;
    }
    if (now - flight.last_engine > 140 && now - flight.last_menu > 140
        && now - flight.sampled >= 65) {
        observe_game(now);
        action(!campaign->world || campaign_turn_back(flight.action)
               || flight.action == CAMPAIGN_PAUSE || flight.action == CAMPAIGN_SKIP
               || flight.action == CAMPAIGN_DECLINE || flight.action == CAMPAIGN_END_WAIT
               || (story_paused()
                   && (flight.action == CAMPAIGN_RESTART || flight.action == CAMPAIGN_RETRY
                       || flight.action == CAMPAIGN_CONFIRM)));
        world_tick(campaign);
        story_guarded(campaign, &flight.pending_decision);
        player_check(campaign);
        campaign->action = 0;
    }
    if (story_unpair()) {
        link.library.flight.detached = true;
        if (link.peer.id)
            wing_leave(&link);
        flight.exit_requested = true;
        flight.action = 0;
        synchronize(now);
        campaign->action = CAMPAIGN_LEAVE;
        story_tick(campaign);
        campaign->action = 0;
    }
    mark_tick(&marks, campaign);
    points_sample(campaign, wing_owner(), link.peer.id);
    unsigned input = cockpit_tick(&link, campaign, story_status(), status());
    library_evidence(campaign);
    session_diagnostics();
    if (input && points_input(campaign, input))
        input = 0;
    if (input == CAMPAIGN_MARK)
        incident(campaign, mark_now(&marks, campaign, link.flow.host));
    else if (input == CAMPAIGN_LEAVE) {
        flight.exit_requested = true;
        flight.action = 0;
        synchronize(now);
        campaign->action = CAMPAIGN_LEAVE;
        story_tick(campaign);
        campaign->action = 0;
    } else if (input && (campaign->linked || campaign_turn_back(input))) {
        campaign->wait_ticket = input == CAMPAIGN_END_WAIT ? story_wait_ticket() : 0;
        campaign->action_clip = input == CAMPAIGN_SKIP ? story_skip_ticket() : 0;
        flight.action_epoch = campaign->epoch;
        flight.action_peer = campaign->peer_epoch;
        flight.pending_decision = input == CAMPAIGN_RETRY ? story_retry_request(campaign)
                                  : input == CAMPAIGN_CONFIRM || input == CAMPAIGN_DECLINE
                                      ? story_decision(campaign)
                                      : (StoryDecision){0};
        flight.action = input;
        flight.pending_until = now + 3100;
    }
    if (!flight.report || now - flight.report > 2000) {
        pace_report();
        report("runtime.tick", flight.registrations, flight.steps, atomic_load(&flight.missed));
        report("runtime.ui", display_count(), display_error(), link.online);
        report("runtime.phase", campaign->mission, campaign->peer_mission, flight.eligible);
        if (link.peer.id || campaign->room) {
            report("link.quality", link.received, link.sent, link.latency);
            report("link.dropped", link.rejected + flight.invalid, link.failed, flight.loss);
            report("link.age", link.flow.last_seen ? now - link.flow.last_seen : 0,
                   campaign->linked, campaign->synced);
            const TcLoad *q = &flight.outgoing.load;
            report("link.queue", q->peak, q->wide, q->stalled);
            report("link.movement", q->coalesced, q->stale, q->max_age);
            const WingTraffic *tx = &link.sent_bytes, *rx = &link.received_bytes;
            report("link.tx-bytes", tx->plain, tx->bytes, tx->packed);
            report("link.rx-bytes", rx->plain, rx->bytes, rx->packed);
            if (link.clock.echoes)
                report("link.rtt", link.clock.echoes, link.clock.total_ms, link.clock.peak_ms);
        }
        flight.outgoing.load = (TcLoad){0};
        link.sent_bytes = link.received_bytes = (WingTraffic){0};
        link.clock.echoes = link.clock.total_ms = link.clock.peak_ms = 0;
        if (flight.overrun) {
            report("log.overflow", flight.overrun, 0, 0);
            flight.overrun = 0;
        }
        flight.report = now;
    }
    check_remote();
}

void campaign_run(uintptr_t image, TandemRead read, HANDLE log) {
    stamp();
    uint64_t now = campaign_millis();
    AcquireSRWLockExclusive(&guard);
    flight.c = (Campaign){.image = image,
                          .read = read,
                          .state = &flight.s,
                          .self = &flight.history.last,
                          .epoch = 1,
                          .now = now,
                          .mission = -1,
                          .peer_mission = -1,
                          .content = &flight.content,
                          .send = post,
                          .notice = cockpit_note,
                          .report = report,
                          .settle = recovery_settle,
                          .finish_down = recovery_finish_down,
                          .point_ready = points_ready,
                          .point_title = story_point_title,
                          .attention = world_attention,
                          .projection_fence = world_projection_fence,
                          .cohort = world_cohort,
                          .interest = world_interest,
                          .step = world_step,
                          .step_current = world_step_current,
                          .release_cut = world_release_cut};
    flight.start = flight.heartbeat = now;
    flight.s.mission = flight.s.selection = -1;
    link.flow.mission = link.mission = -1;
    link.epoch = 1;
    /* The module uses launcher mailboxes. Enabling the library does not
       attach a TlPort or start the storage worker. */
    link.library.enabled = flight.c.library = true;
    link.library.selection.status = TDP_WAIT;
    report("runtime.start", TC_VERSION, 2, 6);
    TDContentStamp stamp_id = td_content_stamp();
    /* Short readable prefixes for comparisons. The link checks all bytes. */
    uint64_t gameplay = 0, registry = 0;
    for (unsigned i = 0; i < 6; i++) {
        gameplay = (gameplay << 8) | stamp_id.gameplay[i];
        registry = (registry << 8) | stamp_id.registry[i];
    }
    report("runtime.content", gameplay, registry, TD_PROGRESS_COUNT);
    report("runtime.population", TD_COUNT_W_SLOTS, TD_COUNT_WAVE_PEAK, TD_COUNT_WAVE_RECIPIENTS);
    if (tandem_source() >= 0)
        report("runtime.build", tandem_source(), TC_VERSION, 0);
    story_menu_handler(after_menu);
    story_map_presentation(recovery_map_presentation);
    registration();
    unsigned surfaces = ac_install(image, read);
    flight.c.point_advice = (surfaces & AC_TOAST) != 0;
    cockpit_native(surfaces);
    report("ui.native", surfaces, 0, 0);
    flight.ready = true;
    ReleaseSRWLockExclusive(&guard);
    bool lobby = false;
    uint64_t inspection = 0;
    unsigned consistent = 0;
    for (;;) {
        uint64_t current_ms = campaign_millis();
        if (link.library.selection.status != TDP_COMPILED && current_ms >= inspection) {
            TDProfileStatus result = td_live_gameplay(read, image);
            if (result == TDP_COMPILED)
                consistent++;
            else
                consistent = 0;
            if (result != TDP_COMPILED || consistent >= 2) {
                if (link.library.selection.status != result) {
                    AcquireSRWLockExclusive(&guard);
                    link.library.selection.status = result;
                    report("runtime.gameplay", TD_GAMEPLAY, result, consistent);
                    ReleaseSRWLockExclusive(&guard);
                }
            }
            inspection = current_ms + 250;
        }
        /* Establish the account before the first friend scan. Disk and
           Steam calls are confined to this worker outside the game lock. */
        uint64_t owner = wing_owner();
        previous_prepare(&link, owner);
        wing_find(&link, campaign_millis(), owner && cockpit_friends());
        wing_sessions(&link, lobby);
        wing_pump(&link, incoming);
        wing_library(&link, lobby);
        AcquireSRWLockExclusive(&guard);
        cycle();
        uint64_t paired = flight.c.linked ? flight.c.room : 0;
        bool garage_pair = flight.c.mission == AC6_GARAGE_MISSION && link.library.flight.rejoin
                           && link.library.flight.active && tl_private(&link.library);
        lobby = !locked_out() && (!flight.c.mission_view || garage_pair)
                && (flight.c.mission == AC6_GARAGE_MISSION
                    || (!flight.c.world && flight.c.mission <= 0));
        ReleaseSRWLockExclusive(&guard);
        flush();
        drain(log);
        points_io();
        previous_confirm(&link, wing_owner(), paired);
        Sleep(link.peer.id ? 4 : 14);
    }
}
