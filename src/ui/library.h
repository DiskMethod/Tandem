#ifndef TANDEM_CAMPAIGN_LIBRARY_UI_H
#define TANDEM_CAMPAIGN_LIBRARY_UI_H

/* Title choices use AC6's own command list. Selecting a saved campaign
   is the local vote to load it; management is a separate, optional path. */
enum {
    LK_CONTINUE = 100,
    LK_SHELF,
    LK_NEW,
    LK_JOIN,
    LK_LINK,
    LK_OPEN,
    LK_ABORT,
    LK_RETRY,
    LK_SIGN,
    LK_CONFIRM,
    LK_START,
    LK_LEAD,
    LK_RECOVER,
    LK_STOP,
    LK_PREV,
    LK_NEXT,
    LK_STAY,
    LK_MANAGE,
    LK_REOPEN,
    LK_SWITCH,
    LK_RENAME,
    LK_DELETE,
    LK_ERASE,
    LK_PENDING,
    LK_GAMEPLAY,
    LK_SOURCE,
    LK_FRESH,
    LK_RESTART,
    LK_TO_TITLE,
    LK_CANCEL_RESTART,
    LK_RETURN,
    LK_PROFILE = 200,
    LK_CARD = 1000
};

static void lib_add(AcPage *page, unsigned key, const char *label) {
    ac_add(page, key, label, "");
}

static void lib_line(AcPage *page, const char *prefix, const char *label) {
    char buf[112];
    snprintf(buf, sizeof buf, "%s%s", prefix, label);
    lib_add(page, 0, buf);
}

static void lib_back(AcPage *page) {
    lib_add(page, KEY_BACK, "BACK");
}

/* Same two pilots can use the very same name twice. Use a shared
   callsign only for that ambiguity, never a PC's local slot number. */
static void lib_name(char text[48], const TlCard *card) {
    static const char *const tags[] = {"SKY",  "ECHO", "WOLF", "ROOK", "ONYX",  "IVY",
                                       "DUSK", "NOVA", "BLUE", "GOLD", "FROST", "LARK",
                                       "HAWK", "ASH",  "ORB",  "PINE"};
    if (!(card->flags & TL_REPEATED)) {
        snprintf(text, 48, "%s", card->name);
        return;
    }
    unsigned sig = card->id.b[0] * 256u + card->id.b[1];
    /* Leave the complete tag visible even after the Continue prefix. */
    snprintf(text, 48, "%.13s (%s-%03u)", card->name, tags[sig & 15], (sig >> 4) % 1000);
}

static void lib_replace(SquadUi *ui, AcPage *to, AcPage *page) {
    bool same = to->revision && to->owner == page->owner && to->count == page->count
                && to->focus == page->focus;
    bool alike = same;
    for (unsigned i = 0; alike && i < page->count; i++)
        if (page->items[i].key != to->items[i].key)
            alike = false;
    if (same && !memcmp(to->items, page->items, sizeof page->items))
        return;
    page->revision = advance(&ui->serial);
    page->layout = alike ? to->layout : page->revision;
    *to = *page;
}

/* AC_SENT means AC6 took the command, not that the player finished
   first-time configuration. An enabled list after a native Back must
   have a way out. Only a new, explicit local gesture can take it. */
static bool lib_returned(const WingLink *link) {
    const TlFlight *admission = &link->library.flight;
    return admission->issued && !admission->active && link->library.title && admission->sent_at
           && link->now >= admission->sent_at && link->now - admission->sent_at >= 1400;
}

static const char *lib_profile_issue(TDProfileStatus status) {
    switch (status) {
        case TDP_WAIT:
            return "CHECKING ACTIVE MODS";
        case TDP_UNAVAILABLE:
            return "ACTIVE MODS UNVERIFIED";
        case TDP_VERSION:
            return "UNSUPPORTED BUILD";
        case TDP_AMBIGUOUS:
            return "CHECK CO-OP PROFILE";
        case TDP_SAVE_CONFLICT:
            return "WRONG SAVE SELECTED";
        case TDP_MODE:
            return "OFFLINE GAME REQUIRED";
        case TDP_CHANGED:
            return "LOADED MODS DIFFER";
        case TDP_MISSING_RULES:
            return "UNSUPPORTED MOD SET";
        default:
            return "CHECK CO-OP PROFILE";
    }
}

static void lib_root(SquadUi *ui, const WingLink *link) {
    const TlLibrary *library = &link->library;
    const TlFlight *admission = &library->flight;
    const TlResponse *cat = &library->shelf;
    AcPage page = {0};
    char title[80], chosen[48];
    ui->frame.reopen = 0;
    if (!tdp_ready(&library->selection)) {
        lib_add(&page, LK_RETRY, lib_profile_issue(library->selection.status));
    } else if (admission->mode && !admission->active && !library->cancel) {
        const char *name = admission->mine.name[0] ? admission->mine.name : admission->theirs.name;
        if (*name)
            snprintf(title, sizeof title, "CAMPAIGN: %s", name);
        else
            snprintf(title, sizeof title, "JOIN CAMPAIGN");
        lib_add(&page, LK_OPEN, title);
        if (!tl_launching(admission) || lib_returned(link))
            lib_add(&page, LK_ABORT, "CANCEL SETUP");
    } else if (library->management.op) {
        lib_add(&page, LK_PENDING, "UPDATING CAMPAIGNS");
    } else if (library->loaded && (cat->flags & TL_SWITCHING)) {
        lib_add(&page, LK_CANCEL_RESTART, "CANCEL SWITCH");
    } else if (library->loaded && cat->resume.op && !library->resumed && !library->cancel
               && !admission->active) {
        lib_add(&page, LK_RETURN, "RESUMING CAMPAIGN");
        ui->frame.reopen = LK_RETURN;
    } else if (!library->loaded || library->cancel || admission->active) {
        lib_add(&page, LK_RETRY,
                !library->loaded && !link->online  ? "STEAM OFFLINE"
                : library->error == TL_UNAVAILABLE ? "CAMPAIGN SERVICE UNAVAILABLE"
                : library->error                   ? "CHECK CAMPAIGNS"
                                                   : "READING CAMPAIGNS");
    } else {
        if (!point_empty(cat->last)) {
            lib_name(chosen, &cat->selected);
            snprintf(title, sizeof title, "CONTINUE: %s", chosen);
            lib_add(&page, LK_CONTINUE, title);
        } else if (cat->flags & TL_LEGACY)
            lib_add(&page, LK_LINK, "LINK EXISTING DUO");
        if (cat->total || (cat->flags & TL_PARTIAL))
            lib_add(&page, LK_SHELF, "LOAD CAMPAIGN");
        lib_add(&page, LK_NEW, "NEW CAMPAIGN");
        lib_add(&page, LK_JOIN,
                link->service.session.invitation.host     ? "JOIN CAMPAIGN: INVITED"
                : cat->total && !(cat->flags & TL_LEGACY) ? "JOIN NEW CAMPAIGN"
                                                          : "JOIN CAMPAIGN");
    }
    for (unsigned i = 0; i < page.count; i++)
        page.items[i].expandable = page.items[i].key != LK_CONTINUE;
    lib_replace(ui, &ui->frame.library, &page);
}

static void lib_close(SquadUi *ui) {
    close_page(ui);
    ui->campaigns = (CampaignUi){0};
    ui->frame.profile = (AcActivation){0};
}

static const char *lib_problem(unsigned code, unsigned state) {
    switch (code) {
        case TL_UNAVAILABLE:
            return "CAMPAIGN SERVICE UNAVAILABLE";
        case TL_ACCOUNT:
            return "STEAM PROFILE NOT READY";
        case TL_WRONG:
            return "DIFFERENT CAMPAIGN MEMBERS";
        case TL_NO_DUO:
            return "NO MATCHING DUO SAVE";
        case TL_NO_ORIGINAL:
            return "SHARED ORIGINAL SAVE REQUIRED";
        case TL_NO_SAVE:
            return "CAMPAIGN SAVE UNAVAILABLE";
        case TL_DAMAGED:
            return "SAVE NEEDS RECOVERY";
        case TL_PENDING:
            return "FINISH PENDING RECOVERY";
        case TL_DIFFERENT:
            return "GAME CONTENT DOES NOT MATCH";
        case TL_TABLES:
            return "TANDEM DATA DOES NOT MATCH";
        case TL_CHANNEL_ERROR:
            return "STEAM CONNECTION FAILED";
        case TL_CANCELED:
            return "OTHER PILOT CANCELED";
        case TL_DISAGREE:
            return "DIFFERENT CAMPAIGNS";
        case TL_PROOF_ERROR:
            return "DUO HISTORIES DO NOT MATCH";
        case TL_DISCONNECTED:
            return "PILOT DISCONNECTED";
        case TL_BAD_LOAD:
            return "DIFFERENT STARTING POINTS";
        case TL_GAME_ERROR:
            switch (state) {
                case AC_NO_PROFILE:
                    return "AC6 COULD NOT OPEN SAVE";
                case AC_INVALID_PROFILE:
                    return "AC6 COULD NOT READ SAVE";
                case AC_REFUSE_NEW:
                    return "SAVE CHANGED: START CANCELED";
                case AC_BUSY:
                    return "AC6 IS STILL SAVING";
                case AC_BAD_ROW:
                    return "TITLE COMMAND UNAVAILABLE";
                default:
                    return "AC6 PROFILE NOT READY";
            }
        default:
            return "CHECK THE TANDEM LAUNCHER";
    }
}

#include "ui/library/gameplay.inc"
#include "ui/library/cards.inc"
#include "ui/library/admission.inc"
#include "ui/library/actions.inc"

/* Retain the existing native Steam/friend directory and the receipt
   picker. Neither of these screens may turn Back into a stock action. */
static void lib_stage(SquadUi *ui, WingLink *link, const Campaign *campaign) {
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    CampaignUi *browser = &ui->campaigns;
    if (!admission->mode || library->cancel || browser->page == LIB_CANCEL
        || browser->page == LIB_HELP || browser->page == LIB_SWITCH || browser->page == LIB_RESTART)
        return;
    if (browser->find_host_until) {
        if (link->now >= browser->find_host_until || link->peer.id || admission->mode != TL_BROWSE
            || link->service.session.joining.request)
            browser->find_host_until = 0;
        else if (link->online && !link->service.intent.op) {
            /* A restart doesn't grant access. Reapply only to the same
               friend's still-advertised opening, never to their next room. */
            for (unsigned i = 0; i < link->hosting; i++) {
                const WingFriend *host = wing_friend(link, i);
                if (host && host->gameplay == TD_GAMEPLAY && host->opening
                    && !memcmp(browser->next.mate, host->member, 32)
                    && !memcmp(browser->next.id.b, &host->opening, 8)
                    && ts_post(&link->service, TS_REQUEST, host->id, host->opening)) {
                    browser->find_host_until = 0;
                    break;
                }
            }
        }
    }
    if (admission->error) {
        browser->page = LIB_WAIT;
        return;
    }
    if (campaign->linked && (admission->mine.recover || admission->theirs.recover)) {
        if (browser->page != LIB_POINTS) {
            browser->page = LIB_POINTS;
            ui->menu.peer = link->peer.id;
            ui->menu.room = campaign->room;
            ui->menu.was_linked = true;
            menu_page(&ui->menu, WING_POINTS);
        }
    } else if (link->peer.id || admission->mode == TL_RESUME) {
        if (browser->page == LIB_PUBLIC)
            menu_page(&ui->menu, 0);
        browser->page = LIB_WAIT;
    } else if (browser->page != LIB_PUBLIC
               && (link->service.session.room.id || admission->mode == TL_BROWSE))
        lib_public(ui, link);
    else if (admission->requested && !link->service.session.room.id
             && link->now > admission->requested + 2200)
        tl_error(admission, TL_CHANNEL_ERROR);
}

static void lib_redraw(SquadUi *ui, WingLink *link, const Campaign *campaign) {
    lib_stage(ui, link, campaign);
    unsigned p = ui->campaigns.page;
    if (p == LIB_PUBLIC || p == LIB_POINTS)
        redraw(ui, link, campaign, NULL, NULL, NULL);
    else
        lib_render(ui, link);
}

static unsigned lib_delegate(SquadUi *ui, CoMenu *dev, WingLink *link, const Campaign *campaign,
                             const AcRequest *request) {
    CoMenu *menu = &ui->menu;
    MenuChoice ch = {0};
    ui->campaigns.find_host_until = 0;
    if (request->key && request->key <= ui->shown.rows && request->key <= CO_ROWS)
        ch = menu->choice[request->key - 1];
    bool back =
        request->gesture == AC_BACK || request->key == KEY_BACK
        || (ch.op == CHOICE_OPEN && (ch.arg == 0 || ch.arg == WING_HOME || ch.arg == WING_ACTIVE));
    bool picker = menu->page == WING_INVITE || menu->page == WING_CONFIRM_INVITE
                  || menu->page == WING_CONFIRM_POINT;
    if (back && !picker) {
        if (ui->campaigns.page == LIB_POINTS) {
            if (campaign->points && (campaign->points->ui.flags & PV_EXIT))
                lib_close(ui);
            else
                ui->campaigns.page = LIB_CANCEL;
        } else if (menu->page == WING_DIRECTORY && !link->service.session.joining.request) {
            link->library.cancel = true;
            lib_close(ui);
        } else
            ui->campaigns.page = LIB_CANCEL;
        return 0;
    }
    if (ch.op == CHOICE_SESSION && ch.arg == TS_CLOSE) {
        ui->campaigns.page = LIB_CANCEL;
        return 0;
    }
    if (ch.op == CHOICE_OPENING && menu->page == WING_DIRECTORY
        && link->library.flight.mode == TL_BROWSE && !link->service.session.joining.request
        && !link->peer.id) {
        const WingFriend *f = wing_friend(link, ch.arg);
        if (f && ch.arg < link->hosting && f->opening && f->opening == ch.token
            && f->id == ch.identity && f->gameplay != TD_GAMEPLAY) {
            TlTransition next = {.target = f->gameplay, .op = TL_JOIN_AGAIN};
            memcpy(next.mate, f->member, 32);
            memcpy(next.id.b, &f->opening, sizeof f->opening);
            lib_switch_prompt(&ui->campaigns, next);
            return 0;
        }
    }
    unsigned answer = choose(ui, dev, link, campaign, request);
    if (!menu->page && ui->owner)
        ui->campaigns.page = LIB_WAIT;
    return answer;
}

static bool library_controls(SquadUi *ui, CoMenu *dev, WingLink *link, const Campaign *campaign,
                             uint64_t wall, const AcRequest *request, bool block,
                             unsigned *response) {
    TlLibrary *library = &link->library;
    const AcFeedback *fb = &ui->feedback;
    AcFrame *frame = &ui->frame;
    bool suspended = block || wing_overlay();
    library->title = ts_fresh(wall, fb->title_at, 450);
    library->garage_menu = ts_fresh(wall, fb->garage_at, 550);
    library->activated = fb->activation;
    library->can_play = (ui->features & (AC_LISTS | AC_PROFILES)) == (AC_LISTS | AC_PROFILES);
    lib_root(ui, link);
    library->waiting = false;
    frame->profile = (AcActivation){0};
    frame->departed = library->flight.active && library->flight.issued && !campaign->world
                              && campaign->mission <= 0 && !campaign->mission_view
                          ? library->ticket
                          : 0;
    if (ui->screen != AC_TITLE && (!request->serial || request->screen != AC_TITLE))
        return false;
    if (ui->screen == AC_TITLE
        && (suspended || !library->title
            || (ui->owner && (fb->owner != ui->owner || wall > fb->menu_at + 950))))
        lib_close(ui);
    /* A name edit changes the label, not the action. Consume an Enter
       from the displayed draft before publishing its last typed letter. */
    bool draft = ui->campaigns.page == LIB_DRAFT;
    if (ui->owner && ui->screen == AC_TITLE && !(draft && request->serial))
        lib_redraw(ui, link, campaign);
    if (request->serial) {
        ui->ack = request->serial;
        bool ok = !suspended && request->owner && request->owner == fb->owner
                  && request->context == ui->context && wall + 50 >= request->when
                  && wall <= request->when + 500 && request->screen == AC_TITLE
                  && (ui->frame.screens & (1u << AC_TITLE)) && !library->cancel;
        if (ok && request->gesture == AC_OPEN && request->revision == frame->library.revision) {
            library->title = true;
            lib_open(ui, dev, link, request);
        } else if (ok && ui->owner == request->owner && ui->screen == AC_TITLE
                   && request->revision == frame->page.revision) {
            if (draft && ui->campaigns.keys.typing) {
                /* A text key also reached AC6's native command bindings.
                   Acknowledge it without submitting or leaving the draft. */
            } else if (ui->campaigns.page == LIB_PUBLIC || ui->campaigns.page == LIB_POINTS)
                *response = lib_delegate(ui, dev, link, campaign, request);
            else if (request->gesture == AC_BACK)
                lib_back_action(ui, link);
            else if (request->gesture == AC_SELECT)
                lib_select(ui, link, request->key);
        } else
            ++ui->rejected;
        if (ui->owner && ui->screen == AC_TITLE)
            lib_redraw(ui, link, campaign);
    }
    if (ui->owner && ui->screen == AC_TITLE && ui->campaigns.page == LIB_RESTART
        && library->quit_requested && !suspended && (library->shelf.flags & TL_SWITCHING)) {
        if ((fb->activation >> 8) == library->quit_ticket)
            library->quit_requested = false;
        else
            frame->profile = (AcActivation){.action = AC_RESTART, .ticket = library->quit_ticket};
    }
    if (ui->owner && ui->screen == AC_TITLE && ui->campaigns.page == LIB_WAIT && !suspended
        && !library->cancel && !library->flight.error && !library->flight.issued
        && library->can_play) {
        const TlFlight *admission = &library->flight;
        library->waiting = true;
        if (!(admission->card.flags & TL_FOREIGN)
            && (admission->solo
                || (tl_match(admission)
                    && (admission->job.action != AC_PROCEED
                        || (campaign->linked && tl_agreed(admission, campaign->room))))))
            frame->profile = admission->job;
    }
    frame->until = wall + 850;
    frame->context = ui->context;
    frame->ack = ui->ack;
    frame->suspended = suspended;
    frame->notice[0] = 0;
    frame->notice_key = frame->prompt = 0;
    frame->ally.until = 0;
    ui->refreshed = ac_publish(frame) ? wall : 0;
    return true;
}
#endif
