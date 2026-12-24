/* Handle a validated title request. Only the local operator can
   change the selection or initiate the next admission step. */
static void lib_resume(SquadUi *ui, WingLink *link, unsigned action) {
    CampaignUi *browser = &ui->campaigns;
    TlLibrary *library = &link->library;
    if (browser->card.flags & (TL_MISSING | TL_FOREIGN)) {
        browser->page = LIB_OPTIONS;
        return;
    }
    if (tl_gameplay(&browser->card) != TD_GAMEPLAY) {
        unsigned op = action == LK_LEAD      ? TL_HOST_AGAIN
                      : action == LK_RECOVER ? TL_RECOVER_AGAIN
                                             : TL_LOAD_AGAIN;
        lib_switch_prompt(browser, (TlTransition){.target = tl_gameplay(&browser->card),
                                                  .op = op,
                                                  .id = browser->card.id});
        return;
    }
    if (!library->can_play || !link->online) {
        browser->page = LIB_HELP;
        return;
    }
    if (!tl_choose(library, &browser->card, action == LK_LEAD)) {
        browser->page = LIB_HELP;
        return;
    }
    if (action == LK_RECOVER)
        library->flight.mine.recover = 1;
    browser->page = LIB_WAIT;
}

static void lib_public(SquadUi *ui, const WingLink *link) {
    const TsSession *session = &link->service.session;
    unsigned page = session->review.request    ? WING_REVIEW
                    : session->room.id         ? WING_HOSTING
                    : session->joining.request ? WING_WAITING
                                               : WING_DIRECTORY;
    menu_page(&ui->menu, page);
    ui->campaigns.page = LIB_PUBLIC;
}

static void lib_open(SquadUi *ui, CoMenu *dev, WingLink *link, const AcRequest *request) {
    TlLibrary *library = &link->library;
    if (library->management.op || request->key == LK_PENDING)
        return;
    lib_close(ui);
    ui->owner = request->owner;
    ui->screen = AC_TITLE;
    ui->menu = (CoMenu){.native = true, .tag = dev->tag};
    CampaignUi *browser = &ui->campaigns;
    if (!tdp_ready(&library->selection)) {
        browser->page = LIB_HELP;
        return;
    }
    if (request->key == LK_CANCEL_RESTART) {
        if (tl_switch(library, &(TlTransition){0}))
            browser->page = LIB_RESTART;
        else
            browser->page = LIB_HELP;
        return;
    }
    if (request->key == LK_RETURN && !library->resumed && library->shelf.resume.op) {
        const TlTransition *next = &library->shelf.resume;
        library->resumed = true;
        browser->page = LIB_HELP;
        if (next->target != TD_GAMEPLAY || !library->can_play || !link->online)
            return;
        if (next->op == TL_CREATE_AGAIN) {
            if (link->service.lobby && tl_offer(library, TL_NEW, next->name)) {
                library->flight.mine.origin = next->id;
                browser->page = LIB_WAIT;
            }
        } else if (next->op == TL_JOIN_AGAIN) {
            if (link->service.lobby && tl_browse(library)) {
                ts_post(&link->service, TS_BROWSE, 0, 0);
                lib_public(ui, link);
                browser->next = *next;
                browser->find_host_until = link->now + 14000;
            }
        } else {
            browser->card = library->shelf.start;
            if (next->op == TL_REOPEN_AGAIN) {
                if (link->service.lobby && tl_reopen(library, &browser->card))
                    browser->page = LIB_WAIT;
            } else
                lib_resume(ui, link,
                           next->op == TL_HOST_AGAIN      ? LK_LEAD
                           : next->op == TL_RECOVER_AGAIN ? LK_RECOVER
                                                          : LK_START);
        }
        return;
    }
    if (request->key == LK_RETRY) {
        /* Keep the reason visible while the service is being checked.
           A successful listing clears it, not the press that asks for help. */
        library->refresh = true;
        library->page = 0;
        library->next = 0;
        browser->page = LIB_HELP;
        return;
    }
    if (library->flight.mode) {
        if (request->key == LK_ABORT) {
            browser->page = LIB_CANCEL;
            return;
        }
        if (!link->peer.id && library->flight.mode != TL_RESUME && !library->flight.error)
            lib_public(ui, link);
        else
            browser->page = LIB_WAIT;
        return;
    }
    if (request->key == LK_SHELF) {
        browser->page = LIB_SHELF;
        browser->card = library->shelf.selected;
        tl_request_list(library, 0);
    } else if (request->key == LK_CONTINUE && !point_empty(library->shelf.last)) {
        browser->card = library->shelf.selected;
        lib_resume(ui, link, LK_START);
    } else if (request->key == LK_NEW || request->key == LK_LINK)
        lib_draft(browser, library, request->key == LK_LINK ? TL_ADOPT : TL_NEW);
    else if (request->key == LK_JOIN && library->can_play && link->online && link->service.lobby) {
        if (!tl_browse(library)) {
            browser->page = LIB_HELP;
            return;
        }
        ts_post(&link->service, TS_BROWSE, 0, 0);
        lib_public(ui, link);
    } else
        browser->page = LIB_HELP;
}

static void lib_back_action(SquadUi *ui, WingLink *link) {
    CampaignUi *browser = &ui->campaigns;
    TlLibrary *library = &link->library;
    switch (browser->page) {
        case LIB_SOURCES:
            library->fetching_sources = false;
            browser->page = LIB_DRAFT;
            return;
        case LIB_GAMEPLAY:
            browser->page = LIB_DRAFT;
            return;
        case LIB_SWITCH:
            browser->page = browser->return_page;
            browser->next = (TlTransition){0};
            if (browser->page)
                return;
            break;
        case LIB_RESTART:
            if (library->management.op || library->refresh || library->quit_requested)
                return;
            if (library->shelf.flags & TL_SWITCHING) {
                (void)tl_switch(library, &(TlTransition){0});
                return;
            }
            break;
        case LIB_MANAGE:
            browser->page = LIB_SHELF;
            return;
        case LIB_UPDATING:
            if (library->management.op || library->refresh)
                return;
            *browser = (CampaignUi){.page = LIB_SHELF};
            tl_request_list(library, library->page);
            return;
        case LIB_DELETE:
        case LIB_DRAFT:
            if (browser->page == LIB_DELETE || browser->mode == TL_RENAME) {
                browser->page = LIB_OPTIONS;
                browser->mode = 0;
                return;
            }
            /* fall through */
        case LIB_OPTIONS:
            if (browser->origin) {
                browser->page = browser->origin;
                browser->origin = 0;
                return;
            }
            break;
        case LIB_CANCEL:
            browser->page = LIB_WAIT;
            return;
        case LIB_WAIT:
            if (tl_launching(&library->flight) && !lib_returned(link))
                return;
            /* Nobody else is connected to this choice yet. Back is
               reversible, so it doesn't need another confirmation. */
            if (library->flight.mode == TL_RESUME && !link->peer.id && !library->flight.room
                && !library->flight.issued && !library->flight.prepared) {
                library->cancel = true;
                if (browser->origin) {
                    browser->page = browser->origin;
                    browser->origin = 0;
                    return;
                }
                break;
            }
            if (!library->flight.error && !library->flight.mine.armed) {
                browser->page = LIB_CANCEL;
                return;
            }
            break;
    }
    if (library->flight.mode)
        library->cancel = true;
    lib_close(ui);
}

static void lib_change(CampaignUi *browser, TlLibrary *library, unsigned op) {
    const char *name = op == TL_RENAME ? browser->name : NULL;
    browser->mode = tl_manage(library, op, &browser->card, name) ? op : 0;
    browser->page = LIB_UPDATING;
}

static void lib_select(SquadUi *ui, WingLink *link, unsigned key) {
    CampaignUi *browser = &ui->campaigns;
    TlLibrary *library = &link->library;
    TlFlight *admission = &library->flight;
    if (key == KEY_BACK) {
        lib_back_action(ui, link);
        return;
    }
    if (browser->page == LIB_RESTART) {
        if (key == LK_CANCEL_RESTART)
            lib_back_action(ui, link);
        else if (key == LK_TO_TITLE)
            lib_close(ui);
        return;
    }
    if (browser->page == LIB_SWITCH) {
        if (key == LK_RESTART && tl_installed(&library->shelf, browser->next.target)) {
            /* Browsing has not requested a seat. Once a pilot applies we
               must not discard a real flight to switch games. */
            if (admission->mode == TL_BROWSE && !link->peer.id
                && !link->service.session.joining.request && !link->service.session.room.id)
                *admission = (TlFlight){0};
            if (tl_switch(library, &browser->next))
                browser->page = LIB_RESTART;
            else
                browser->page = LIB_HELP;
        }
        return;
    }
    if (browser->page == LIB_DRAFT && browser->mode == TL_NEW && key == LK_GAMEPLAY
        && lib_has_mods(library)) {
        browser->page = LIB_GAMEPLAY;
        browser->keys = (CampaignKeys){0};
        return;
    }
    if (browser->page == LIB_DRAFT && browser->mode == TL_NEW && key == LK_SOURCE
        && td_accepts_original(browser->gameplay) && (library->shelf.flags & TL_CAN_COPY)) {
        library->error = 0;
        library->source_page = 0;
        library->fetching_sources = true;
        browser->page = LIB_SOURCES;
        browser->keys = (CampaignKeys){0};
        return;
    }
    if (browser->page == LIB_SOURCES) {
        const TlResponse *list = &library->sources;
        if (library->fetching_sources || library->error)
            return;
        if ((key == LK_NEXT && (list->page + 1) * TL_PAGE < list->total)
            || (key == LK_PREV && list->page)) {
            library->source_page = key == LK_NEXT ? list->page + 1 : list->page - 1;
            library->fetching_sources = true;
        } else if (key == LK_FRESH) {
            browser->source = (TlCard){0};
            browser->page = LIB_DRAFT;
        } else {
            for (unsigned i = 0; i < list->count; ++i) {
                const TlCard *source = list->cards + i;
                if (key == LK_CARD + source->slot && tl_card(source)
                    && (source->flags & TL_CAN_COPY)) {
                    browser->source = *source;
                    browser->page = LIB_DRAFT;
                    break;
                }
            }
        }
        return;
    }
    if (browser->page == LIB_GAMEPLAY) {
        if (key >= LK_PROFILE && key < LK_PROFILE + TD_GAMEPLAYS
            && tl_installed(&library->shelf, key - LK_PROFILE)) {
            /* A copy chosen for one overhaul is not a choice to seed another. */
            if (browser->gameplay != key - LK_PROFILE)
                browser->source = (TlCard){0};
            browser->gameplay = key - LK_PROFILE;
            browser->page = LIB_DRAFT;
        }
        return;
    }
    if (key == LK_SWITCH && admission->mode == TL_RESUME && !link->peer.id && !admission->issued
        && !admission->prepared) {
        /* Abandon just this selection; keep the other PC waiting.
           Redraw from disk after the old local binding is released. */
        library->cancel = true;
        *browser = (CampaignUi){.page = LIB_SHELF};
        return;
    }
    if (key == LK_STOP) {
        if (admission->mode)
            library->cancel = true;
        lib_close(ui);
        return;
    }
    if (key == LK_ABORT) {
        lib_back_action(ui, link);
        return;
    }
    if (key == LK_STAY) {
        if (!link->peer.id && admission->mode != TL_RESUME && !admission->error)
            lib_public(ui, link);
        else
            browser->page = LIB_WAIT;
        return;
    }
    if (key == LK_SIGN) {
        if (!tl_sign(library))
            tl_error(admission, TL_WRONG);
        return;
    }
    if ((browser->page == LIB_SHELF || browser->page == LIB_MANAGE) && library->loaded
        && !library->refresh && !library->cancel) {
        const TlResponse *shelf = &library->shelf;
        if (key == LK_LINK) {
            lib_draft(browser, library, TL_ADOPT);
            return;
        }
        if (key == LK_MANAGE) {
            if (shelf->total == 1 && shelf->count == 1) {
                browser->card = shelf->cards[0];
                browser->origin = LIB_SHELF;
                browser->page = LIB_OPTIONS;
            } else
                browser->page = LIB_MANAGE;
            return;
        }
        if ((key == LK_NEXT && (shelf->page + 1) * TL_PAGE < shelf->total)
            || (key == LK_PREV && shelf->page)) {
            tl_request_list(library, key == LK_NEXT ? shelf->page + 1 : shelf->page - 1);
            return;
        }
        for (unsigned i = 0; i < shelf->count; i++) {
            const TlCard *card = &shelf->cards[i];
            if (key != LK_CARD + card->slot)
                continue;
            browser->card = *card;
            browser->origin = browser->page;
            if (browser->page == LIB_MANAGE)
                browser->page = LIB_OPTIONS;
            else
                lib_resume(ui, link, LK_START);
            return;
        }
    } else if (browser->page == LIB_OPTIONS) {
        if (key == LK_RENAME && !(browser->card.flags & (TL_FOREIGN | TL_UNFINISHED))) {
            /* Editing a local label uses the same keyboard handling as a
               new campaign, without sending a new invitation. */
            browser->page = LIB_DRAFT;
            browser->mode = TL_RENAME;
            browser->suggested = true;
            browser->keys = (CampaignKeys){0};
            memcpy(browser->name, browser->card.name, TL_NAME);
        } else if (key == LK_DELETE && !(browser->card.flags & TL_FOREIGN)) {
            browser->page = LIB_DELETE;
        } else if (key == LK_REOPEN) {
            if (tl_gameplay(&browser->card) != TD_GAMEPLAY) {
                lib_switch_prompt(browser, (TlTransition){.target = tl_gameplay(&browser->card),
                                                          .op = TL_REOPEN_AGAIN,
                                                          .id = browser->card.id});
                return;
            }
            if (library->can_play && link->online && link->service.lobby
                && tl_reopen(library, &browser->card))
                browser->page = LIB_WAIT;
            else
                browser->page = LIB_HELP;
        } else if (key == LK_LEAD || key == LK_RECOVER)
            lib_resume(ui, link, key);
    } else if (browser->page == LIB_DELETE && key == LK_ERASE)
        lib_change(browser, library, TL_DELETE);
    else if (browser->page == LIB_DRAFT && key == LK_CONFIRM) {
        size_t n = strlen(browser->name);
        while (n && browser->name[n - 1] == ' ')
            browser->name[--n] = 0;
        if (!tl_name(browser->name))
            return;
        if (browser->mode == TL_RENAME) {
            if (!strcmp(browser->name, browser->card.name))
                lib_back_action(ui, link);
            else
                lib_change(browser, library, TL_RENAME);
            return;
        }
        if (browser->mode == TL_NEW && browser->gameplay != TD_GAMEPLAY) {
            TlTransition choice = {.target = browser->gameplay, .op = TL_CREATE_AGAIN};
            if (td_accepts_original(choice.target))
                choice.id = browser->source.id;
            memcpy(choice.name, browser->name, TL_NAME);
            lib_switch_prompt(browser, choice);
            return;
        }
        if (!library->can_play || !link->online || !link->service.lobby
            || !tl_offer(library, browser->mode, browser->name)) {
            browser->page = LIB_HELP;
            return;
        }
        if (browser->mode == TL_NEW && td_accepts_original(browser->gameplay))
            admission->mine.origin = browser->source.id;
        browser->page = LIB_WAIT;
    }
}
