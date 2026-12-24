/* Two pilots, one campaign. The renderer never owns an action. A choice
   must still refer to the pilot and connection shown on the last frame. */
#include "ui/menu.h"
#include "pilot/pilot.h"
#include "pilot/camera/spectator.h"
#include "assembly/assembly.h"
#include "campaign/campaign.h"
#include "campaign/progress/departure_state.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static void format(char *dst, size_t n, const char *pattern, ...) {
    va_list args;
    va_start(args, pattern);
    int len = vsnprintf(dst, n, pattern, args);
    va_end(args);
    if (len < 0) {
        *dst = 0;
        return;
    }
    if ((size_t)len >= n && n > 2) {
        size_t k = n - 2;
        while (k && ((uint8_t)dst[k] & 0xc0) == 0x80)
            --k;
        dst[k] = 0;
    }
}

#define FILL(dst, ...) format((dst), sizeof(dst), __VA_ARGS__)

static bool connected(const WingLink *link, const Campaign *campaign) {
    return campaign->linked && campaign->room && campaign->room == link->flow.room
           && tc_alive(&link->flow, campaign->now);
}

static unsigned home(const WingLink *link, const Campaign *campaign) {
    return link->peer.id || story_exit_state(campaign) != EXIT_NONE ? WING_ACTIVE : WING_HOME;
}

static bool confirming_exit(unsigned page) {
    return page == WING_CONFIRM_RETURN || page == WING_CONFIRM_LEAVE;
}

void menu_page(CoMenu *menu, unsigned p) {
    menu->page = p;
    menu->cursor = menu->offset = 0;
    menu->invitee = 0;
    menu->directory_ready = false;
    menu->friends = (FriendBrowser){0};
    menu->point = (PointID){0};
    memset(menu->choice, 0, sizeof menu->choice);
}

bool menu_friends(const CoMenu *menu) {
    return menu->page == WING_HOST || menu->page == WING_JOIN || menu->page == WING_INVITE;
}

/* The title prompt is a state, not a boot splash. No timeout while
   waiting for Continue. On a return from gameplay suppress the prompt
   during teardown and short loads. This never captures game input. */
static bool front_end(const Campaign *campaign) {
    return campaign->state && !campaign->world && campaign->mission <= 0 && !campaign->mission_view
           && campaign->state->gate <= GATE_INACTIVE && !campaign->state->positioned
           && (campaign->epoch <= 1
               || (campaign->state->mission <= 0 && campaign->state->selection <= 0))
           && story_lobby() == LOBBY_UNKNOWN;
}

/* A solo activity owns the whole combat HUD. Remember just the
   presence change for the next garage, not a queue of stale notices. */
static void clear_recap(CoMenu *menu) {
    menu->recap_pending = false;
    menu->recap_until = 0;
}

static void presence(CoMenu *menu, const WingLink *link, const Campaign *campaign, bool live) {
    if ((link->peer.id && menu->peer != link->peer.id)
        || (live && menu->room && menu->room != campaign->room)) {
        menu->peer_solo = 0;
        menu->solo_pair = false;
        clear_recap(menu);
    }
    if (live || !link->peer.id || !link->flow.accepted || link->peer.id != menu->peer)
        menu->quiet_reconnect = false;
    if (story_personal(campaign->mission)) {
        if (!menu->solo && menu->page)
            menu_page(menu, 0); /* crossing in, not deliberate F2 */
        menu->solo = campaign->mission;
        menu->solo_pair |= live || menu->was_linked || link->flow.accepted;
        clear_recap(menu);
        return;
    }
    if (!campaign->world || campaign->mission <= 0)
        return; /* keep the fact across the load */
    if (campaign->mission != AC6_GARAGE_MISSION) {
        menu->solo = menu->peer_solo = 0;
        menu->solo_pair = menu->quiet_reconnect = false;
        clear_recap(menu);
        return;
    }
    bool away = live && story_personal(campaign->peer_mission);
    bool entered = away && menu->peer_solo != campaign->peer_mission;
    bool returned = live && menu->peer_solo && campaign->peer_mission == AC6_GARAGE_MISSION;
    bool departed = !live && menu->peer_solo && link->flow.accepted;
    if (away)
        menu->peer_solo = campaign->peer_mission;
    else if (returned || !live)
        menu->peer_solo = 0;
    if ((menu->solo && menu->solo_pair) || entered || returned || departed) {
        /* Map 9001 appears before the garage can be used. Start the short
           notice on its first eligible draw, never while still loading. */
        menu->recap_pending = true;
        menu->recap_until = 0;
        menu->quiet_reconnect = !live && link->flow.accepted;
    }
    if (entered
        && (menu->page == WING_MISSION || menu->page == WING_POINTS
            || menu->page == WING_CONFIRM_POINT))
        menu_page(menu, WING_ACTIVE);
    menu->solo = 0;
    menu->solo_pair = false;
}

void menu_sessions(CoMenu *menu, WingLink *link, const Campaign *campaign) {
    if (!front_end(campaign))
        menu->between_worlds = 0;
    else if (!menu->between_worlds || campaign->now < menu->between_worlds)
        menu->between_worlds = campaign->now;
    if (link->flow.ended) {
        wing_leave(link);
        menu_page(menu, 0);
        cockpit_note(!campaign->world || campaign->mission == AC6_GARAGE_MISSION
                         ? "Wingman left the session."
                         : "Wingmate disconnected. Regroup in the garage.",
                     4200);
    }
    bool live = connected(link, campaign);
    presence(menu, link, campaign, live);
    if (confirming_exit(menu->page)
        && (menu->exit_epoch != campaign->epoch || menu->exit_room != campaign->room
            || menu->exit_state != story_exit_state(campaign)))
        menu_page(menu, home(link, campaign));
    if (!live || !campaign->world || menu->room != campaign->room
        || menu->tag_epoch != campaign->epoch) {
        menu->edge_since = 0;
        menu->tag_epoch = campaign->epoch;
    }
    if (live && (!menu->was_linked || campaign->room != menu->room)) {
        if (menu->room != campaign->room || menu->page == WING_ACTIVE)
            menu_page(menu, 0);
        if (!campaign->world && !link->library.enabled)
            cockpit_note("Wingmate connected. Checking both games...", 950);
        menu->room = campaign->room;
    }
    if (menu->peer && link->peer.id != menu->peer)
        menu_page(menu, 0);
    if (!link->peer.id)
        menu->room = 0;
    menu->was_linked = live;
    menu->peer = link->peer.id;
}

#include "ui/panel_input.inc"
#include "ui/panel_rows.inc"

/* One read-only set of presentation decisions per draw. In particular, a paired
   pilot may have lost contact, and a connected pilot need not be in flight.
   Do not infer any of those three states from the text of a menu row. */
typedef struct {
    const Campaign *campaign;
    const WingLink *link;
    const char *story, *notice;
    bool gamepad, live, paired, flight;
    bool personal, garage, away, on_mission;
    unsigned exiting, loss;
} PanelView;

static void bind_panel_actions(CoMenu *menu, WingPanel *panel, const PanelView *view) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    /* Merely highlighting a row isn't a possible team request while the
       partner is flying solo. Don't let it replace their F2 status. */
    if (view->live && !view->personal && !view->away)
        (void)story_offer(&panel->offer);
    if (view->garage
        && (menu->page || panel->offer.stage > CARD_LIST || link->flow.incompatible
            || link->flow.conflict || story_wait_ticket()))
        clear_recap(menu);
    /* A movie wait has its own single-screen action. Don't advertise
       a team cancellation before the F2 panel can actually offer it. */
    if (panel->offer.cancelable) {
        StoryDecision q = story_decision(campaign);
        panel->offer.cancelable =
            story_accepts(&q, CAMPAIGN_DECLINE) && q.mission == panel->offer.mission
            && q.kind == (panel->offer.stage == CARD_PROPOSED ? ASK_SORTIE : ASK_PREP);
    }
    if (menu->page) {
        panel->local_epoch = campaign->epoch;
        panel->peer_epoch = campaign->peer_epoch;
    }
    if (view->live && menu->page == WING_MISSION)
        panel->skip_ticket = story_skip_ticket();
    if (menu->loss_side != view->loss || menu->loss_room != campaign->room
        || menu->loss_epoch != campaign->epoch) {
        menu->loss_room = campaign->room;
        menu->loss_epoch = campaign->epoch;
        menu->loss_side = view->loss;
        menu->loss_since = campaign->now;
    }
    if (view->live && !view->personal && menu->page == WING_ACTIVE)
        panel->wait_ticket = story_wait_ticket();
    if (view->live && !view->personal && menu->page == WING_ACTIVE && !panel->wait_ticket)
        panel->decision = story_decision(campaign);
    if (!story_same_decision(&menu->shown, &panel->decision)) {
        menu->cursor = 0;
        menu->shown = panel->decision;
    }
    if (panel->wait_ticket != menu->wait_ticket) {
        menu->cursor = 0;
        menu->wait_ticket = panel->wait_ticket;
    }
}

static const char *panel_status(const PanelView *view, const char *status) {
    const WingLink *link = view->link;
    const char *msg = view->story && *view->story ? view->story : status ? status : "";
    if (view->loss && (!view->story || !*view->story))
        msg = view->loss == 2 ? "Wingmate down. Reach the next checkpoint to regroup."
                              : "AC offline. Return at the next shared checkpoint.";
    if (!view->live && view->paired)
        msg = pending(link, view->gamepad);
    if (view->exiting == EXIT_GAP)
        msg = view->gamepad ? "Contact lost. Hold R3 to return to the garage."
                            : "Contact lost. F2 to return to the garage.";
    else if (view->exiting && (!view->story || !*view->story))
        msg = "Returning to the garage...";

    return msg;
}

#include "ui/compact_hud.inc"
#include "ui/session_pages.inc"

static void select_enabled_row(CoMenu *menu, WingPanel *panel) {
    if (menu->cursor >= panel->rows)
        menu->cursor = 0;
    if (panel->disabled & (1u << menu->cursor))
        for (unsigned i = 0; i < panel->rows; i++)
            if (!(panel->disabled & (1u << i))) {
                menu->cursor = i;
                break;
            }
    panel->selected = menu->cursor;
}

void menu_draw(CoMenu *menu, const WingLink *link, const Campaign *campaign, const char *story,
               const char *status, const char *notice, bool gamepad, WingPanel *panel) {
    session_redirect(menu, link);
    bool live = connected(link, campaign), paired = link->peer.id != 0;
    bool flight = live && campaign->world && campaign->guest && campaign->synced && player_linked();
    *panel = (WingPanel){.compact = !menu->page,
                         .page = menu->page,
                         .connected = live,
                         .pad = gamepad,
                         .down = live && campaign->peer_down};
    panel->host = campaign->host;
    bool personal = story_personal(campaign->mission);
    /* Do this before pending links, notices, lost contacts and F2
       reminders. Activity belongs to the local save, not to a room. */
    if (panel->compact && personal) {
        panel->hidden = true;
        return;
    }
    const bool garage = campaign->world && campaign->mission == AC6_GARAGE_MISSION;
    const bool away = garage && live && story_personal(campaign->peer_mission);
    unsigned exiting = story_exit_state(campaign);
    bool on_mission = campaign->world && story_activity(campaign->mission) == STORY_CAMPAIGN;
    /* The KO is an edge, not a permanent combat panel. Track it even
       with F2 open. A missing nameplate, stale telemetry or a camera
       switch must not keep rediscovering a downed pilot. */
    unsigned loss = live && on_mission && campaign->down != campaign->peer_down
                        ? (campaign->down ? 1u : 2u)
                        : 0u;

    const PanelView view = {
        .campaign = campaign,
        .link = link,
        .story = story,
        .notice = notice,
        .gamepad = gamepad,
        .live = live,
        .paired = paired,
        .flight = flight,
        .personal = personal,
        .garage = garage,
        .away = away,
        .on_mission = on_mission,
        .exiting = exiting,
        .loss = loss,
    };
    bind_panel_actions(menu, panel, &view);
    /* The cursor names the previous frame's choice, not whatever now
       happens to occupy the same row after a directory refresh. */
    MenuChoice before = menu->cursor < CO_ROWS ? menu->choice[menu->cursor] : (MenuChoice){0};
    memset(menu->choice, 0, sizeof menu->choice);

    const char *msg = panel_status(&view, status);
    if (live)
        callsign(campaign, link, panel);

    if (panel->compact) {
        draw_compact(menu, panel, &view, msg);
        return;
    }
    draw_session_page(menu, panel, &view, before, msg);
    if (notice && *notice && !confirming_exit(menu->page) && menu->page != WING_CONFIRM_POINT
        && menu->page != WING_POINTS)
        FILL(panel->hint, "%s", notice);

    select_enabled_row(menu, panel);
}
