/* The normal path shows the campaign, what we're waiting for, and Cancel.
   Separate the two choices only when the pilots picked different saves. */
static void lib_wait(AcPage *page, const WingLink *link, const CampaignUi *browser) {
    const TlLibrary *library = &link->library;
    const TlFlight *admission = &library->flight;
    const TlSignal *proposal = admission->mine.name[0] ? &admission->mine : &admission->theirs;
    const char *wing = link->peer.id ? link->peer.name : admission->card.wing;
    bool crossed = admission->mode == TL_RESUME && !admission->solo && !link->peer.id
                   && link->online && !admission->error && browser->page == LIB_WAIT
                   && ts_fresh(link->now, admission->exposed, 2200);
    if (*proposal->name) {
        char chosen[48];
        if (admission->card.flags & TL_REPEATED)
            lib_name(chosen, &admission->card);
        else
            snprintf(chosen, sizeof chosen, "%s", proposal->name);
        lib_line(page, crossed ? "YOU: " : "", chosen);
    }
    if (browser->page == LIB_CANCEL) {
        lib_add(page, 0, "CANCEL CAMPAIGN SETUP?");
        lib_add(page, LK_STAY, "KEEP WAITING");
        lib_add(page, LK_STOP, "RETURN TO TITLE");
        return;
    }
    if (admission->error || browser->page == LIB_HELP) {
        if (!tdp_ready(&library->selection)) {
            lib_add(page, 0, lib_profile_issue(library->selection.status));
            if (library->selection.status == TDP_SAVE_CONFLICT
                || library->selection.status == TDP_AMBIGUOUS)
                lib_add(page, 0, "USE A DEDICATED CO-OP PROFILE");
            else if (library->selection.status == TDP_UNAVAILABLE)
                lib_add(page, 0, "NO ACTIVE MOD DATA FROM LOADER");
            else if (library->selection.status == TDP_VERSION)
                lib_add(page, 0, "CHECK AC6 AND TANDEM VERSIONS");
            else if (library->selection.status == TDP_MISSING_RULES)
                lib_add(page, 0, "TRY A VANILLA CO-OP PROFILE");
            else if (library->selection.status == TDP_CHANGED)
                lib_add(page, 0, "CHECK ENABLED MODS AND ORDER");
            lib_add(page, LK_STOP, "RETURN TO TITLE");
            return;
        }
        unsigned error = admission->error ? admission->error : library->error;
        lib_add(page, 0,
                !link->online        ? "STEAM OFFLINE"
                : !library->can_play ? "CAMPAIGNS UNAVAILABLE"
                                     : lib_problem(error, admission->profile_status));
        if (error == TL_UNAVAILABLE && link->online)
            lib_add(page, 0, "CHECK YOUR TANDEM INSTALLATION");
        if (error == TL_DIFFERENT)
            lib_add(page, 0, "CHECK MODS AND LOAD ORDER");
        if (error == TL_TABLES)
            lib_add(page, 0, "USE THE SAME BUILD ON BOTH PCS");
        if (error == TL_NO_SAVE || error == TL_DAMAGED || error == TL_PROOF_ERROR)
            lib_add(page, 0, "USE RECOVER CAMPAIGN");
        lib_add(page, LK_STOP, "RETURN TO TITLE");
        return;
    }
    if (admission->mode == TL_BROWSE && !admission->reviewed
        && !point_empty(admission->theirs.id)) {
        bool legacy = proposal->mode == TL_ADOPT;
        if (*wing)
            lib_line(page, "HOST: ", wing);
        if (legacy)
            lib_add(page, 0, "ORIGINAL SAVE WILL BE KEPT");
        if (!point_empty(proposal->origin)) {
            if (!point_equal(proposal->origin, admission->source.id)
                || point_empty(admission->proof))
                lib_add(page, 0, "CHECKING ORIGINAL CAMPAIGN");
            else {
                char name[48];
                lib_name(name, &admission->source);
                lib_line(page, "COPY: ", name);
                lib_add(page, 0, "KEEPS STORY AND AC PROGRESS");
                lib_add(page, LK_SIGN, "COPY AND JOIN");
            }
        } else if (!legacy || tl_can_link(library))
            lib_add(page, LK_SIGN, legacy ? "LINK WITH THIS PILOT" : "JOIN THIS CAMPAIGN");
        else
            lib_add(page, 0, "NO ORIGINAL DUO TO LINK");
        lib_add(page, LK_STOP, "DECLINE");
        return;
    }
    if (admission->mode == TL_RESUME && !admission->solo && !link->peer.id
        && ts_fresh(link->now, admission->other_version, 2200)) {
        lib_add(page, 0, "TANDEM VERSIONS DIFFER");
        lib_add(page, 0, "UPDATE BOTH COMPUTERS");
        lib_add(page, LK_STOP, "RETURN TO TITLE");
        return;
    }
    if (crossed) {
        const TlResponse *response = &library->shelf;
        const TlCard *known = NULL;
        for (unsigned i = 0; i < response->count; i++) {
            const TlCard *other = response->cards + i;
            if (point_equal(other->id, admission->remote.id)
                && !memcmp(other->mate, admission->card.mate, sizeof other->mate))
                known = other;
        }
        lib_add(page, 0, "DIFFERENT CAMPAIGNS SELECTED");
        if (known) {
            char label[48];
            lib_name(label, known);
            lib_line(page, "WINGMATE: ", label);
        }
        lib_add(page, LK_SWITCH, "CHANGE CAMPAIGN");
        lib_add(page, LK_STOP, "RETURN TO TITLE");
        return;
    }
    bool locked = tl_launching(admission) && !lib_returned(link);
    if (!locked && admission->mode == TL_RESUME && !admission->registered
        && !admission->mine.recover)
        lib_add(page, 0, "LOADING CAMPAIGN");
    else if (!locked && link->online && admission->mode == TL_RESUME && !admission->solo
             && !link->peer.id)
        lib_line(page, "WAITING FOR ", *wing ? wing : "WINGMATE");
    else {
        const char *status = !link->online && !admission->solo ? "STEAM OFFLINE"
                             : admission->solo                 ? "OPENING GARAGE"
                             : admission->mine.recover || admission->theirs.recover
                                 ? "OPENING RECOVERY"
                             : library->io.op == TL_LINK   ? "COPYING ORIGINAL DUO"
                             : !admission->room && !locked ? "CONNECTING"
                                                           : "LOADING CAMPAIGN";
        /* A locked handoff needs a focusable row but has no new action. */
        lib_add(page, locked ? LK_STAY : 0, status);
    }
    if (!locked)
        lib_add(page, LK_ABORT, "CANCEL");
}

static void lib_render(SquadUi *ui, const WingLink *link) {
    CampaignUi *browser = &ui->campaigns;
    const TlLibrary *library = &link->library;
    AcPage page = {.owner = ui->owner};
    if (browser->page == LIB_UPDATING && browser->mode && !library->management.op
        && !library->refresh && !library->error && library->loaded) {
        /* Only display the new label or remove the card after the
           launcher has returned its updated catalogue. */
        browser->page =
            browser->origin == LIB_MANAGE && library->shelf.total > 1 ? LIB_MANAGE : LIB_SHELF;
        browser->mode = browser->origin = 0;
    }
    switch (browser->page) {
        case LIB_SHELF:
        case LIB_MANAGE:
            lib_shelf(&page, &link->library, browser);
            break;
        case LIB_OPTIONS:
            lib_options(&page, &browser->card);
            break;
        case LIB_DRAFT:
            lib_editor(&page, browser, library);
            break;
        case LIB_GAMEPLAY:
            lib_choose_game(&page, browser, library);
            break;
        case LIB_SOURCES:
            lib_sources(&page, browser, library);
            break;
        case LIB_SWITCH:
            lib_switch_page(&page, browser, library);
            break;
        case LIB_RESTART:
            lib_switch_progress(&page, library);
            break;
        case LIB_DELETE:
            lib_delete(&page, &browser->card);
            break;
        case LIB_UPDATING:
            if (browser->mode && (library->management.op || library->refresh))
                lib_add(&page, LK_PENDING,
                        browser->mode == TL_DELETE ? "DELETING CAMPAIGN" : "SAVING NAME");
            else {
                lib_add(&page, 0, "COULD NOT UPDATE CAMPAIGN");
                if (library->error)
                    lib_add(&page, 0, lib_problem(library->error, 0));
                lib_back(&page);
            }
            break;
        default:
            lib_wait(&page, link, browser);
            break;
    }
    if (page.count && page.items[page.focus].key)
        lib_replace(ui, &ui->frame.page, &page);
    else
        lib_close(ui);
}
