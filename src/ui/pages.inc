/* Build menu rows from the current room and campaign records. */
static void member_rows(AcPage *page, const TsService *service, const char *title) {
    const TsRoom *room = &service->session.room;
    ac_add(page, 0, title, "Campaign members");
    for (unsigned i = 0; i < room->count && i < TS_SEATS; i++) {
        const TsMember *p = room->members + i;
        char label[128];
        snprintf(label, sizeof label, "%s: %s", p->pilot.id == room->owner ? "HOST" : "PILOT",
                 p->pilot.id == service->owner ? "YOU" : p->pilot.name);
        ac_add(page, 0, label, p->pilot.name);
    }
}

static void compose(AcPage *page, const SquadUi *ui, const WingPanel *panel, const WingLink *link,
                    const PointPanel *points, PilotAdvice advice) {
    const CoMenu *menu = &ui->menu;
    bool back = false;
    if (menu_friends(menu)) {
        char title[64];
        snprintf(title, sizeof title, "%.63s", panel->summary);
        uppercase(title);
        ac_add(page, 0, title,
               menu->friends.all ? "Steam friends listed by name."
                                 : "Friends Steam shows playing AC6.");
    } else if (panel->page == WING_HOME && link->library.enabled) {
        ac_add(page, 0, panel->head, panel->hint);
        ac_add(page, 0, panel->summary, panel->hint);
    } else if (panel->page == WING_HOSTING) {
        ac_add(page, 0,
               link->library.enabled && *link->library.flight.mine.name
                   ? link->library.flight.mine.name
                   : "HOSTING CAMPAIGN",
               "Steam friends can request to join.");
        const TsService *service = &link->service;
        bool recent = menu_session_notice(link) != NULL;
        ac_add(page, 0,
               recent && service->notice == TS_SENT           ? "INVITATION SENT"
               : recent && service->notice == TS_INVITE_ERROR ? "INVITATION FAILED"
               : ts_listed(service, link->now)                ? "WAITING FOR PILOT..."
               : service->attempt                             ? "NOT LISTED"
                                                              : "OPENING CAMPAIGN...",
               panel->hint);
    } else if (panel->page == WING_DIRECTORY) {
        char title[64];
        snprintf(title, sizeof title, "%.63s", panel->summary);
        uppercase(title);
        ac_add(page, 0, title, panel->hint);
    } else if (panel->page == WING_REVIEW || panel->page == WING_WAITING
               || panel->page == WING_CONFIRM_INVITE) {
        char title[64];
        snprintf(title, sizeof title, "%.63s", panel->head);
        uppercase(title);
        ac_add(page, 0, title, panel->hint);
        if (!ac_add(page, 0, panel->summary, panel->hint))
            ac_add(page, 0, "Steam friend", panel->hint);
    } else if (panel->page == WING_POINTS || panel->page == WING_CONFIRM_POINT) {
        char heading[148];
        bool reviewing = panel->page == WING_CONFIRM_POINT;
        bool invited = reviewing && points && point_equal(points->ui.other, menu->point);
        bool ready = points && points->code == P_EXIT && (points->ui.flags & PV_EXIT);
        const char *line = "LOAD EARLIER SAVE";
        if (reviewing)
            line = !panel->warning ? "SAVE UNAVAILABLE"
                   : invited       ? "WINGMATE: LOAD SAVE?"
                                   : "LOAD THIS SAVE?";
        else if (points && (panel->warning || ready || (points->ui.flags & PV_CANCEL)))
            line = menu_point_status(points->code);
        snprintf(heading, sizeof heading, "%s", line);
        uppercase(heading);
        ac_add(page, 0, heading, panel->hint);
        if (ready) {
            ac_add(page, 0, "QUIT AC6 NORMALLY", panel->hint);
            ac_add(page, 0, "TANDEM WILL REOPEN AC6", panel->hint);
        } else if (reviewing && panel->warning && points) {
            int slot = point_slot(&points->ui, menu->point);
            if (slot >= 0) {
                const PointRow *p = &points->ui.rows[slot];
                if (*points->title[slot]) {
                    snprintf(heading, sizeof heading, "%.140s", points->title[slot]);
                    uppercase(heading);
                    ac_add(page, 0, heading, points->title[slot]);
                }
                snprintf(heading, sizeof heading, "%.15s", p->when);
                uppercase(heading);
                ac_add(page, 0, heading, panel->hint);
                ac_add(page, 0, "BOTH PILOTS LOSE LATER", panel->hint);
                ac_add(page, 0, "PROGRESS AND PURCHASES", panel->hint);
                ac_add(page, 0, "AC6 REOPENS ON EXIT", panel->hint);
            }
        }
    } else if (panel->page == WING_ACTIVE && link->peer.id && panel->connected) {
        char title[128];
        snprintf(title, sizeof title, "%s: %s",
                 ui->screen != AC_TITLE      ? "WINGMAN"
                 : story_cue() == CUE_PAIRED ? "PAIRED"
                                             : "LINKED",
                 *panel->callsign ? panel->callsign : link->peer.name);
        /* Reserve room for every actionable row and Back. The F9 marker
           is in the developer menu only, so it needn't displace the crew. */
        unsigned actions = 0;
        for (unsigned i = 0; i < panel->rows; i++)
            if (menu->choice[i].op != CHOICE_GAME || menu->choice[i].arg != CAMPAIGN_MARK)
                ++actions;
        bool show_status =
            advice.brief && advice.id != ADVICE_POINT + P_SAFE && advice.id != ISSUE_MOTION;
        if (link->service.session.room.count && (ui->screen == AC_TITLE || ui->screen == AC_GARAGE)
            && 2 + link->service.session.room.count + actions + show_status <= AC_ROWS)
            member_rows(page, &link->service,
                        ui->screen == AC_TITLE ? (story_cue() == CUE_PAIRED ? "PAIRED" : "LINKED")
                        : link->library.enabled && *link->library.flight.card.name
                            ? link->library.flight.card.name
                            : "CAMPAIGN MEMBERS");
        else
            ac_add(page, 0, title, "Co-op campaign.");
        if (show_status) {
            snprintf(title, sizeof title, "%s", advice.brief);
            uppercase(title);
            ac_add(page, 0, title, advice.line);
        }
    } else if (panel->page == WING_ACTIVE && link->peer.id && !panel->connected)
        ac_add(page, 0,
               link->flow.incompatible         ? "VERSION MISMATCH"
               : wing_same_role(link)          ? "ROLE CONFLICT"
               : link->flow.accepted           ? "RECONNECTING"
               : link->service.session.room.id ? "PAIRING..."
                                               : "WAITING FOR WINGMAN",
               link->peer.name);
    for (unsigned i = 0; i < panel->rows; i++) {
        MenuChoice choice = menu->choice[i];
        if (choice.op == CHOICE_GAME && choice.arg == CAMPAIGN_MARK)
            continue; /* F9 and developer menu */
        /* The pause menu itself already owns the pause. A second latch
           here could hold the other pilot after the first menu closes. */
        if (ui->screen == AC_PAUSE && choice.op == CHOICE_GAME && choice.arg == CAMPAIGN_PAUSE)
            continue;
        if (choice.op == CHOICE_OPEN && choice.arg == WING_HOME
            && (menu_friends(menu) || panel->page == WING_DIRECTORY))
            continue;
        if (choice.op == CHOICE_OPEN
            && ((!choice.arg && panel->page != WING_MISSION)
                || (choice.arg == WING_ACTIVE && panel->page != WING_ACTIVE)
                || (choice.arg == WING_POINTS && panel->page == WING_CONFIRM_POINT)
                || (choice.arg == WING_HOME && panel->page == WING_CONFIRM_INVITE)))
            back = true;
        if (panel->page == WING_MISSION && choice.op == CHOICE_OFF && choice.arg == CAMPAIGN_SKIP)
            continue;
        char title[128], hint[256];
        describe(panel, menu, i, link, points, title, hint);
        bool opens = (choice.op == CHOICE_OPEN && choice.arg && choice.arg != WING_ACTIVE
                      && panel->page != WING_CONFIRM_POINT)
                     || choice.op == CHOICE_REVIEW || choice.op == CHOICE_ALL_FRIENDS
                     || choice.op == CHOICE_NAMES
                     || (choice.op == CHOICE_SESSION && choice.arg == TS_CREATE);
        unsigned key = (panel->disabled & (1u << i)) ? 0 : i + 1;
        bool added =
            (opens && key) ? ac_group(page, key, title, hint) : ac_add(page, key, title, hint);
        if (!added && key && (choice.op == CHOICE_PICK || choice.op == CHOICE_OPENING))
            added = ac_add(page, key, "Steam friend", hint); /* empty after text sanitization */
        if (!added || !key)
            continue;
        if (((menu_friends(menu) || panel->page == WING_REVIEW || panel->page == WING_WAITING
              || panel->page == WING_DIRECTORY)
             && menu->cursor == i)
            || (choice.op == CHOICE_MARKER && menu->cursor == i)
            || (opens && choice.op == CHOICE_OPEN && choice.arg == ui->from_page)
            || (choice.op == CHOICE_REVIEW && ui->from_page == WING_CONFIRM_POINT
                && !point_empty(ui->from_point) && point_equal(panel->points[i], ui->from_point)))
            page->focus = page->count - 1; /* Display indices can differ from command keys. */
    }
    if ((menu_friends(menu) || panel->page == WING_DIRECTORY) && panel->pages) {
        if (panel->friend_page < panel->friend_pages)
            ac_add(page, KEY_NEXT, "NEXT PAGE", "Go to the next page.");
        if (panel->friend_page > 1)
            ac_add(page, KEY_PREV, "PREVIOUS PAGE", "Go to the previous page.");
    }
    if (!back || !page->count || !page->items[page->focus].key)
        ac_add(page, KEY_BACK, "BACK",
               menu_friends(menu) && !menu->friends.all ? "Choose a different role."
                                                        : "Return to the previous menu.");
    if (panel->page == WING_POINTS && ui->from_page == WING_CONFIRM_POINT
        && !point_empty(ui->from_point) && (!points || point_slot(&points->ui, ui->from_point) < 0))
        for (unsigned i = 0; i < page->count; i++) {
            unsigned k = page->items[i].key;
            if (k == KEY_BACK
                || (k && k <= CO_ROWS && menu->choice[k - 1].op == CHOICE_OPEN
                    && menu->choice[k - 1].arg == WING_ACTIVE))
                page->focus = i;
        }
    /* Cancel/leave cannot be the initial selection on a waiting page. */
    for (unsigned i = 0; i < page->count; i++)
        if (page->items[i].key == KEY_BACK && panel->page == WING_ACTIVE && !panel->connected
            && !wing_can_switch(link))
            page->focus = i;
}
