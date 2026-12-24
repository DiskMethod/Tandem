/* Compose local confirmation text without changing the underlying selection. */
static bool decision_changed(const WingPanel *before, const WingPanel *p) {
    return p->page != before->page || p->wait_ticket != before->wait_ticket
           || p->skip_ticket != before->skip_ticket || p->local_epoch != before->local_epoch
           || p->peer_epoch != before->peer_epoch || p->offer.ticket != before->offer.ticket
           || p->offer.mission != before->offer.mission || p->offer.stage != before->offer.stage
           || p->offer.replay != before->offer.replay
           || p->offer.cancelable != before->offer.cancelable
           || !story_same_decision(&p->decision, &before->decision)
           || !story_same_decision(&p->checkpoint, &before->checkpoint)
           || memcmp(before->points, p->points, sizeof p->points);
}

static const char *question(const WingPanel *p) {
    switch (p->decision.kind) {
        case ASK_RETRY:
            return "RETRY CHECKPOINT";
        case ASK_RESTART:
            return "RESTART MISSION";
        case ASK_RETURN:
            return "RETURN TO GARAGE";
        case ASK_ROUTE:
            return "CONFIRM ROUTE";
        case ASK_SORTIE:
            if (p->decision.option == CARD_NO_BACKUP)
                return "CONTINUE WITHOUT BACKUP";
            return "CONFIRM MISSION";
        case ASK_LIST:
            return "CONFIRM MISSION";
        default:
            return NULL;
    }
}

static void describe(const WingPanel *p, const CoMenu *menu, unsigned i, const WingLink *link,
                     const PointPanel *points, char label[128], char help[256]) {
    MenuChoice a = menu->choice[i];
    const char *detail = p->detail[i], *title = p->label[i], *hint = p->hint;
    if (a.op == CHOICE_PICK) {
        /* The player name is data, not a format string or an action. */
        const WingFriend *friend_info = wing_friend(link, a.arg);
        bool playing = friend_info && friend_info->id == a.identity && friend_info->playing;
        /* The filtered list already says PLAYING AC6 in its header. */
        snprintf(label, 128, "%s%s", *title ? title : "Pilot",
                 menu->friends.all && playing ? ": AC6" : "");
        snprintf(help, 256, "%s: %s", *title ? title : "Pilot", detail);
        return;
    }
    if (a.op == CHOICE_OPENING) {
        snprintf(label, 128, "%s%s", *title ? title : "Pilot",
                 !strcmp(detail, "Invited") ? ": INVITED" : "");
        snprintf(help, 256, "%s: %s", *title ? title : "Pilot", detail);
        return;
    }
    if (a.op == CHOICE_SESSION) {
        if (a.arg == TS_CREATE)
            hint = "Let Steam friends request a seat. You decide who joins.";
        if (a.arg == TS_CLOSE)
            hint = "Stop hosting and remove the campaign from your friends' lists.";
        if (a.arg == TS_INVITE)
            hint = "Use Steam to invite a friend who already has Tandem open.";
        if (a.arg == TS_ACCEPT)
            hint = "Allow this pilot to join.";
        if (a.arg == TS_DECLINE)
            hint = "Decline this request and keep hosting.";
        if (a.arg == TS_CANCEL)
            hint = "Withdraw this request and return to available campaigns.";
    }
    if (a.op == CHOICE_ALL_FRIENDS) {
        snprintf(label, 128, "SHOW ALL FRIENDS");
        snprintf(help, 256, "Find a Steam friend by name, even if their game activity is private.");
        return;
    }
    if (a.op == CHOICE_NAMES) {
        snprintf(label, 128, "%s", title);
        snprintf(help, 256, "%s", detail);
        return;
    }
    if (p->page == WING_HOME) {
        if (a.arg == WING_HOST)
            hint = "Select a Steam friend. Your wingman must choose JOIN CAMPAIGN and select you.";
        else if (a.arg == WING_JOIN)
            hint = "Select the friend hosting your campaign. Wait for both pilots to connect.";
        else if (a.arg == WING_DIRECTORY)
            hint = "See Steam friends hosting an open campaign.";
        else if (a.op == CHOICE_OFF)
            hint = link->online ? "Return to the garage." : "Connect to Steam to play together.";
    }
    if (a.op == CHOICE_OPEN) {
        if (!a.arg && (p->page == WING_HOME || p->page == WING_ACTIVE)) {
            title = "BACK";
            hint = "Close the co-op menu.";
            /* Keep a suggestion readable on demand after its short
               toast. BACK still only closes the panel, never votes. */
            if (p->page == WING_ACTIVE && p->offer.suggestion[0])
                hint = p->offer.suggestion;
        }
        if (a.arg == WING_ACTIVE)
            hint = p->page == WING_CONFIRM_LEAVE    ? "Stay connected to your wingman."
                   : p->page == WING_CONFIRM_RETURN ? "Keep the current attempt."
                                                    : "Return to the co-op menu.";
        if (a.arg == WING_CONFIRM_RETURN)
            hint = "End this attempt and return both pilots to the garage.";
        if (a.arg == WING_CONFIRM_LEAVE)
            hint = "Review the option to leave this co-op session.";
        if (a.arg == WING_POINTS && p->page == WING_ACTIVE)
            hint = "Review earlier saves. No changes until both pilots agree and quit.";
        if (a.arg == WING_MISSION)
            hint = "Review mission controls and ally marker settings.";
        if (a.arg == WING_HOME && (p->page == WING_HOST || p->page == WING_JOIN))
            hint = "Return to co-op campaign.";
    }
    if (a.op == CHOICE_GAME && a.arg == CAMPAIGN_CONFIRM && question(p))
        title = question(p);
    if (p->page == WING_POINTS && points && !point_empty(p->points[i]) && a.op != CHOICE_WITHDRAW) {
        /* The title has no help strip. Describe the capture, not its
           internal receipt. Voting still uses all sixteen ID bytes. */
        const PointID *id = &p->points[i];
        int slot = point_slot(&points->ui, *id);
        bool requested = point_equal(points->ui.other, *id);
        if (slot < 0) {
            snprintf(label, 128, "SAVE UNAVAILABLE");
            help[0] = 0;
            return;
        }
        const PointRow *r = &points->ui.rows[slot];
        const char *name = points->title[slot];
        point_label(label, r, name, requested);
        snprintf(help, 256, "%.15s%s%s%s", r->when, *name ? ": " : "", name,
                 requested ? ". Wingmate requested this save." : "");
        return;
    }
    if (p->page == WING_CONFIRM_POINT) {
        hint = p->warning ? "Both pilots lose later progress and purchases. Once both agree, quit "
                            "normally. Tandem will reopen AC6."
                          : p->hint;
        if (a.op == CHOICE_OPEN) {
            title = !p->warning                                            ? "GO BACK"
                    : points && point_equal(points->ui.other, menu->point) ? "NOT NOW"
                                                                           : "CANCEL";
            hint = "Keep the current save.";
        }
        if (a.op == CHOICE_REQUEST && points)
            title = point_equal(points->ui.other, p->points[i]) ? "ACCEPT" : "REQUEST LOAD";
    }
    if (a.op == CHOICE_WITHDRAW)
        title = "WITHDRAW";
    if (a.op == CHOICE_SWITCH_ROLE)
        hint = "Both pilots selected the same role. Switch without choosing your friend again.";
    if (a.op == CHOICE_EXIT && p->page == WING_ACTIVE)
        hint = "Cancel this connection attempt.";
    if (a.op == CHOICE_MARKER) {
        title = "ALLY TAG";
        hint =
            a.arg == TAG_AUTO
                ? "A healthy ally's marker shortens off screen. Select to show the full marker."
            : a.arg == TAG_FULL
                ? "Always show the full ally marker. Select to hide it on this screen."
                : "The ally marker is hidden on this screen. Select to restore automatic display.";
    }
    if (a.op == CHOICE_GAME && a.arg == CAMPAIGN_PAUSE)
        hint = story_paused() ? "Resume the mission for both pilots."
                              : "Pause the mission for both pilots.";
    if (a.op == CHOICE_GAME && a.arg == CAMPAIGN_RETRY)
        hint = "Request a shared restart from the last confirmed checkpoint.";
    if (a.op == CHOICE_GAME && a.arg == CAMPAIGN_RESTART)
        hint = "Request a restart from the beginning of this mission.";
    if (a.op == CHOICE_OFF && p->page == WING_MISSION)
        hint = detail;
    /* The legacy disconnection hint names its own shortcut. Describe
       the actual command here, without filtering player-supplied text. */
    if (p->page == WING_ACTIVE && !p->connected && a.op == CHOICE_OFF)
        hint = *detail ? detail : "Waiting for the other pilot.";
    if (a.op == CHOICE_OPEN && a.arg == WING_POINTS && p->page == WING_ACTIVE)
        snprintf(help, 256, "%s: %s", detail, hint);
    else if (p->page == WING_CONFIRM_LEAVE && link->peer.id && *link->peer.name)
        snprintf(help, 256, "%s: %s", link->peer.name, hint);
    else
        snprintf(help, 256, "%s", hint);
    if (a.op == CHOICE_MARKER && *detail)
        snprintf(label, 128, "%s: %s", title, detail);
    else
        snprintf(label, 128, "%s", title);
    uppercase(label);
}
