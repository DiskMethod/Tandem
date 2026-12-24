/* Display and menu doubles share the actual menu model, without a game,
   network, user profile or controller. */
#include "ui/menu.h"
#include "campaign/campaign.h"
#include "campaign/progress/departure_state.h"
#include "pilot/pilot.h"
#include "pilot/camera/spectator.h"
#include <stdio.h>
#include <string.h>

bool player_linked(void) {
    return true;
}

static unsigned panel_ap = 4817;
static uint64_t panel_self = 1;

uint64_t wing_owner(void) {
    return panel_self;
}

bool wing_switch(WingLink *l, uint64_t expected, bool old_host) {
    if (!wing_can_switch(l) || l->peer.id != expected || l->flow.host != old_host)
        return false;
    l->flow = (TcFlow){.host = !old_host};
    return true;
}

bool recovery_gauge(uint64_t n, unsigned *hp, unsigned *max, unsigned *acs) {
    (void)n;
    *hp = panel_ap;
    *max = 9390;
    *acs = 628;
    return true;
}

bool assembly_callsign(const Campaign *c, bool guest, char *out, size_t size) {
    (void)c;
    (void)guest;
    snprintf(out, size, "Osprey");
    return true;
}

void wing_leave(WingLink *l) {
    l->flow = (TcFlow){0};
    l->peer = (WingFriend){0};
}

bool wing_connect(WingLink *l, unsigned i, uint64_t peer, bool host) {
    const WingFriend *candidate = wing_friend(l, i);
    if (!l->online || !candidate || candidate->id != peer || !peer)
        return false;
    l->peer = *candidate;
    l->flow.host = host;
    return true;
}

bool wing_overlay(void) {
    return false;
}

static bool panel_quiet;
static enum StoryCue panel_cue;

enum StoryCue story_cue(void) {
    return panel_cue;
}
static enum StoryIssue panel_issue;

enum StoryIssue story_issue(void) {
    return panel_issue;
}
static enum StoryLobby panel_lobby;

enum StoryLobby story_lobby(void) {
    return panel_lobby;
}

static unsigned panel_mark = MARK_VISIBLE;

bool story_quiet(void) {
    return panel_quiet;
}

bool story_can_recap(const Campaign *c) {
    return c->world && c->mission == 9001 && panel_lobby != LOBBY_DESIGN
           && panel_lobby != LOBBY_STORE;
}

static int panel_angle = -90;
static bool panel_rear;

unsigned camera_marker(ContactMark *out) {
    if (out)
        *out = (ContactMark){.u = .39f, .v = .46f, .angle = panel_angle, .rear = panel_rear};
    return panel_mark;
}

static bool panel_reader;

bool story_reading(void) {
    return panel_reader;
}

bool story_paused(void) {
    return panel_reader;
}

static unsigned panel_exit;

unsigned story_exit_state(const Campaign *c) {
    (void)c;
    return panel_exit;
}

static bool panel_skip;
static bool panel_split;

bool story_checkpoint_split(const Campaign *c) {
    (void)c;
    return panel_split;
}

static uint16_t panel_checkpoint = 790;

StoryDecision story_retry_request(const Campaign *c) {
    return c && c->world && !panel_split && panel_checkpoint
               ? (StoryDecision){.room = c->room,
                                 .local = c->epoch,
                                 .peer = c->peer_epoch,
                                 .mission = c->mission,
                                 .marker = panel_checkpoint,
                                 .cell = 1234,
                                 .kind = ASK_RETRY}
               : (StoryDecision){0};
}

static uint64_t panel_clip = 1;

uint64_t story_skip_ticket(void) {
    return panel_skip ? panel_clip : 0;
}

static uint64_t panel_wait;

uint64_t story_wait_ticket(void) {
    return panel_wait;
}

static unsigned panel_activity = DUO_FLIGHT;

bool story_skippable(void) {
    return panel_skip;
}

unsigned story_partner_activity(void) {
    return panel_activity;
}

unsigned story_partner_kits(void) {
    return 3;
}

static StoryOffer panel_offer;
static StoryDecision panel_decision;

StoryDecision story_decision(const Campaign *c) {
    (void)c;
    return panel_decision;
}

bool story_offer(StoryOffer *out) {
    *out = panel_offer;
    return out->stage != 0 || out->suggestion[0] != 0;
}

enum StoryActivity story_activity(int32_t id) {
    return id > 0 && id < 9000 ? STORY_CAMPAIGN : STORY_NONE;
}
