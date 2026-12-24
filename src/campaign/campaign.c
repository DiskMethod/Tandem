/* The game owns its campaign, journal, checkpoints, payouts and saves.
   Tandem matches live inputs and AC6 UI actions, never transfers outcomes. */
#include "campaign/campaign.h"
#include "recovery/writer.h"
#include "campaign/progress/departure_state.h"
#include "network/echo.h"
#include "campaign/interactions/gauge.h"
#include "campaign/menu/titles.h"
#include "world/world.h"
#include <stdio.h>
#include <stdarg.h>

/* Titles are from this AC6 installation. A display failure cannot
   change what point is selected, what a partner receives, or consent. */
bool story_point_title(const Campaign *campaign, unsigned ordinal, char out[POINT_CAPTION]) {
    _Static_assert(TITLE_BYTES == POINT_CAPTION, "native mission caption width");
    return campaign && campaign->read && campaign->image && out && ordinal
           && ordinal <= TD_PROGRESS_COUNT
           && mission_title(campaign->read, campaign->image, td_mission_at(ordinal - 1), out);
}

#include "campaign/state.inc"

enum StoryActivity story_activity(int32_t id) {
    return contract(id) ? STORY_CAMPAIGN : STORY_NONE;
}

bool story_quiet(void) {
    return story.quiet;
}

bool story_reading(void) {
    return story.input.reader.waiting;
}

bool story_intermission(void) {
    return story.me.pause || story.input.reader.local || story_reading();
}

bool story_paused(void) {
    return story.me.pause || story.departure.hold || story.input.reader.waiting
           || atomic_load(&control.waiting);
}

unsigned story_partner_activity(void) {
    return story.peer.duo.activity;
}

unsigned story_partner_kits(void) {
    return story.peer.duo.kits;
}

bool story_skippable(void) {
    return story.skippable;
}

uint64_t story_skip_ticket(void) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return story.skippable && local->clip && peer->clip && local->scene == peer->scene
                   && story.clip_token == atomic_load(&control.probe)
                   && story.clip_token != atomic_load(&control.skipped)
               ? ((uint64_t)local->clip << 32) | peer->clip
               : 0;
}

/* The accepted sortie can coexist with a briefing, and the garage
   can exist without a pending offer at all. Neither "Cancel sortie"
   nor a hidden Decline row is the right control for a movie wait. */
enum { SHOW_BEFORE = 1, SHOW_AFTER, SCENE_BEFORE, SCENE_AFTER, SCRIPT_AFTER, SCENE_HANDOFF };

static uint64_t show_key(unsigned kind, uint64_t instance) {
    return ((uint64_t)kind << 60) | (instance & UINT64_C(0xfffffffffffffff));
}

static uint64_t reel_wait(void) {
    unsigned phase = story.me.reel.phase;
    if (phase != REEL_READY && phase != REEL_GO && phase != REEL_DONE && phase != REEL_OUT)
        return 0;
    return show_key(phase >= REEL_DONE ? SHOW_AFTER : SHOW_BEFORE, story.projection.token);
}

static uint64_t scene_wait(bool finish) {
    uint64_t visit = (uint64_t)story.cinema.scope << 24;
    visit |= story.me.cue.seq ? story.me.cue.seq : story.cinema.other & 0xffffff;
    return show_key(finish ? SCENE_AFTER : SCENE_BEFORE, visit);
}

static uint64_t handoff_wait(void) {
    return show_key(SCENE_HANDOFF, ((uint64_t)story.cinema.scope << 16) | story.me.cue.seq);
}

uint64_t story_wait_ticket(void) {
    uint64_t r = reel_wait();
    if (r)
        return r;
    if (story.me.cue.phase == CINE_WAIT)
        return scene_wait(false);
    if (cine_handoff(&story.me.cue))
        return handoff_wait();
    if (story.cinema.held)
        return scene_wait(true);
    return story.input.waiting_film && story.input.token
                   && atomic_load(&bridge.active) == story.input.token
               ? story.input.film_wait
               : 0;
}

static bool end_wait(const Campaign *campaign, uint64_t ticket) {
    return ticket && campaign->action == CAMPAIGN_END_WAIT && campaign->wait_ticket == ticket;
}

uint16_t story_selection(void) {
    const StoryFrame *local = &story.me;
    if (local->pending)
        return local->pending;
    if (story.post && !local->focus && (uint16_t)story.post == local->consent)
        return local->consent;
    if (local->plan.kind == PLAN_SORTIE && local->plan.stage != PLAN_CANCELED)
        return local->plan.id;
    return local->menu_mode ? local->highlight : 0;
}

static uint32_t serial(void) {
    if (++next_token == 0)
        ++next_token;
    return next_token;
}

static bool recent(uint64_t now, uint64_t t, uint64_t ms) {
    return t && now >= t && now - t < ms;
}

static void say(const char *fmt, ...) {
    if (story.status[0])
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(story.status, sizeof story.status, fmt, ap);
    va_end(ap);
}

const char *story_status(void) {
    return story.status;
}

enum StoryCue story_cue(void) {
    return story.cue;
}

enum StoryIssue story_issue(void) {
    return story.issue;
}

static void note(const Campaign *campaign, const char *text) {
    if (campaign->notice)
        campaign->notice(text, 4200);
}

static void trace(const Campaign *campaign, const char *text, int64_t a, int64_t b, int64_t d) {
    if (campaign->report)
        campaign->report(text, a, b, d);
}

#include "campaign/validate_frame.inc"

static void reset_inputs(void) {
    reading_disarm();
    story.me.reading = (ReadingWire){0};
    atomic_store(&bridge.listening, 0);
    atomic_store(&bridge.active, 0);
    atomic_store(&scan.live, 0);
    atomic_store(&scan.active, 0);
    atomic_store(&bridge.encounter, 0);
    atomic_store(&bridge.moments.armed, 0);
    atomic_store(&bridge.moments.clock, 0);
    atomic_store(&bridge.question, 0);
    atomic_store(&bridge.dialog, 0);
    atomic_store(&bridge.answer, 0);
    atomic_store(&bridge.release, 0);
    atomic_store(&bridge.taken, 0);
    story.input = (Inputs){0};
    StoryFrame *local = &story.me;
    memset(local->known, 0, sizeof local->known);
    memset(local->on, 0, sizeof local->on);
    memset(local->hit, 0, sizeof local->hit);
    memset(local->level, 0, sizeof local->level);
    memset(local->cycles, 0, sizeof local->cycles);
    local->moments = (MomentWire){0};
    local->milestones = (MilestoneWire){0};
    atomic_store(&bridge.radio.node.scope, 0);
    local->radio = (RadioTx){0};
    local->speech = (RadioRx){0};
    local->waves = (WaveWire){0};
    local->gauge = (GaugeWire){0};
    local->supply = 0;
    local->boarding_site = local->boarding_stage = BOARDING_ABSENT;
    local->dialog = local->answer = local->agreed = local->released = local->veto = 0;
}

static void reset_story(const Campaign *campaign) {
    atomic_store(&bridge.outcome, 0);
    atomic_store(&bridge.outcome_until, 0);
    atomic_store(&bridge.result_path, 0);
    atomic_store(&bridge.loss_reads, 0);
    atomic_store(&control.wait, 0);
    retire_disarm();
    disarm();
    reset_inputs();
    atomic_store(&bridge.armed, 0);
    atomic_store(&bridge.pressed, 0);
    atomic_store(&bridge.garage, 0);
    atomic_store(&bridge.opening, 0);
    atomic_store(&bridge.invitation, 0);
    atomic_store(&bridge.natural, 0);
    atomic_store(&bridge.review, 0);
    atomic_store(&bridge.capture_until, 0);
    story = (Story){0};
    story.me.room = campaign->linked && campaign->action != CAMPAIGN_LEAVE ? campaign->room : 0;
    story.me.host = (uint8_t)campaign->host;
    story.me.table = STORY_SCHEMA;
    story.me.version = STORY_VERSION;
    if (story.me.room)
        trace(campaign, "story.slots", story_hooks, STORY_SLOTS, atomic_load(&installed));
}

#include "campaign/progress/resolution.h"
#include "campaign/interactions/hazards.inc"
static bool ed_receive(const Campaign *, const void *, size_t, bool);
static bool sc_receive(const Campaign *, const void *, size_t);
static bool wave_receive(const Campaign *, const void *, size_t);
static void wave_extend(const Campaign *, const StoryFrame *);

bool story_receive(const Campaign *campaign, uint16_t type, const void *data, size_t n) {
    if (type == ED_PACKET || type == ED_PART)
        return ed_receive(campaign, data, n, type == ED_PART);
    if (type == SC_PACKET)
        return sc_receive(campaign, data, n);
    if (type == WAVE_PACKET)
        return wave_receive(campaign, data, n);
    if (type == TRIP_PACKET)
        return trip_receive(campaign, data, n);
    if (type == NOMINATE)
        return suggestion_receive(campaign, data, n);
    if (!campaign || !campaign->linked || !campaign->room || type != STORY_PACKET
        || n != sizeof(StoryFrame) || !data)
        return false;
    StoryFrame frame;
    memcpy(&frame, data, sizeof frame);
    if (frame.room != campaign->room || frame.host == campaign->host || !frame_valid(&frame))
        return false;
    if (story.me.room != campaign->room || story.me.host != campaign->host)
        reset_story(campaign);
    if (story.peer.seq && (int32_t)(frame.seq - story.peer.seq) <= 0)
        return false;
    TcReceipt echo = tc_receipt(&story.flight_receipts, frame.duo.echo, campaign->now);
    duo_observe(&story.departure, &story.me.duo, &frame.duo, frame.seq, echo.at, campaign->now);
    story.peer = frame;
    story.rx = campaign->now;
    remember_finish();
    return true;
}

static bool peer_fresh(const Campaign *campaign) {
    return campaign->linked && campaign->room && campaign->room == story.me.room
           && campaign->room == story.peer.room && story.me.host == campaign->host
           && story.peer.host != campaign->host && recent(campaign->now, story.rx, FRESH);
}

static bool same_attempt(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return peer_fresh(campaign) && campaign->epoch && campaign->peer_epoch
           && local->epoch == campaign->epoch && peer->epoch == campaign->peer_epoch
           && peer->saw_epoch == campaign->epoch && local->live && local->live == peer->live
           && campaign->mission == local->live && campaign->peer_mission == peer->live
           && local->mode && peer->mode && local->mode == peer->mode && !local->menu_mode
           && !peer->menu_mode && (!local->pending || local->pending == local->live)
           && (!peer->pending || peer->pending == peer->live);
}

/* A live link can already acknowledge a new epoch while one game is
   still on its previous attempt. In particular, on the second retry
   BOTH frames have a measured spawn. The new receipt names the exact
   pair it replaced; use that lineage for presentation, never admission. */
static bool retry_predecessor(const StoryFrame *older, const StoryFrame *newer) {
    const DuoWire *next = &newer->duo;
    const DuoArrival *from = &next->arrival;
    if (!duo_retry_load(next->ticket) || !newer->live || !older->epoch || older->host == newer->host
        || older->menu_mode || older->pending
        || (next->state != DUO_LOADING && next->state != DUO_READY)
        || (older->live && (older->live != newer->live || older->mode != newer->mode))
        || older->epoch != (older->host ? from->host : from->wing))
        return false;
    return duo_vote_load(next->ticket) || (from->ticket && from->ticket == older->duo.ticket);
}

/* During teardown the pilot still sends fresh heartbeats for the last
   paired world but AC6 reports no map. This is not a disconnect or
   proof of where that pilot will load next. */
static bool between_worlds(const StoryFrame *frame) {
    const DuoArrival *pair = &story.departure.anchor;
    return pair->ticket && frame->duo.ticket == pair->ticket
           && frame->epoch == (frame->host ? pair->host : pair->wing) && !frame->live
           && !frame->focus && !frame->pending && !frame->menu_mode && !frame->handoff
           && frame->hall.source != HALL_RETIRE && frame->hall.source != HALL_UNPAIR
           && (frame->duo.state == DUO_FLYING || frame->duo.state == DUO_RECOVER)
           && (frame->duo.activity == DUO_IDLE || frame->duo.activity == DUO_LOAD_VIEW);
}

enum { ROW_ORDINARY, ROW_UNRESOLVED, ROW_ALTERNATIVES };

static unsigned row_kind(uint16_t id, unsigned mode) {
    const Contract *x = contract(id);
    if (!x || mode != MODE_STORY || !x->group)
        return ROW_ORDINARY;
    /* Authored route membership alone is not a choice. A sibling can
       temporarily lack a clickable row, so count actual journal unlocks
       too. An absent list proves neither a choice nor its absence. */
    const StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t offered = local->available | peer->available;
    if (local->menu_mode == mode)
        offered |= local->menu_mask;
    if (peer->menu_mode == mode)
        offered |= peer->menu_mask;
    if (offered & (group_mask(x) & ~bit_for(id)))
        return ROW_ALTERNATIVES;
    return local->menu_mode == mode && peer->menu_mode == mode ? ROW_ORDINARY : ROW_UNRESOLVED;
}

static bool branch(uint16_t id, unsigned mode) {
    /* Outside the list the original route consent requirement remains. */
    return row_kind(id, mode) != ROW_ORDINARY;
}

bool story_approved(const Campaign *campaign) {
    const DuoDeparture *departure = &story.departure;
    if (!campaign || !atomic_load(&installed) || story.exit.active
        || (story.exit.token && atomic_load(&control.retired) == story.exit.token)
        || !same_attempt(campaign) || !departure->eligible || departure->local != campaign->epoch
        || departure->other != campaign->peer_epoch || departure->interrupted
        || story.me.duo.state != DUO_FLYING || story.peer.duo.state != DUO_FLYING
        || story.me.duo.ticket != story.peer.duo.ticket
        || duo_silence(departure, campaign->now) >= DUO_HICCUP)
        return false;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (field_action(local->plan.kind) && local->plan.stage == PLAN_APPLIED
        && story.attempt == campaign->epoch)
        return false;
    return !branch(local->live, campaign->host ? local->mode : peer->mode)
           || (!local->route_veto && !peer->route_veto && story.consent_mode == local->mode
               && local->consent == local->live && peer->consent == local->live);
}

bool story_check_motion(void) {
    return story.motion.hold || story.motion.remote;
}

bool story_simulation(const Campaign *campaign) {
    return story_approved(campaign) && !failed_sortie() && !story_check_motion()
           && !duo_verifying(&story.motion) && !story.motion.checking;
}

bool story_tag_live(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    return campaign && !campaign->down && campaign->world && local->focus && peer->focus
           && !local->pause && !peer->pause && !local->film && !peer->film && !local->down
           && !peer->down && !local->pending && !peer->pending && !story.quiet
           && recent(campaign->now, story.rx, 450) && story_simulation(campaign);
}

#include "campaign/protocol.inc"

#include "campaign/progress/journal.inc"
#include "campaign/progress/rescue.inc"
#include "campaign/presentation/cinema.h"
#include "campaign/presentation/reels.inc"
static bool waiting_result(void);
#include "campaign/progress/outcomes.inc"
#include "campaign/progress/observe.inc"
#include "campaign/publish.inc"
#include "campaign/events/encounter.inc"
#include "campaign/interactions/resupply.inc"
#include "campaign/interactions/boarding.inc"
#include "campaign/interactions/boundaries.inc"
#include "campaign/presentation/phrase.inc"
#include "campaign/interactions/doors.inc"
#include "campaign/events/directors.inc"
#include "campaign/events/score.inc"
#include "campaign/events/score_moment.inc"
#include "campaign/events/moments.inc"
#include "campaign/interactions/readers.inc"
#include "campaign/presentation/films.inc"
#include "campaign/events/milestones.inc"
#include "campaign/presentation/radio.inc"
#include "campaign/events/wave_pages.h"
#include "campaign/events/waves.inc"
#include "campaign/events/opening.inc"
#include "world/behavior/guidance.h"
#include "campaign/events/hints.inc"
#include "campaign/interactions/circuits.inc"
#include "campaign/interactions/inputs.inc"
#include "campaign/interactions/dialogue.inc"
#include "campaign/interactions/eligibility.inc"
#include "campaign/selection/plan.inc"
#include "campaign/selection/mission_list.inc"
#include "campaign/progress/capture.inc"
#include "campaign/selection/mission_choice.inc"
#include "campaign/selection/readiness.inc"
#include "campaign/selection/commit.inc"
#include "campaign/progress/team_failure.inc"
#include "campaign/selection/propose.inc"
#include "campaign/selection/backup_gate.inc"
#include "campaign/selection/suggestions.inc"
#include "campaign/selection/sortie_consent.inc"
#include "campaign/selection/restart_consent.inc"
#include "campaign/selection/vote.inc"
#include "campaign/selection/briefing.inc"
#include "campaign/menu/status.inc"
#include "campaign/progress/contact.h"
#include "campaign/progress/departure.inc"
#include "campaign/menu/offer.inc"
#include "campaign/menu/decision.inc"
#include "campaign/progress/retire.inc"

bool story_title_ready(const Campaign *campaign) {
    return campaign && campaign->room && campaign->linked && !campaign->world && !story.left_title
           && !story.exit.active && campaign->room == story.me.room && story.me.duo.armed
           && story.peer.duo.armed && peer_fresh(campaign);
}

void story_guarded(const Campaign *campaign, const StoryDecision *shown) {
    if (!campaign)
        return;
    story.cue = CUE_NONE;
    story.issue = ISSUE_NONE;
#if !defined(_WIN32) || defined(STORY_TEST)
    callback_clock = campaign->now;
#endif
    /* A garage can exist without a co-op room. AC6's stock actions
       must not silently become solo campaign launches on a missing
       room, title mismatch, focus change or link loss. */
    atomic_store(&bridge.library, campaign->library);
    if (campaign->library) {
        bool crew = campaign->linked && campaign->room && campaign->crew_present
                    && !point_empty(campaign->campaign_id) && campaign->room == story.me.room
                    && !story.exit.active && peer_fresh(campaign) && campaign->peer_mission > 0
                    && !story_personal(campaign->peer_mission);
        atomic_store(&bridge.crew_until, crew ? callback_now() + 550 : 0);
        uint32_t id = atomic_exchange(&bridge.unsupported, 0);
        if (id) {
            campaign_evidence(campaign, TD_MISSION, id, 0, id);
            if (campaign->notice && (!campaign->linked || !campaign->point_advice))
                campaign->notice("This campaign mission is not supported by this Tandem build.",
                                 4500);
        }
        if (atomic_exchange(&bridge.crew_refused, 0) && campaign->notice)
            campaign->notice("Both campaign pilots must be present for this sortie.", 3100);
    }
    if (!campaign->room || campaign->action == CAMPAIGN_LEAVE
        || (!campaign->linked
            && (campaign->room != story.me.room || campaign->host != story.me.host))) {
        if (story.me.room || campaign->action == CAMPAIGN_LEAVE)
            reset_story(campaign);
        departure_detached(campaign);
        if (campaign_turn_back(campaign->action) || story.exit.token)
            retire_tick(campaign, false);
        return;
    }
    if (story.me.room != campaign->room || story.me.host != campaign->host)
        reset_story(campaign);
    story.status[0] = 0;
    if (!atomic_load(&installed)) {
        say("Campaign callbacks unavailable. Check the AC6 build and relaunch Tandem.");
        return;
    }
    bool fresh = peer_fresh(campaign);
    uint16_t press = menu_tick(campaign, fresh);
    observe_story(campaign);
    departure_tick(campaign, fresh);
    outcome_tick(campaign, fresh);
    remember_finish();
    last_pilot_tick(campaign);
    if (retire_tick(campaign, fresh)) {
        reading_reset();
        departure_hold(campaign);
        if (campaign->linked)
            publish_story(campaign);
        return;
    }
    rescue_tick(campaign);
    /* The native list may have moved or the story may have received a
       different vote after the UI consumed input. Recheck at execution
       against the refreshed game, not the previous offer's cached name. */
    Campaign withdrawn;
    const Campaign *pressed = campaign;
    unsigned question = ASK_NONE;
    if (campaign->action == CAMPAIGN_RETRY
        || (story.me.retry == PLAN_RETRY && story.retry_selection.kind)) {
        StoryDecision actual = story_retry_request(campaign);
        /* A pending wing request cannot silently vote for a later
           checkpoint while the host is still preparing its proposal. */
        if (story.me.retry == PLAN_RETRY && story.retry_selection.kind
            && !story_same_decision(&actual, &story.retry_selection)) {
            story.me.retry = 0;
            story.retry_at = 0;
            story.urgent = true;
            trace(campaign, "story.retry-changed", story.me.live, story.retry_selection.marker,
                  actual.marker);
        }
        if (shown && campaign->action == CAMPAIGN_RETRY
            && (!actual.kind || !story_same_decision(&actual, shown))) {
            trace(campaign, "panel.changed", shown->kind, actual.kind, campaign->action);
            note(campaign,
                 "Checkpoint unavailable or changed. Review the current mission in CO-OP.");
            withdrawn = *campaign;
            withdrawn.action = 0;
            campaign = &withdrawn;
        }
    }
    if (shown && campaign->action == CAMPAIGN_SKIP
        && (!campaign->action_clip || campaign->action_clip != story_skip_ticket())) {
        note(campaign, "The cutscene changed. No skip vote was sent.");
        withdrawn = *campaign;
        withdrawn.action = 0;
        campaign = &withdrawn;
    } else if (shown
               && (campaign->action == CAMPAIGN_CONFIRM || campaign->action == CAMPAIGN_DECLINE)) {
        StoryDecision actual = story_decision(campaign);
        if (!story_accepts(&actual, campaign->action) || !story_same_decision(shown, &actual)) {
            trace(campaign, "panel.changed", shown->kind, actual.kind, campaign->action);
            note(campaign, "The team request changed. Review the current choice in CO-OP.");
        } else
            question = actual.kind;
        /* Only the owner of this exact prompt gets the button. The
           same tick may also contain a wipe, a dialog, a queued film
           and a mission vote. "Decline" must never fan out to all. */
        withdrawn = *campaign;
        withdrawn.action = 0;
        campaign = &withdrawn;
    }
    /* One Decline releases a presentation wait. Do not feed the same
       action back into the ballot and cancel the selected mission. */
    bool leave_show = campaign->action == CAMPAIGN_DECLINE
                      && (story.me.cue.phase == CINE_WAIT || cine_handoff(&story.me.cue)
                          || story.cinema.held || story.me.reel.phase == REEL_READY
                          || story.me.reel.phase == REEL_GO || story.me.reel.phase == REEL_DONE
                          || story.me.reel.phase == REEL_OUT || story.input.waiting_film);
    cinema_tick(campaign, fresh);
    reel_tick(campaign, fresh);
    contact_tick(campaign);
    Campaign released;
    if (leave_show && !story.input.waiting_film) {
        released = *campaign;
        released.action = 0;
        campaign = &released;
    }
    if (!campaign->world || !fresh || !campaign->engine || !campaign->synced || story.me.film)
        story.me.gauge = (GaugeWire){0};
    if (!story.me.pending)
        story.manual = 0;
    if (fresh) {
        controls_tick(question == ASK_SKIP ? pressed : campaign);
        bool consumed =
            story.departure.eligible && flight_consent(question == ASK_ROUTE ? pressed : campaign);
        bool choice = question == ASK_CHOICE || question == ASK_MISSING;
        if (world_inputs(campaign, choice ? pressed : campaign, choice ? shown : NULL))
            consumed = true;
        if (leave_show && campaign->action == CAMPAIGN_DECLINE) {
            released = *campaign;
            released.action = 0;
            campaign = &released;
        }
        both_down(campaign);
        bool ballot = question == ASK_LIST || question == ASK_SORTIE || question == ASK_RETRY
                      || question == ASK_RESTART || question == ASK_RETURN;
        mission_vote_tick(ballot ? pressed : campaign, press, consumed, ballot ? shown : NULL);
        preparation_tick(question == ASK_PREP ? pressed : campaign);
        idle_status(campaign);
    } else {
        cancel_controls(campaign);
        story.choice = (LocalChoice){0};
        atomic_store(&bridge.natural, 0);
        speech_drop();
        if (story.post && story.me.order.stage < ORDER_GO)
            order_back(campaign, 4);
        disarm();
        if (story.me.plan.kind && story.me.plan.stage < PLAN_RELEASED)
            cancel(campaign, "Team choice canceled: waiting for connection.");
        if (story.rx)
            say("Waiting for your wingmate's campaign state...");
    }
    Ballot *plan = &story.me.plan;
    if (fresh && !campaign->host && !story.me.focus && !story.me.pending && !story.me.film
        && !story.me.menu_mode && plan->kind == PLAN_SORTIE && plan->stage == PLAN_PROPOSED
        && story.follow) {
        atomic_store(&bridge.garage_expires, callback_now() + MENU_MS);
        atomic_store(&bridge.garage, story.follow);
    } else
        atomic_store(&bridge.garage, 0);
    if (story.review.prompt && !backup_reviewing(campaign))
        close_review();
    offer_input(campaign, fresh);
    fill_offer(campaign, fresh);
    suggestion_tick(campaign, fresh);
    /* F2 always has the full state. No constant strip over AC6's credits,
       assembly or movies. Surface a new request even if the host is in
       another screen, except while watching an actual cutscene. */
    story.quiet =
        story_personal(campaign->mission) || story.input.reader.local
        || story.me.reel.phase == REEL_PLAY || loss_presenting(campaign)
        || (live_receipt() && failure_edges(own_edges()))
        || (story.me.film && story.me.cue.phase != CINE_WAIT && !cine_handoff(&story.me.cue))
        || (fresh && !story.me.focus && !story.me.menu_mode
            && (campaign->mission == AC6_GARAGE_MISSION || story_lobby() != LOBBY_UNKNOWN)
            && ((!story.me.plan.kind && !story.post && !waiting_result() && !story.peer.focus
                 && (story.me.order.stage != ORDER_WITHDRAW || story.returned))
                || (story.offer.stage == CARD_ACCEPTED
                    && !recent(campaign->now, story.accepted_at, 7200))));
    local_gates(campaign);
    if (story.input.token && !atomic_load(&bridge.active))
        wave_suspend();
    departure_hold(campaign);
    if (!campaign->linked)
        return;
    publish_story(campaign);
}

void story_tick(const Campaign *campaign) {
    story_guarded(campaign, NULL);
}

#include "campaign/diagnostics.inc"
