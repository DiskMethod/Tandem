/* A mission cue is current only for this sample, not a queued notification. */
static const char *direction(enum StoryCue cue) {
    switch (cue) {
        case CUE_BOARD_LIFT:
            return "Move to the center of the lift.";
        case CUE_WAIT_LIFT:
            return "Waiting for wingman to board the lift.";
        case CUE_BOARD_PAD:
            return "Join your wingman on the launch pad.";
        case CUE_WAIT_PAD:
            return "Waiting for wingman on the launch pad.";
        case CUE_WAIT_TRANSFER:
            return "Waiting for both games to start the transfer.";
        case CUE_STALLED_TRANSFER:
            return "Transfer stalled. Restart the mission together.";
        case CUE_AREA:
            return "Join your wingman at the objective.";
        case CUE_WAIT_AREA:
            return "Waiting for wingman at the objective.";
        case CUE_ENTRANCE:
            return "Move through the entrance with your wingman.";
        case CUE_WAIT_ENTRANCE:
            return "Hold position until your wingman enters.";
        case CUE_SUPPLY:
            return "Use the same resupply point as your wingman.";
        case CUE_WAIT_SUPPLY:
            return "Waiting for wingman to confirm resupply.";
        case CUE_DIFFER_CYCLE:
            return "Campaign cycles differ. Check Load Earlier Save in CO-OP.";
        case CUE_DIFFER_LIST:
            return "Select a mission available to both pilots.";
        case CUE_UNSETTLED_RESULT:
            return "Result unconfirmed. Check both mission lists.";
        case CUE_SPLIT_RESTART:
            return "Checkpoints differ. Restart the mission together.";
        case CUE_PAUSE_BACK:
            return "Waiting for wingman to finish in the menu.";
        default:
            return NULL;
    }
}

/* A selection can outlive the backup service. Keep the reason on screen
   together with the action, and never offer a skip for a known conflict. */
static const char *backup_notice(unsigned status, unsigned stage, bool review) {
    if (point_blocks_sortie(status))
        return "Check Load Earlier Save in CO-OP before deploying.";
    if (stage == CARD_SKIP_SENT)
        return "Waiting for wingman to agree to continue without a backup. Back cancels.";
    switch (status) {
        case P_LOCAL_QUIET:
            return review ? "Your backup service is offline. Select again to skip backup. Back "
                            "cancels."
                          : "Your backup service is not responding. Back cancels.";
        case P_PEER_QUIET:
            return review
                       ? "No backup reply from wingman. Select again to skip backup. Back cancels."
                       : "No backup reply from your wingman. Back cancels.";
        case P_UNAVAILABLE:
            return review ? "Backups unavailable. Select again to skip backup. Back cancels."
                          : "Backups unavailable. Back cancels mission selection.";
        default:
            if (review)
                return "No shared backup yet. Select again to continue without one. Back cancels.";
            if (stage == CARD_NO_BACKUP)
                return "No shared backup yet. Highlight your selected mission, or use Back to "
                       "cancel.";
            return "Saving shared progress... Back cancels mission selection.";
    }
}

/* The room outlives mission loads and solo activities. Announce its first
   shared garage, not a transport handshake or a later return from combat.
   Give the stock toast time to clear, but don't queue a stale greeting. */
static bool garage_arrival(SquadUi *ui, const Campaign *campaign, uint64_t now, bool calm) {
    if (!campaign->crew_present || campaign->mission <= 0 || campaign->peer_mission <= 0)
        return false;
    if (campaign->mission != AC6_GARAGE_MISSION || campaign->peer_mission != AC6_GARAGE_MISSION) {
        ui->arrival_room = campaign->room;
        ui->arrival_until = 0;
        return false;
    }
    if (!calm)
        return false; /* The garage map can appear well before its menu does. */
    if (ui->arrival_room != campaign->room) {
        ui->arrival_room = campaign->room;
        ui->arrival_until = now + 12000;
    }
    return now < ui->arrival_until
           || (ui->advice == ADVICE_CONNECTED && ui->accepted && now < ui->until);
}

static void guidance(SquadUi *ui, const WingLink *link, const Campaign *campaign, uint64_t now,
                     const char *story, const char *note) {
    /* A paired campaign can return through a title animation with no
       command list mounted. Don't carry garage/link advice onto the logo.
       The library owns its own actionable pairing and error messages. */
    if (link->library.enabled && !campaign->world && campaign->mission <= 0
        && !campaign->mission_view && !story_wait_ticket()
        && story_exit_state(campaign) != EXIT_GAP) {
        present(ui, campaign, now, NULL, 0, false, 0);
        return;
    }
    bool paired = live(link, campaign), joining = link->peer.id && !paired;
    bool auto_garage = campaign->library && campaign->mission == AC6_GARAGE_MISSION;
    bool solo = story_personal(campaign->mission), reminder = false, quiet = story_quiet();
    bool calm = campaign->mission == AC6_GARAGE_MISSION && story_can_recap(campaign);
    bool at_root = garage_root(ui, campaign, now);
    bool arrival = paired && link->peer.id && garage_arrival(ui, campaign, now, calm || at_root);
    enum StoryCue cue = story_cue();
    const char *line = NULL;
    char message[232];
    StoryOffer card = {0};
    StoryDecision question_now = paired ? story_decision(campaign) : (StoryDecision){0};
    PilotAdvice info = paired && !solo ? pilot_advice(campaign) : (PilotAdvice){0};
    if (info.id == ADVICE_POINT + P_INVITE && ui->save_reviewed)
        info = (PilotAdvice){0}; /* Not now means no more reminders for this request. */
    unsigned id = 0;
    bool retry = question_now.kind == ASK_RESTART || question_now.kind == ASK_RETRY;
    if (paired && !solo)
        story_offer(&card);
    if (story_exit_state(campaign) == EXIT_GAP) {
        line = "Connection lost. Wait or return to the garage from CO-OP.";
        reminder = true;
        id = ADVICE_OFFLINE;
    } else if (paired && !solo && !quiet && card.stage == CARD_PROPOSED && card.save) {
        unsigned recovery = campaign->points ? campaign->points->code : P_WAIT;
        bool review = card.save == CARD_NO_BACKUP && card.prompt && !point_blocks_sortie(recovery);
        line = backup_notice(recovery, card.save, review);
        id = review ? ADVICE_REVIEW : 0;
        reminder = true;
    } else if (info.id && info.id != ADVICE_POINT + P_SAFE
               && !(retry && (info.id == ISSUE_MOTION || info.id == ISSUE_REGROUP))
               && (!quiet || calm
                   || (at_root
                       && (info.id == ADVICE_POINT + P_EXIT || info.id == ADVICE_POINT + P_INVITE))
                   || (info.id <= ISSUE_CHAIN_GAP && campaign->mission == AC6_GARAGE_MISSION))) {
        line = info.line;
        id = info.id;
        reminder = true;
    } else if (!solo && (!quiet || calm || (at_root && arrival))) {
        if (!paired && !joining && link->service.session.review.request && !ui->owner) {
            line = "Join request received. Open CO-OP to respond.";
            reminder = true;
        } else if (!paired && !joining && menu_session_notice(link)) {
            line = menu_session_notice(link);
        } else if (joining) {
            reminder = true;
            if (link->flow.incompatible)
                line = "Co-op versions differ. Update both games.";
            else if (!link->online)
                line = "Steam connection interrupted.";
            else if (wing_same_role(link))
                line = wing_can_switch(link) ? "Same role selected. Switch roles in CO-OP."
                                             : "Same role selected. Waiting for wingman to switch.";
            else if (auto_garage
                     && (!link->flow.accepted || tc_alive(&link->flow, campaign->now))) {
                line = note; /* Matching in the background needs no player action. */
                reminder = false;
            } else if (link->flow.accepted)
                line = "Connection interrupted. Waiting for wingman.";
            else if (link->service.session.room.id) {
                snprintf(message, sizeof message, "Pairing with %s...", link->peer.name);
                line = message;
            } else {
                snprintf(message, sizeof message, "Waiting for %s to %s.", link->peer.name,
                         link->flow.host ? "join your campaign" : "host the campaign");
                line = message;
            }
        } else if (!quiet && paired && (line = direction(cue)) != NULL) {
            reminder = true;
        } else if (paired && (question_now.actions & ASK_YES) && retry) {
            line = question_now.kind == ASK_RETRY ? "Checkpoint retry requested. Confirm in CO-OP."
                                                  : "Mission restart requested. Confirm in CO-OP.";
            id = question_now.kind == ASK_RETRY ? ADVICE_RETRY : ADVICE_RESTART;
            reminder = true;
        } else if (paired && question_now.kind == ASK_ROUTE) {
            id = ADVICE_ROUTE;
            line = (question_now.actions & ASK_YES) ? "Confirm the route in CO-OP."
                                                    : "Waiting for wingman to confirm this route.";
            reminder = true;
        } else if (paired && question_now.kind == ASK_CHOICE) {
            id = ADVICE_CHOICE;
            line = (question_now.actions & ASK_YES)
                       ? "Choices differ. Review the host's choice in CO-OP."
                       : "Choices differ. Waiting for wingman to review.";
            reminder = true;
        } else if (paired && question_now.kind == ASK_MISSING) {
            line = "Waiting for both pilots to receive the decision.";
        } else if (paired && card.suggestion[0] && campaign->mission == AC6_GARAGE_MISSION) {
            line = card.suggestion;
            id = ADVICE_PICK;
        } else if (!quiet && paired && card.stage >= CARD_PROPOSED) {
            if (card.stage == CARD_PROPOSED) {
                if (card.ready && card.partner_ready)
                    line = "Mission confirmed. Preparing briefing.";
                else if (!card.ready && !card.in_list && !campaign->mission_view
                         && question_now.kind == ASK_SORTIE && !question_now.detail
                         && !(question_now.actions & (ASK_YES | ASK_SELECTED))) {
                    const char *where = card.replay ? "Replay Mission" : "Missions";
                    if (!campaign->host && *card.name)
                        snprintf(message, sizeof message, "Host chose: %s. Open %s in Sortie.",
                                 card.name, where);
                    else
                        snprintf(message, sizeof message, "Open %s in Sortie.", where);
                    line = message;
                    id = ADVICE_PICK;
                } else {
                    bool held = (question_now.actions & ASK_SELECTED) != 0;
                    if (card.ready || held)
                        snprintf(message, sizeof message,
                                 "%s: %s. Waiting for wingman. Back cancels.",
                                 card.route ? "Route selected" : "Selected", card.name);
                    else if (!campaign->host)
                        snprintf(message, sizeof message, "%s: %s. Select it to agree.",
                                 card.route ? "Host's route" : "Host chose", card.name);
                    else
                        snprintf(message, sizeof message, "Select mission: %s", card.name);
                    line = message;
                    id = ADVICE_PICK;
                }
            } else if (card.stage == CARD_LAUNCH)
                line = card.ready ? (card.partner_ready ? "Sortie confirmed."
                                                        : "Waiting for wingman to sortie.")
                                  : "Wingman ready. Select SORTIE to deploy.";
            else
                line = "Mission accepted. Select SORTIE when ready.";
        } else if (paired && campaign->world && !campaign->down && campaign->peer_down)
            line = "Wingman down. Regroup at the next checkpoint.";
        else if (paired && campaign->world && campaign->down && !campaign->peer_down)
            line = (ui->feedback.watching & 1) ? "AC disabled. Spectating wingman."
                                               : "AC disabled. Awaiting a shared checkpoint.";
        else if (paired && story_reading())
            line = "Waiting for both pilots to finish reading.";
        else if (paired && story_wait_ticket())
            line = story_partner_activity() == DUO_LOAD_VIEW
                       ? "Waiting for wingman to load."
                       : "Waiting for wingman to finish watching.";
        else if (arrival && (!note || !*note) && (!story || !*story || card.stage == CARD_LIST)) {
            snprintf(message, sizeof message, "Wingmate connected: %s", link->peer.name);
            line = *link->peer.name ? message : "Wingmate connected.";
            id = ADVICE_CONNECTED;
        } else if (info.id == ADVICE_POINT + P_SAFE) {
            line = info.line;
            id = info.id;
        } else if (note && *note)
            line = note;
        else if (paired && !campaign->world && campaign->mission <= 0 && !campaign->mission_view) {
            /* A transport connection is not permission to enter the
               first mission. Wait for both story handshakes to arm. */
            if (cue == CUE_PAIRED) {
                snprintf(message, sizeof message, "Paired with %s.", link->peer.name);
                line = message;
            } else
                line = campaign->peer_mission == AC6_GARAGE_MISSION ? "Wingman is in the garage."
                                                                    : "Checking both games.";
        } else if (paired && campaign->mission == AC6_GARAGE_MISSION
                   && story_personal(campaign->peer_mission)) {
            snprintf(message, sizeof message, "Wingman in %s.",
                     story_personal_name(campaign->peer_mission));
            line = message;
        } else if (!quiet && paired && !card.stage && story && *story)
            line = story;
    }
    present(ui, campaign, now, line, id, reminder, id == ADVICE_REVIEW ? card.prompt : 0);
}
