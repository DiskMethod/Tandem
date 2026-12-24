#ifndef TANDEM_CAMPAIGN_PICKER_H
#define TANDEM_CAMPAIGN_PICKER_H

/* Shared model: discovery lists open sessions, never a guessed "host"
   based on AC6 presence. The name picker is reserved for an explicit
   Steam invitation without the overlay and the old developer controls. */

const char *menu_session_notice(const WingLink *link) {
    const TsService *service = &link->service;
    if (!service->enabled || link->peer.id || !ts_fresh(link->now, service->notice_at, 5500))
        return NULL;
    switch (service->notice) {
        case TS_DENIED:
            return "The host declined your request.";
        case TS_REVIEWING:
            return "This campaign is full or reviewing another pilot.";
        case TS_MOVED:
            return "That campaign is no longer available.";
        case TS_EXPIRED:
            return "No response. Open CO-OP to try again.";
        case TS_UNAVAILABLE:
            return "Couldn't open the campaign. Try again.";
        case TS_INVITED:
            return "Campaign invitation. Open CO-OP to review.";
        case TS_SENT:
            return "Steam invitation sent.";
        case TS_INVITE_ERROR:
            return "Steam couldn't send an invitation.";
        case TS_CLOSED:
            return "Campaign closed.";
        case TS_HIDDEN:
            return "Steam couldn't list this campaign. Try Invite Friend.";
        case TS_DISCONNECTED:
            return "Connect to Steam and reopen CO-OP.";
        case TS_VERSION:
            return "Campaign versions differ. Update both games.";
        default:
            return NULL;
    }
}

static void session_redirect(CoMenu *menu, const WingLink *link) {
    const TsService *v = &link->service;
    const TsSession *session = &v->session;
    if (!menu->page || !v->enabled)
        return;
    bool service = menu->page >= WING_DIRECTORY && menu->page <= WING_CONFIRM_INVITE;
    if (link->peer.id) {
        if (service)
            menu_page(menu, 0);
        return;
    }
    if (!service && menu->page != WING_HOME)
        return;
    unsigned page = menu->page;
    if (session->review.request)
        page = WING_REVIEW;
    else if (session->room.id) {
        if (page != WING_INVITE && page != WING_CONFIRM_INVITE)
            page = WING_HOSTING;
    } else if (session->joining.request)
        page = WING_WAITING;
    else if (page == WING_WAITING)
        page = WING_DIRECTORY;
    else if (page != WING_DIRECTORY)
        page = WING_HOME;
    if (!v->lobby || !link->online)
        page = WING_HOME;
    bool replaced = page == WING_REVIEW && menu->page == page
                    && (menu->choice[0].identity != session->review.pilot.id
                        || menu->choice[0].token != session->review.request);
    if (page != menu->page || replaced) {
        menu_page(menu, page);
        if (page == WING_REVIEW || page == WING_WAITING)
            menu->cursor = 1; /* Never default to approving a new visitor. */
    }
}

bool menu_session_back(CoMenu *menu, const WingLink *link) {
    if (!link->service.enabled)
        return false;
    switch (menu->page) {
        case WING_HOSTING:
        case WING_REVIEW:
        case WING_WAITING:
            menu_page(menu, 0);
            return true; /* Back never silently closes or accepts. */
        case WING_INVITE:
            menu_page(menu, WING_HOSTING);
            return true;
        case WING_CONFIRM_INVITE:
            menu_page(menu, WING_INVITE);
            return true;
        case WING_HOST:
        case WING_JOIN:
            menu_page(menu, WING_DIRECT);
            return true;
        default:
            return false;
    }
}

static unsigned directory_width(unsigned count) {
    return count > TC_FRIEND_PAGE ? TC_FRIEND_PAGE - 1 : TC_FRIEND_PAGE;
}

static void directory_page(CoMenu *menu, const WingLink *link, bool forward) {
    if (link->hosting <= TC_FRIEND_PAGE || link->hosting > link->count)
        return;
    unsigned width = directory_width(link->hosting);
    unsigned last = (link->hosting - 1) / width * width;
    unsigned pos = menu->offset;
    friend_reset_rows(menu);
    if (forward)
        menu->offset = pos >= last ? 0 : pos + width;
    else
        menu->offset = pos < width ? last : pos - width;
}

static void session_row(CoMenu *menu, WingPanel *panel, const char *name, const char *detail,
                        unsigned op, uint64_t peer, uint64_t token) {
    unsigned pos = panel->rows;
    row(menu, panel, name, detail, CHOICE_SESSION, op, peer);
    if (panel->rows > pos)
        menu->choice[pos].token = token;
}

static bool session_choice(CoMenu *menu, WingLink *link, MenuChoice a) {
    TsService *service = &link->service;
    if (!service->enabled)
        return false;
    if (a.op == CHOICE_OPEN && a.arg == WING_HOME && !menu->friends.all
        && menu_session_back(menu, link))
        return true;
    if (a.op == CHOICE_OPEN && a.arg == WING_DIRECTORY) {
        if (link->online && service->lobby && !link->peer.id && ts_post(service, TS_BROWSE, 0, 0))
            menu_page(menu, WING_DIRECTORY);
        return true;
    }
    if (a.op == CHOICE_PICK && menu->page == WING_INVITE) {
        const WingFriend *friend_info = wing_friend(link, a.arg);
        if (link->online && friend_info && friend_info->id == a.identity
            && ts_open(&service->session.room) && !service->session.review.request) {
            menu_page(menu, WING_CONFIRM_INVITE);
            menu->invitee = friend_info->id;
            menu->invite_index = a.arg;
        }
        return true;
    }
    if (a.op != CHOICE_SESSION && a.op != CHOICE_OPENING)
        return false;
    if (!link->online || !service->lobby || link->peer.id)
        return true;
    if (a.op == CHOICE_OPENING) {
        const WingFriend *f = wing_friend(link, a.arg);
        if (menu->page == WING_DIRECTORY && a.arg < link->hosting && f && f->id == a.identity
            && f->opening && f->opening == a.token && f->gameplay == TD_GAMEPLAY)
            ts_post(service, TS_REQUEST, f->id, f->opening);
        return true;
    }
    if (a.arg == TS_SEND_INVITE) {
        const WingFriend *f = wing_friend(link, menu->invite_index);
        if (menu->page != WING_CONFIRM_INVITE || !f || a.identity != f->id
            || menu->invitee != f->id)
            return true;
    }
    if (ts_post(service, a.arg, a.identity, a.token) && a.arg == TS_SEND_INVITE)
        menu_page(menu, WING_HOSTING);
    return true;
}

static void directory(CoMenu *menu, const WingLink *link, WingPanel *panel, MenuChoice old) {
    const TsService *service = &link->service;
    const char *note = menu_session_notice(link);
    unsigned n = link->hosting <= link->count && link->count <= TC_FRIEND_LIMIT ? link->hosting : 0;
    unsigned width = directory_width(n);
    if (menu->offset >= n || n <= width)
        menu->offset = 0;
    panel->friend_pages = (n + width - 1) / width;
    panel->friend_page = menu->offset / width + 1;
    panel->pages = panel->friend_pages > 1;
    FILL(panel->head, "Available campaigns");
    /* The title command list has no help strip and owns the notice
       surface. Don't silently drop the guest back into the same list. */
    if (note && service->notice == TS_DENIED)
        FILL(panel->summary, "Request declined");
    else if (note && service->notice == TS_REVIEWING)
        FILL(panel->summary, "Host busy");
    else if (note && service->notice == TS_EXPIRED)
        FILL(panel->summary, "No response from host");
    else if (note && service->notice == TS_MOVED)
        FILL(panel->summary, "Campaign no longer available");
    else if (panel->pages)
        FILL(panel->summary, "Campaigns: %u of %u", panel->friend_page, panel->friend_pages);
    else if (n)
        FILL(panel->summary, "Open campaigns");
    else if (!link->last_list || link->scanning || service->refresh)
        FILL(panel->summary, "Checking campaigns...");
    else
        FILL(panel->summary, "No open campaigns");
    for (unsigned i = menu->offset; i < n && i < menu->offset + width; i++) {
        const WingFriend *friend_info = wing_friend(link, i);
        if (!friend_info || !friend_info->opening || !friend_info->id)
            continue;
        const TsInvitation *invite = &service->session.invitation;
        bool invited = friend_info->id == invite->host && friend_info->opening == invite->room;
        row(menu, panel, friend_info->name,
            friend_info->gameplay               ? td_gameplay_name(friend_info->gameplay)
            : invited                           ? "Invited"
            : friend_info->id == link->previous ? "Last wingman"
                                                : "Hosting",
            CHOICE_OPENING, i, friend_info->id);
        menu->choice[panel->rows - 1].token = friend_info->opening;
    }
    unsigned refresh = panel->rows;
    session_row(menu, panel, "Refresh", "", TS_BROWSE, 0, 0);
    row(menu, panel, "Back", "", CHOICE_OPEN, WING_HOME, 0);
    if (old.op == CHOICE_OPENING) {
        menu->cursor = refresh;
        for (unsigned i = 0; i < refresh; i++)
            if (menu->choice[i].identity == old.identity && menu->choice[i].token == old.token) {
                menu->cursor = i;
                break;
            }
    } else if (menu->directory_ready && old.op == CHOICE_SESSION && old.arg == TS_BROWSE)
        menu->cursor = refresh;
    else if (menu->directory_ready && old.op == CHOICE_OPEN && old.arg == WING_HOME)
        menu->cursor = refresh + 1;
    if (link->last_list && !service->refresh && service->intent.op != TS_BROWSE)
        menu->directory_ready = true;
    FILL(panel->hint, "%s",
         note ? note
         : n  ? "Choose a campaign to request a seat. The host must accept."
              : "Ask a friend to host. If Steam hides their activity, ask them to invite you.");
}

static bool session_draw(CoMenu *menu, const WingLink *link, WingPanel *panel, MenuChoice old,
                         bool pad) {
    const TsService *service = &link->service;
    if (!service->enabled)
        return false;
    const TsSession *session = &service->session;
    const TsRoom *room = &session->room;
    const char *note = menu_session_notice(link);
    switch (menu->page) {
        case WING_HOME: {
            bool ok = link->online && service->lobby;
            if (link->library.enabled) {
                const TlFlight *crew = &link->library.flight;
                bool garage = crew->active && crew->entered && crew->verified;
                FILL(panel->head, "%s", garage ? crew->card.name : "Campaigns");
                FILL(panel->summary, "%s", garage ? crew->card.wing : "No active campaign");
                if (garage && ok && crew->detached) {
                    row(menu, panel, "Reconnect", crew->card.wing, CHOICE_CREW, 1, crew->card.slot);
                    FILL(panel->hint, "Disconnected.");
                } else if (garage && ok) {
                    const char *state =
                        ts_fresh(link->now, crew->other_version, 2200) ? "Tandem versions differ."
                        : ts_fresh(link->now, crew->exposed, 2200) ? "Different campaigns selected."
                        : crew->error ? "Connection unavailable. Return to the title."
                                      : "Wingmate not connected.";
                    FILL(panel->hint, "%s", state);
                } else
                    FILL(panel->hint, "%s",
                         !link->online ? "Steam offline."
                                       : "Use Continue or Load Campaign at the title.");
                row(menu, panel, "Close", "", CHOICE_OPEN, 0, 0);
                return true;
            }
            FILL(panel->head, "Co-op campaign");
            FILL(panel->summary, "%s",
                 !link->online ? "Steam offline"
                 : !ok         ? "Return to the garage"
                               : "Choose your role");
            if (ok)
                session_row(menu, panel, "Host campaign", "", TS_CREATE, 0, 0);
            else
                row(menu, panel, "Host campaign", "", CHOICE_OFF, 0, 0);
            row(menu, panel, "Join campaign", session->invitation.room ? "Invited" : "",
                ok ? CHOICE_OPEN : CHOICE_OFF, WING_DIRECTORY, 0);
            if (!menu->native && ok)
                row(menu, panel, "Direct pairing", "Developer", CHOICE_OPEN, WING_DIRECT, 0);
            row(menu, panel, "Close", "", CHOICE_OPEN, 0, 0);
            FILL(panel->hint, "%s",
                 note            ? note
                 : !link->online ? "Sign in to Steam to play together."
                 : !ok           ? "Open a campaign from the title or garage."
                       : "Host a campaign for Steam friends or join a friend who is hosting.");
            return true;
        }
        case WING_DIRECTORY:
            directory(menu, link, panel, old);
            return true;
        case WING_HOSTING: {
            FILL(panel->head, "Campaign members");
            FILL(panel->summary, "%s",
                 note                            ? note
                 : ts_listed(service, link->now) ? "Waiting for pilot..."
                 : service->attempt              ? "Not listed"
                                                 : "Opening campaign...");
            if (service->overlay)
                session_row(menu, panel, "Invite friend", "Steam", TS_INVITE, 0, room->id);
            else if (service->invite)
                row(menu, panel, "Invite friend", "Steam", CHOICE_OPEN, WING_INVITE, 0);
            session_row(menu, panel, "Close session", "", TS_CLOSE, 0, room->id);
            row(menu, panel, "Back", "", CHOICE_OPEN, 0, 0);
            FILL(panel->hint, "Friends can request to join. Back keeps this campaign open.");
            return true;
        }
        case WING_REVIEW: {
            const TsApplication *a = &session->review;
            FILL(panel->head, "Join request");
            FILL(panel->summary, "%s", a->pilot.name);
            session_row(menu, panel, "Accept", "", TS_ACCEPT, a->pilot.id, a->request);
            session_row(menu, panel, "Decline", "", TS_DECLINE, a->pilot.id, a->request);
            row(menu, panel, "Back", "", CHOICE_OPEN, 0, 0);
            FILL(panel->hint, "Allow this Steam friend to join your campaign?");
            return true;
        }
        case WING_WAITING: {
            const TsApplication *j = &session->joining;
            FILL(panel->head, "%s", j->heard ? "Waiting for approval" : "Requesting to join...");
            FILL(panel->summary, "%s", j->pilot.name);
            session_row(menu, panel, "Cancel request", "", TS_CANCEL, j->pilot.id, j->request);
            row(menu, panel, "Back", "", CHOICE_OPEN, 0, 0);
            FILL(panel->hint, "Wait for your host. Back keeps the request open.");
            return true;
        }
        case WING_INVITE:
            friend_draw(menu, panel, link, old, pad);
            FILL(panel->head, "Invite friend");
            if (!panel->pages && panel->friend_pages)
                FILL(panel->hint, "Invite a pilot who already has Tandem open.");
            return true;
        case WING_CONFIRM_INVITE: {
            const WingFriend *friend_info = wing_friend(link, menu->invite_index);
            FILL(panel->head, "Send Steam invitation?");
            bool current = friend_info && friend_info->id == menu->invitee;
            FILL(panel->summary, "%s", current ? friend_info->name : "Friend list changed");
            row(menu, panel, "Back", "", CHOICE_OPEN, WING_HOME, 0);
            if (current)
                session_row(menu, panel, "Send invite", "", TS_SEND_INVITE, menu->invitee,
                            room->id);
            FILL(panel->hint, "Invite only someone who has already opened Tandem.");
            return true;
        }
        default:
            return false;
    }
}
#endif
