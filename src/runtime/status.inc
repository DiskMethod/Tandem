/* Gather local user-facing status and the recovery observation for the worker. */
static const char *status(void) {
    const Campaign *campaign = &flight.c;
    if (locked_out())
        return "Official game session active. Tandem is disconnected.";
    if (flight.registrations != 63 || !flight.field)
        return "Waiting for the game interfaces";
    if (!link.online)
        return link.available ? "Connect to Steam to play together" : "Waiting for Steam";
    if (!campaign->linked)
        return "Open the panel to host or join a friend";
    if (!campaign->world)
        return "Linked: select a mission together";
    if (campaign->down && campaign->peer_down)
        return "Choose the same restart in AC6 on both screens.";
    if (campaign->down)
        return camera_following() ? "Spectating wingmate. You return at the next checkpoint."
                                  : "AC offline. You return at the next shared checkpoint.";
    if (campaign->peer_down)
        return "Wingmate down: reach the next checkpoint";
    if (flight.eligible & 32u)
        return "Waiting for the cutscene";
    if (campaign->mission != campaign->peer_mission)
        return "Waiting for the same sortie";
    if (campaign->scene != campaign->peer_scene)
        return "Waiting for wingmate to enter this area";
    if (!campaign->synced)
        return "Waiting for wingmate telemetry";
    if (!(flight.eligible & 2u))
        return "Exchanging AC assemblies";
    if (!(flight.eligible & 4u))
        return "Checking campaign progress";
    if (!campaign->guest)
        return seat_status();
    if (!player_linked())
        return "Connecting AC controllers";
    if (!world_director_available())
        return "Enemy controller unavailable. Mark with F9.";
    return "Flying together";
}

static void check_remote(void) {
    Campaign *campaign = &flight.c;
    link.now = campaign->now;
    link.epoch = campaign->epoch;
    link.mission = campaign->mission;
    link.scene = campaign->scene;
    if (locked_out() && link.peer.id)
        wing_leave(&link);
}

/* Compact session diagnostics only: no names, Steam IDs, invitation
   strings, session locators or grant nonces in either report. */
static void session_diagnostics(void) {
    static unsigned phase, flags, openings, reason;
    const TsService *service = &link.service;
    const TsSession *session = &service->session;
    unsigned next = link.peer.id               ? (link.flow.accepted ? 5 : 4)
                    : session->review.request  ? 3
                    : session->joining.request ? 2
                    : session->room.id         ? 1
                                               : 0;
    unsigned bits = (unsigned)ts_listed(service, link.now)
                    | ((unsigned)!!session->joining.heard << 1)
                    | ((unsigned)!!session->invitation.room << 2)
                    | ((unsigned)service->overlay << 3) | ((unsigned)service->lobby << 4);
    if (phase != next || bits != flags) {
        report("session.state", next, session->room.count, bits);
        phase = next;
        flags = bits;
    }
    if (openings != link.hosting || reason != service->notice || service->intent.op) {
        report("session.action", service->intent.op, link.hosting, service->notice);
        openings = link.hosting;
        reason = service->notice;
    }
    static unsigned sent, received, receipt;
    if (sent != service->departed || received != service->received_close
        || receipt != service->receipts) {
        report("session.leave", service->departed, service->received_close, service->receipts);
        sent = service->departed;
        received = service->received_close;
        receipt = service->receipts;
    }
}

static void library_evidence(Campaign *campaign) {
    TlLibrary *library = &link.library;
    TlFlight *admission = &library->flight;
    bool capture = library->port && tl_pinned(library) && library->enabled && admission->verified
                   && admission->active && admission->entered && !admission->solo
                   && !admission->error && !library->title && !library->cancel && campaign->linked
                   && campaign->mission == AC6_GARAGE_MISSION;
    if (library->port && !capture)
        tl_observe_return(library->port, (PointID){0}, 0, NULL, 0);
    if (!library->enabled || !admission->mode || !admission->verified)
        return;
    tl_launch_vote(library, campaign->room, story_title_ready(campaign));
    if (!admission->issued && admission->job.ticket
        && library->activated == ac_result(admission->job.ticket, AC_SENT)) {
        admission->issued = true;
        admission->sent_at = campaign->now;
    }
    if (!admission->issued)
        return;
    /* Real engine evidence, not an accepted menu command. Returning
       from an abandoned confirmation must not move Continue. */
    bool garage =
        tl_garage_visible(library, campaign->mission == AC6_GARAGE_MISSION && !locked_out(),
                          story_lobby() != LOBBY_UNKNOWN);
    if (!admission->active && !library->title
        && ((campaign->world && campaign->mission > 0) || garage)) {
        tl_entered(admission, campaign->now);
        report("campaign.entered", admission->mode, admission->profile_status, campaign->mission);
    }
    if (!admission->active)
        return;
    if (library->title && !campaign->world && campaign->mission <= 0) {
        library->cancel = true;
        return;
    }
    /* A garage map can appear briefly during a handoff. Only AC6's
       actual garage commands establish a local destination. Keep the
       last observation through menus, loads and personal activities. */
    if (garage && library->place != TL_AT_GARAGE) {
        library->place = TL_AT_GARAGE;
        report("campaign.garage-visible", library->garage_menu, admission->entered,
               admission->solo);
    }
    if (garage && admission->entered && !admission->detached && !admission->error
        && !admission->mine.recover && !admission->theirs.recover && !library->cancel) {
        /* A lost link can leave a stale accepted room behind. Never
           recycle that room or renegotiate while a mission is running. */
        if (link.peer.id && link.flow.accepted && link.flow.last_seen
            && !ts_fresh(campaign->now, link.flow.last_seen, 16000))
            wing_leave(&link);
        if (tl_auto_pair(library, garage, link.peer.id != 0))
            report("campaign.garage", admission->as_lead, 0, 0);
    }
    if (campaign->linked && campaign->mission == AC6_GARAGE_MISSION
        && (!library->observed || campaign->now - library->observed >= 350)) {
        library->observed = campaign->now;
        PointBook book = {0};
        StoryCapture result = {0};
        if (capture && story_read_capture(campaign, &result)) {
            library->progress = result.book;
            library->mission = result.mission;
            tl_observe_return(library->port, admission->card.id, admission->card.slot, &result,
                              campaign->now);
        } else {
            if (capture)
                tl_observe_return(library->port, (PointID){0}, 0, NULL, 0);
            if (story_read_point(campaign, &book, NULL) & PR_BOOKS)
                library->progress = book;
        }
    }
    if (campaign->world && campaign->mission > 0 && campaign->mission != AC6_GARAGE_MISSION
        && story_activity(campaign->mission) == STORY_CAMPAIGN) {
        library->place = TL_IN_STORY;
        library->mission = (unsigned)campaign->mission;
    }
}
