/* Explicit F2 pages. Build action identities alongside labels; menu_input
   still needs to validate the operation against current session state. */
static const char *draw_connection_rows(CoMenu *menu, WingPanel *panel, const PanelView *view,
                                        const char *msg) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    if (view->personal) {
        FILL(panel->head, "%s: Solo", story_personal_name(campaign->mission));
        if (link->flow.accepted) {
            FILL(panel->summary, "%s: Disconnected", link->peer.name);
            msg = "Keep playing solo. Check the connection from the garage.";
        }
    }
    if (wing_can_switch(link)) {
        row(menu, panel, link->flow.host ? "Switch to join" : "Switch to host", "Keep this friend",
            CHOICE_SWITCH_ROLE, link->flow.host, link->peer.id);
        msg = "Both chose the same role. Switch here while your friend waits. No need to "
              "reconnect.";
    } else if (wing_same_role(link))
        row(menu, panel, "Keep waiting", "Friend can switch", CHOICE_OPEN, 0, 0);
    if (link->flow.accepted)
        row(menu, panel, "Leave session", "", CHOICE_OPEN, WING_CONFIRM_LEAVE, 0);
    else
        row(menu, panel, "Cancel connection", "", CHOICE_EXIT, 0, link->peer.id);
    row(menu, panel, "Mark an issue", "F9", CHOICE_GAME, CAMPAIGN_MARK, 0);

    return msg;
}

static const char *draw_mission_rows(CoMenu *menu, WingPanel *panel, const PanelView *view,
                                     const char *msg) {
    const Campaign *campaign = view->campaign;
    bool split = view->on_mission && story_checkpoint_split(campaign);
    if (view->on_mission && !split)
        panel->checkpoint = story_retry_request(campaign);
    bool valid = panel->checkpoint.kind == ASK_RETRY;
    row(menu, panel, "Retry checkpoint",
        split   ? "Different starts"
        : valid ? "Team vote"
                : "No shared checkpoint",
        valid ? CHOICE_GAME : CHOICE_OFF, CAMPAIGN_RETRY, campaign->room);
    if (split)
        msg = "Different starts. Use Restart mission together or return to garage. Don't "
              "retry from AC6's checkpoint menu.";
    row(menu, panel, "Restart mission", "Team vote", view->on_mission ? CHOICE_GAME : CHOICE_OFF,
        CAMPAIGN_RESTART, campaign->room);
    row(menu, panel, "Skip cutscene", "Team vote", panel->skip_ticket ? CHOICE_GAME : CHOICE_OFF,
        CAMPAIGN_SKIP, campaign->room);
    row(menu, panel, "Return to garage", "Both pilots", view->on_mission ? CHOICE_OPEN : CHOICE_OFF,
        WING_CONFIRM_RETURN, campaign->room);
    row(menu, panel, "Wingmate marker",
        menu->tag == TAG_AUTO   ? "Auto"
        : menu->tag == TAG_FULL ? "Full"
                                : "Hidden",
        CHOICE_MARKER, menu->tag, campaign->room);
    row(menu, panel, "Back", "", CHOICE_OPEN, WING_ACTIVE, 0);
    if (menu->cursor == 4)
        msg = menu->tag == TAG_AUTO ? "Auto shortens a healthy wingmate's tag off screen. "
                                      "Select to switch to Full."
              : menu->tag == TAG_FULL
                  ? "Always show the full tag. Select to hide tags on your screen only."
                  : "Tags hidden for this launch. Team notices still appear. Select to use "
                    "Auto.";

    return msg;
}

static const char *draw_team_rows(CoMenu *menu, WingPanel *panel, const PanelView *view,
                                  const char *msg) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    const StoryOffer *offer = &panel->offer;
    if (offer->suggestion[0] && !view->on_mission)
        msg = offer->suggestion;
    if (offer->stage)
        FILL(panel->summary, "%s", offer->name);
    else if (view->flight) {
        telemetry(campaign, link, panel);
        if (panel->capacity)
            FILL(panel->summary, "%s    AP: %u of %u    ACS: %u    %s", panel->callsign, panel->ap,
                 panel->capacity, panel->impact, panel->compass);
    }
    bool resting = !view->on_mission && !campaign->down && !story_skippable();
    question_rows(menu, panel, campaign);
    if (campaign->down)
        row(menu, panel, "Switch camera", "Wingmate or own AC",
            view->flight && !campaign->peer_down ? CHOICE_GAME : CHOICE_OFF, CAMPAIGN_SPECTATE,
            campaign->room);
    else if (view->on_mission && story_reading())
        row(menu, panel, "Reading", "Auto resume", CHOICE_OFF, 0, 0);
    else if (view->on_mission)
        row(menu, panel, story_paused() ? "Resume together" : "Pause together", "", CHOICE_GAME,
            CAMPAIGN_PAUSE, campaign->room);
    if (!resting)
        row(menu, panel, "Mission", story_skippable() ? "Skip cutscene" : "Retry or restart",
            CHOICE_OPEN, WING_MISSION, 0);
    if (!view->on_mission && campaign->points)
        row(menu, panel, "Load earlier save",
            campaign->mission == AC6_GARAGE_MISSION && campaign->points->code == P_TITLE
                ? "Waiting for both garages"
                : menu_point_status(campaign->points->code),
            CHOICE_OPEN, WING_POINTS, 0);
    row(menu, panel, "Mark an issue", "F9", CHOICE_GAME, CAMPAIGN_MARK, 0);
    row(menu, panel, "Leave session", "", CHOICE_OPEN, WING_CONFIRM_LEAVE, 0);

    return msg;
}

static void draw_active_page(CoMenu *menu, WingPanel *panel, const PanelView *view,
                             const char *msg) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    FILL(panel->head, "%s", menu->page == WING_MISSION ? "Mission" : "Co-op campaign");
    FILL(panel->summary, "%s: %s", view->live ? panel->callsign : link->peer.name,
         view->live
             ? (story_personal(campaign->peer_mission) ? story_personal_name(campaign->peer_mission)
                                                       : activity(story_partner_activity()))
         : link->flow.accepted           ? "Reconnecting"
         : link->service.session.room.id ? "Pairing"
                                         : "Waiting");
    if (!view->live) {

        msg = draw_connection_rows(menu, panel, view, msg);
    } else if (view->personal || view->away) {
        if (view->personal)
            FILL(panel->head, "%s: Solo", story_personal_name(campaign->mission));
        else
            FILL(panel->head, "Wingmate flying solo");
        row(menu, panel, "Return to AC6", "", CHOICE_OPEN, 0, 0);
        row(menu, panel, "Mark an issue", "F9", CHOICE_GAME, CAMPAIGN_MARK, 0);
        row(menu, panel, "Leave session", "", CHOICE_OPEN, WING_CONFIRM_LEAVE, 0);
        msg = "Still paired. Play independently, then return to the garage to choose a "
              "campaign mission together.";
    } else if (panel->wait_ticket) {
        /* Don't offer to cancel the sortie or roll back a save
           when the player's only concern is a video hold. */
        FILL(panel->summary, "Waiting for your wingmate");
        row(menu, panel, "Keep waiting", "Watch together", CHOICE_OPEN, 0, 0);
        row(menu, panel, "End my wait", "This screen", CHOICE_GAME, CAMPAIGN_END_WAIT,
            campaign->room);
        row(menu, panel, "Mark an issue", "F9", CHOICE_GAME, CAMPAIGN_MARK, 0);
        row(menu, panel, "Leave session", "", CHOICE_OPEN, WING_CONFIRM_LEAVE, 0);
        msg = "End my wait continues locally. It won't skip your partner's movie or cancel the "
              "sortie.";
    } else if (menu->page == WING_MISSION) {

        msg = draw_mission_rows(menu, panel, view, msg);
    } else {
        msg = draw_team_rows(menu, panel, view, msg);
    }
    FILL(panel->hint, "%s", msg);
}

static void draw_session_page(CoMenu *menu, WingPanel *panel, const PanelView *view,
                              MenuChoice before, const char *msg) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    FILL(panel->foot, "%s",
         view->gamepad ? "D-pad: move     A: select     B: back     Hold R3: close"
                       : "Arrows: move     Enter: select     Esc: back     F2: close");
    if (view->on_mission && confirming_exit(menu->page)) {
        bool leave = menu->page == WING_CONFIRM_LEAVE;
        FILL(panel->head, "%s", leave ? "End mission and leave?" : "Return to garage?");
        FILL(panel->summary, "%s",
             view->exiting == EXIT_GAP ? "Connection interrupted" : "End the current attempt");
        row(menu, panel, view->exiting == EXIT_GAP ? "Keep waiting" : "Go back", "", CHOICE_OPEN,
            WING_ACTIVE, 0);
        row(menu, panel, leave ? "End mission and leave" : "Return to garage", "", CHOICE_GAME,
            leave ? CAMPAIGN_DISBAND : CAMPAIGN_RETURN, campaign->room);
        FILL(panel->hint, "%s",
             view->exiting == EXIT_GAP
                 ? "Abandon this attempt. Regroup in the garage before starting "
                   "again. You will lose checkpoint progress."
             : leave ? "Both pilots return to the garage and unpair. You will lose checkpoint "
                       "progress. Both games stay open."
                     : "Both pilots return to the garage and stay paired. You will lose checkpoint "
                       "progress.");
    } else if (view->exiting) {
        FILL(panel->head, "%s",
             view->exiting == EXIT_GAP ? "Connection interrupted" : "Return to garage");
        FILL(panel->summary, "%s",
             view->exiting == EXIT_GAP ? "Waiting for wingmate" : "Ending this attempt");
        row(menu, panel, "Keep waiting", "", CHOICE_OPEN, 0, 0);
        if (view->exiting == EXIT_GAP)
            row(menu, panel, "Return to garage", "", CHOICE_OPEN, WING_CONFIRM_RETURN, 0);
        row(menu, panel, "Mark an issue", "F9", CHOICE_GAME, CAMPAIGN_MARK, 0);
        FILL(panel->hint, "%s",
             view->exiting == EXIT_GAP
                 ? "No time limit. If your partner restarted AC6, return to the "
                   "garage and start again together."
                 : msg);
    } else if (session_draw(menu, link, panel, before, view->gamepad)) {
        /* All admission decisions go through the worker. */
    } else if (menu->page == WING_HOME || menu->page == WING_DIRECT) {
        if (view->personal)
            FILL(panel->head, "%s: Solo", story_personal_name(campaign->mission));
        else
            FILL(panel->head, "Co-op campaign");
        FILL(panel->summary, "%s",
             link->online      ? "Choose your role"
             : link->available ? "Steam is offline"
                               : "Waiting for Steam");
        row(menu, panel, "Host campaign", "Select wingmate",
            link->online ? CHOICE_OPEN : CHOICE_OFF, WING_HOST, 0);
        row(menu, panel, "Join campaign", "Select host", link->online ? CHOICE_OPEN : CHOICE_OFF,
            WING_JOIN, 0);
        row(menu, panel, "Close", "", CHOICE_OPEN, 0, 0);
        FILL(panel->hint, "%s",
             link->online ? "One pilot hosts. The other joins. Select each other, then wait for a "
                            "connection before New Game or Continue."
                          : msg);
    } else if (menu_friends(menu)) {
        friend_draw(menu, panel, link, before, view->gamepad);
    } else if (menu->page == WING_POINTS || menu->page == WING_CONFIRM_POINT) {
        draw_points(menu, campaign, view->live, panel);
    } else if (menu->page == WING_CONFIRM_LEAVE) {
        FILL(panel->head, "Leave campaign?");
        FILL(panel->summary, "%s", link->peer.name);
        row(menu, panel, "Stay connected", "", CHOICE_OPEN, WING_ACTIVE, 0);
        row(menu, panel, "Leave session", "", CHOICE_EXIT, 0, link->peer.id);
        FILL(panel->hint,
             "Both games will stay open. Regroup together before continuing the campaign.");
    } else {

        draw_active_page(menu, panel, view, msg);
    }
}
