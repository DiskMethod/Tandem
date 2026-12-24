/* Outside the open menu, display events and fresh contact, not a permanent dashboard. */
static void draw_contact(CoMenu *menu, WingPanel *panel, const PanelView *view) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    telemetry(campaign, link, panel);
    if (!view->notice && (!view->story || !*view->story) && !campaign->down && !story_paused()) {
        ContactMark mark;
        panel->mark = menu->tag == TAG_HIDDEN ? MARK_ABSENT : camera_marker(&mark);
        if (panel->mark == MARK_OFFSCREEN) {
            if (!menu->edge_since || menu->edge_since > campaign->now)
                menu->edge_since = campaign->now;
            panel->rear = mark.rear;
            panel->angle = (int)lround(mark.angle / 5.) * 5;
            panel->edge_angle = mark.angle;
            panel->small = menu->tag == TAG_AUTO && campaign->now - menu->edge_since >= 2000
                           && !panel->down && panel->capacity && panel->ap > panel->capacity / 4;
        } else
            menu->edge_since = 0;
        if (panel->mark)
            panel->hint[0] = 0;
        else if (!panel->down)
            panel->hidden = true; /* no fresh pose, or local preference */
        else
            FILL(panel->hint, "Wingmate down. Reach the next checkpoint to regroup.");
    }
}

/* A single recap on returning to the garage. Suppress it while another
   dialog has priority; a solo activity should not own the combat HUD. */
static bool draw_recap(CoMenu *menu, WingPanel *panel, const PanelView *view) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    if (view->garage && !view->notice && panel->offer.stage <= CARD_LIST && !story_wait_ticket()
        && !link->flow.incompatible && !link->flow.conflict) {
        if ((menu->recap_pending || menu->recap_until > campaign->now)
            && (view->live || !view->paired || link->flow.accepted) && story_can_recap(campaign)) {
            if (menu->recap_pending) {
                menu->recap_until = campaign->now + 3200;
                menu->recap_pending = false;
            }
            panel->offer = (StoryOffer){0};
            FILL(panel->head, "CO-OP");
            FILL(panel->summary, "%s",
                 view->live     ? panel->callsign
                 : view->paired ? link->peer.name
                                : "Session ended");
            FILL(panel->foot, "%s", view->gamepad ? "Hold R3" : "F2");
            if (view->away)
                FILL(panel->hint, "Wingmate: %s (solo)",
                     story_personal_name(campaign->peer_mission));
            else
                FILL(panel->hint, "%s",
                     !view->live                                    ? "Wingmate disconnected."
                     : campaign->peer_mission == AC6_GARAGE_MISSION ? "Wingmate in garage."
                                                                    : "Wingmate connected.");
            return true;
        }
        if (view->away || (menu->quiet_reconnect && !view->live && link->flow.accepted)) {
            panel->hidden = true;
            return true;
        }
    }

    return false;
}

static void draw_compact(CoMenu *menu, WingPanel *panel, const PanelView *view, const char *msg) {
    const Campaign *campaign = view->campaign;
    const WingLink *link = view->link;
    if (view->exiting) {
        FILL(panel->head, "%s", view->exiting == EXIT_GAP ? "CONNECTION LOST" : "MISSION EXIT");
        FILL(panel->summary, "%s",
             view->exiting == EXIT_GAP ? "Waiting for wingmate" : "Return to garage");
        FILL(panel->foot, "%s", view->gamepad ? "Hold R3" : "F2");
        FILL(panel->hint, "%s", view->notice ? view->notice : msg);
        panel->warning = view->exiting == EXIT_GAP || view->exiting == EXIT_STALLED;
        return;
    }

    if (draw_recap(menu, panel, view))
        return;
    /* Do not leave the earlier spectator toast over the native
       defeat sequence or cover the retry choices. F2 is still available. */
    if (view->live && (!view->notice || (campaign->down && campaign->peer_down)) && story_quiet()) {
        panel->hidden = true;
        return;
    }
    if (!view->paired && !view->notice && (!view->story || !*view->story)) {
        if (!campaign->linked && front_end(campaign) && !story_quiet()
            && (campaign->epoch <= 1
                || (menu->between_worlds && campaign->now >= menu->between_worlds
                    && campaign->now - menu->between_worlds >= 3500))) {
            FILL(panel->summary, "CO-OP");
            FILL(panel->hint, "F2 or hold R3");
            FILL(panel->foot, "%s", view->gamepad ? "Hold R3" : "F2");
        } else
            panel->hidden = true;
        return;
    }
    FILL(panel->head, "%s",
         panel->down      ? "AC OFFLINE"
         : campaign->down ? "YOUR AC DOWN"
         : campaign->host ? "WINGMATE"
                          : "LEADER");
    FILL(panel->summary, "%s",
         view->live     ? panel->callsign
         : view->paired ? link->peer.name
                        : "CO-OP");
    FILL(panel->foot, "%s", view->gamepad ? "Hold R3" : "F2");
    if (view->notice)
        FILL(panel->hint, "%s", view->notice);
    else if ((view->story && *view->story) || !view->flight || campaign->down
             || campaign->peer_down)
        FILL(panel->hint, "%s", msg);
    if (view->loss && !panel->offer.stage && !view->notice && (!view->story || !*view->story)
        && !story_paused() && !link->flow.conflict && !link->flow.incompatible) {
        panel->hidden =
            campaign->now < menu->loss_since || campaign->now - menu->loss_since >= 2600;
        panel->casualty = !panel->hidden;
        FILL(panel->head, "%s", view->loss == 2 ? "WINGMATE DOWN" : "AC OFFLINE");
        return;
    }

    if (view->flight && !panel->offer.stage)
        draw_contact(menu, panel, view);
    if (view->live && campaign->mission == AC6_GARAGE_MISSION && !view->notice
        && !panel->offer.stage && (!view->story || !*view->story))
        panel->hidden = true;
    panel->warning = (!view->paired && (view->notice || (view->story && *view->story)))
                     || (view->paired && (link->flow.conflict || link->flow.incompatible));
}
