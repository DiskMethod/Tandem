/* The mod belongs to the campaign, not a global toggle. The native title
   page offers only the packages available on this machine. */
static bool lib_has_mods(const TlLibrary *library) {
    return tl_installed(&library->shelf, TD_ARMOURY) || tl_installed(&library->shelf, TD_INFERNO);
}

static void lib_choose_game(AcPage *page, const CampaignUi *browser, const TlLibrary *library) {
    lib_add(page, 0, "GAMEPLAY");
    for (unsigned id = 0; id < TD_GAMEPLAYS; ++id) {
        if (!tl_installed(&library->shelf, id))
            continue;
        lib_add(page, LK_PROFILE + id, td_gameplay_name(id));
        if (browser->gameplay == id)
            page->focus = page->count - 1;
    }
    lib_back(page);
}

static void lib_switch_prompt(CampaignUi *browser, TlTransition next) {
    browser->return_page = browser->page;
    browser->page = LIB_SWITCH;
    browser->next = next;
}

static void lib_switch_page(AcPage *page, const CampaignUi *browser, const TlLibrary *library) {
    const TlTransition *next = &browser->next;
    if (!tl_installed(&library->shelf, next->target)) {
        lib_add(page, 0,
                next->target == TD_ARMOURY ? "AC6 ARMOURY 1.58.1 REQUIRED"
                                           : "RUBICON'S INFERNO 2.0.2 REQUIRED");
        lib_add(page, 0, "PUT THE ARCHIVE OR FOLDER IN MODS");
        lib_back(page);
        return;
    }
    lib_line(page, "SWITCH TO ", td_gameplay_name(next->target));
    if (next->op == TL_CREATE_AGAIN) {
        lib_line(page, "CREATE: ", next->name);
        if (!point_empty(next->id))
            lib_add(page, 0, "ORIGINAL CAMPAIGN WILL BE KEPT");
    } else if (next->op == TL_JOIN_AGAIN)
        lib_add(page, 0, "REJOIN YOUR HOST AFTER RESTART");
    else
        lib_line(page, "CAMPAIGN: ", browser->card.name);
    lib_add(page, LK_RESTART, "RESTART GAME");
    lib_back(page);
}

static void lib_switch_progress(AcPage *page, const TlLibrary *library) {
    if (library->management.op || library->refresh) {
        lib_add(page, LK_PENDING, "PREPARING GAMEPLAY");
    } else if (library->shelf.flags & TL_SWITCHING) {
        if (library->quit_requested)
            lib_add(page, LK_PENDING, "RESTARTING GAME");
        else {
            lib_add(page, 0, "QUIT GAME TO FINISH SWITCHING");
            lib_add(page, LK_TO_TITLE, "RETURN TO TITLE");
            lib_add(page, LK_CANCEL_RESTART, "CANCEL SWITCH");
        }
    } else {
        lib_add(page, 0, library->error ? lib_problem(library->error, 0) : "SWITCH CANCELED");
        lib_back(page);
    }
}
