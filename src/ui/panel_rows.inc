/* Rows shown by the developer and fallback panel. */
static void row(CoMenu *menu, WingPanel *panel, const char *label, const char *detail, unsigned op,
                unsigned arg, uint64_t id) {
    if (panel->rows >= CO_ROWS)
        return;
    unsigned i = panel->rows++;
    FILL(panel->label[i], "%s", label);
    FILL(panel->detail[i], "%s", detail);
    menu->choice[i] = (MenuChoice){.op = op, .arg = arg, .identity = id};
    if (op == CHOICE_OFF)
        panel->disabled |= 1u << i;
}

#include "ui/points.h"

static void question_rows(CoMenu *menu, WingPanel *panel, const Campaign *campaign) {
    const StoryDecision *q = &panel->decision;
    const StoryOffer *o = &panel->offer;
    bool sortie = q->kind == ASK_LIST || q->kind == ASK_SORTIE || q->kind == ASK_PREP;
    bool printed = o->stage && o->mission == q->mission && o->replay == (q->mode == MODE_REPLAY);
    if (sortie && !printed)
        return; /* no vote on an undisplayed mission */
    bool yes = story_accepts(q, CAMPAIGN_CONFIRM);
    bool no = story_accepts(q, CAMPAIGN_DECLINE);
    const char *what = "";
    switch (q->kind) {
        case ASK_LIST:
            what = "Highlighted";
            break;
        case ASK_SORTIE:
            what = o->partner_ready ? "Partner ready" : "Mission";
            break;
        case ASK_PREP:
            what = "Cancel sortie";
            break;
        case ASK_ROUTE:
            what = "Story route";
            break;
        case ASK_CHOICE:
            what = "Different choices";
            break;
        case ASK_MISSING:
            what = "Missing prompt";
            break;
        case ASK_RETRY:
            what = "Retry checkpoint";
            break;
        case ASK_RESTART:
            what = "Full restart";
            break;
        case ASK_RETURN:
            what = "Return to garage";
            break;
        case ASK_SKIP:
            what = "Withdraw skip";
            break;
        default:
            break;
    }
    if (yes) {
        if (q->kind == ASK_SORTIE && q->option == CARD_NO_BACKUP) {
            row(menu, panel, "Continue without backup", "This mission only", CHOICE_GAME,
                CAMPAIGN_CONFIRM, campaign->room);
        } else if (q->kind == ASK_CHOICE) {
            char option[48];
            FILL(option, "Use host's option %u", (unsigned)q->option);
            row(menu, panel, option, "Change my vote", CHOICE_GAME, CAMPAIGN_CONFIRM,
                campaign->room);
        } else
            row(menu, panel, "Confirm", what, CHOICE_GAME, CAMPAIGN_CONFIRM, campaign->room);
    } else if (no) {
        /* Acknowledging a current request must never leave the cursor
           over Decline when the panel next opens. */
        const char *action = q->kind == ASK_PREP      ? "Return to AC6"
                             : q->kind == ASK_MISSING ? "Wait for AC6"
                                                      : "Keep waiting";
        const char *detail = q->kind == ASK_PREP         ? "Choose Sortie"
                             : q->actions & ASK_RECORDED ? "Vote recorded"
                             : q->actions & ASK_SELECTED ? "Selection held"
                             : q->kind == ASK_SORTIE     ? "Check selection"
                                                         : "";
        row(menu, panel, action, detail, CHOICE_OPEN, 0, 0);
    } else if (o->stage || o->suggestion[0]) {
        row(menu, panel, "Return to AC6",
            o->suggestion[0]                           ? "Check selection"
            : o->stage == CARD_LIST && !campaign->host ? "Select a mission"
            : o->stage >= CARD_ACCEPTED                ? "Choose Sortie"
                                                       : "Check selection",
            CHOICE_OPEN, 0, 0);
    }
    if (no) {
        const char *cancel = (q->kind == ASK_SORTIE || q->kind == ASK_LIST) ? "Cancel selection"
                             : q->kind == ASK_PREP                          ? "Cancel sortie"
                                                                            : "Decline";
        row(menu, panel, cancel,
            sortie ? "Both pilots"
            : yes  ? ""
                   : what,
            CHOICE_GAME, CAMPAIGN_DECLINE, campaign->room);
    }
}

static const char *activity(unsigned n) {
    switch (n) {
        case DUO_GARAGE:
        case DUO_GARAGE_GAP:
            return "Garage";
        case DUO_DESIGN:
            return "Assembly";
        case DUO_STORE:
            return "Shop";
        case DUO_SELECT:
            return "Missions";
        case DUO_BRIEFING:
            return "Briefing";
        case DUO_LOAD_VIEW:
            return "Loading";
        case DUO_FLIGHT:
            return "In mission";
        case DUO_BUFFERING:
            return "Waiting for motion";
        case DUO_WAKING:
            return "Checking motion";
        case DUO_FILM:
            return "Cutscene";
        case DUO_RESULTS:
            return "Results";
        default:
            return "Connected";
    }
}

static const char *pending(const WingLink *link, bool pad) {
    if (link->flow.incompatible)
        return "Different versions. Install the same Tandem build on both machines.";
    if (!link->online)
        return "Steam disconnected. Waiting for Steam to reconnect.";
    if (wing_same_role(link)) {
        if (!wing_can_switch(link))
            return "You chose the same role. Your friend can switch roles. Stay here.";
        if (link->flow.host)
            return pad ? "Same role. Hold R3 and choose Switch to join. Your friend stays host."
                       : "You chose the same role. F2 > Switch to join. Your friend stays host.";
        return pad ? "Same role. Hold R3 and choose Switch to host. Your friend stays here."
                   : "You chose the same role. F2 > Switch to host. Your friend stays here.";
    }
    if (link->flow.accepted)
        return "Restoring the connection. Stay here; both games can remain open.";
    if (link->service.session.room.id)
        return "Pairing. Wait for confirmation on both screens.";
    return link->flow.host ? "Waiting for your friend to choose Join campaign and select you."
                           : "Waiting for your friend to choose Host campaign and select you.";
}

static void telemetry(const Campaign *campaign, const WingLink *link, WingPanel *panel) {
    (void)recovery_gauge(campaign->now, &panel->ap, &panel->capacity, &panel->impact);
    if (campaign->peer_down)
        panel->ap = panel->impact = 0;
    panel->latency = (unsigned)(link->latency / 5) * 5;
    unsigned kits = story_partner_kits();
    if (kits)
        FILL(panel->compass, "REPAIR %u", kits - 1);
    if (!campaign->state || campaign->down)
        return;
    const int32_t *origin = campaign->state->xyz1000;
    double x = (double)campaign->peer_xyz[0] - origin[0],
           z = (double)campaign->peer_xyz[2] - origin[2];
    double y = (double)campaign->peer_xyz[1] - origin[1];
    double right = x * campaign->sight[1] - z * campaign->sight[0],
           front = x * campaign->sight[0] + z * campaign->sight[1];
    double range = hypot(x, z), length = hypot(range, y);
    if (length > 250000000.)
        return;
    int distance = (int)lround(length / 1000.);
    panel->range = (unsigned)distance;
    if (kits)
        FILL(panel->compass, "REPAIR %u   %d m", kits - 1, distance);
    else
        FILL(panel->compass, "%d m", distance);
    if (hypot(campaign->sight[0], campaign->sight[1]) <= 4.)
        return;
    panel->bearing = true;
    panel->angle = range < 5. ? 0 : (int)lround(atan2(right, front) * 57.295779513);
    panel->altitude = (int)lround(atan2(y, range) * 57.295779513);
}

static void callsign(const Campaign *campaign, const WingLink *link, WingPanel *panel) {
    if (!assembly_callsign(campaign, true, panel->callsign, sizeof panel->callsign)
        || !*panel->callsign)
        FILL(panel->callsign, "%s", link->peer.name);
}

/* Independent of toasts: a "Join your wingman" prompt is exactly when
   the pilot needs a live bearing. Personal activities never borrow a tag. */
bool menu_contact(const WingLink *link, const Campaign *campaign, WingPanel *panel) {
    if (!connected(link, campaign) || !campaign->world || !campaign->state || !campaign->guest
        || !campaign->synced || campaign->down || campaign->peer_down
        || story_activity(campaign->mission) != STORY_CAMPAIGN || story_quiet() || story_paused()
        || story_exit_state(campaign) != EXIT_NONE || !player_linked())
        return false;
    *panel = (WingPanel){.range = UINT32_MAX};
    callsign(campaign, link, panel);
    telemetry(campaign, link, panel);
    return panel->range != UINT32_MAX;
}
