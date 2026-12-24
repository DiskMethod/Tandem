/* The suggested name lets a controller user start without a keyboard.
   It is replaced by the first typed character, never by opening the page. */
static void lib_draft(CampaignUi *browser, const TlLibrary *library, unsigned mode) {
    static const char *names[] = {"RAVENS",     "NIGHT FLIGHT", "IRON WINGS",
                                  "BLACK SKY",  "RED SHIFT",    "NORTH STAR",
                                  "HIGH ORBIT", "DUST STORM",   "LAST LIGHT"};
    *browser = (CampaignUi){.page = LIB_DRAFT,
                            .mode = mode,
                            .gameplay = TD_GAMEPLAY,
                            .suggested = true,
                            .origin = browser->page};
    if (mode == TL_ADOPT)
        snprintf(browser->name, sizeof browser->name, "ORIGINAL DUO");
    else if (library->shelf.total < sizeof names / sizeof *names)
        snprintf(browser->name, sizeof browser->name, "%s", names[library->shelf.total]);
    else
        snprintf(browser->name, sizeof browser->name, "RAVENS %u", library->shelf.total + 1);
}

static void lib_card_label(char line[104], const TlCard *card) {
    char chosen[48];
    lib_name(chosen, card);
    if (tl_gameplay(card) && !(card->flags & (TL_MISSING | TL_FOREIGN))) {
        snprintf(line, 104, "%s: %s", chosen,
                 tl_gameplay(card) == TD_ARMOURY ? "ARMOURY" : "INFERNO");
        return;
    }
    snprintf(line, 104, "%s: %s", chosen,
             (card->flags & TL_FOREIGN)   ? "OTHER CONTENT"
             : (card->flags & TL_MISSING) ? "MISSING SAVE"
                                          : card->wing);
}

static void lib_shelf(AcPage *page, const TlLibrary *library, const CampaignUi *browser) {
    const TlResponse *response = &library->shelf;
    if (!library->loaded || library->refresh || library->cancel) {
        lib_add(page, 0, library->error ? lib_problem(library->error, 0) : "READING CAMPAIGNS");
        lib_back(page);
        return;
    }

    /* At most five campaigns, two paging actions, one management command
       or heading, and Back. The legacy import only appears on page one. */
    bool manage = browser->page == LIB_MANAGE;
    bool partial = response->flags & TL_PARTIAL;
    if (manage)
        lib_add(page, 0, partial ? "MANAGE: SOME SAVES UNAVAILABLE" : "MANAGE CAMPAIGNS");
    else if (!response->count)
        lib_add(page, 0, partial ? "CAMPAIGNS UNAVAILABLE" : "NO SAVED CAMPAIGNS");
    for (unsigned i = 0; i < response->count; i++) {
        const TlCard *card = response->cards + i;
        char line[104];
        lib_card_label(line, card);
        if (manage)
            ac_group(page, LK_CARD + card->slot, line, "");
        else
            lib_add(page, LK_CARD + card->slot, line);
        if (point_equal(card->id, browser->card.id))
            page->focus = page->count - 1;
    }
    if ((response->page + 1) * TL_PAGE < response->total)
        lib_add(page, LK_NEXT, "NEXT PAGE");
    if (response->page)
        lib_add(page, LK_PREV, "PREVIOUS PAGE");
    if (!manage) {
        if (!response->page && (response->flags & TL_LEGACY))
            ac_group(page, LK_LINK, "LINK EXISTING DUO", "");
        if (response->count)
            ac_group(page, LK_MANAGE,
                     partial ? "MANAGE: SOME SAVES UNAVAILABLE" : "MANAGE CAMPAIGNS", "");
    }
    lib_back(page);
}

static void lib_identity(AcPage *page, const TlCard *card) {
    char chosen[48], line[104];
    lib_name(chosen, card);
    snprintf(line, sizeof line, "%s: %s", chosen, card->wing);
    lib_add(page, 0, line);
}

static void lib_options(AcPage *page, const TlCard *card) {
    lib_identity(page, card);
    if (card->flags & TL_FOREIGN)
        lib_add(page, 0, "REQUIRES DIFFERENT CONTENT");
    else if (card->flags & TL_MISSING)
        lib_add(page, 0, "LOCAL SAVE MISSING");
    else if (card->flags & TL_UNFINISHED)
        lib_add(page, LK_REOPEN, "REOPEN FOR ORIGINAL PILOT");
    else {
        lib_add(page, LK_LEAD, "HOST SESSION");
        if (card->flags & TL_STARTED)
            lib_add(page, LK_RECOVER, "LOAD EARLIER SAVE");
    }
    if (!(card->flags & TL_FOREIGN)) {
        if (!(card->flags & TL_UNFINISHED))
            ac_group(page, LK_RENAME, "RENAME CAMPAIGN", "");
        ac_group(page, LK_DELETE, "DELETE CAMPAIGN", "");
    }
    lib_back(page);
}

static void lib_delete(AcPage *page, const TlCard *card) {
    lib_add(page, 0, "DELETE THIS CAMPAIGN?");
    lib_identity(page, card);
    lib_add(page, 0, "YOUR SAVE AND BACKUPS WILL BE LOST");
    lib_add(page, 0, "YOUR WINGMATE KEEPS THEIR COPY");
    /* Repeating Confirm from the previous page must never erase a save. */
    lib_add(page, KEY_BACK, "CANCEL");
    lib_add(page, LK_ERASE, "DELETE");
}

/* The source is a saved campaign, not a second gameplay package. Its
   local slot number is never used as the identity of the new campaign. */
static void lib_sources(AcPage *page, const CampaignUi *browser, const TlLibrary *library) {
    const TlResponse *list = &library->sources;
    if (library->fetching_sources || library->error) {
        lib_add(page, 0,
                library->fetching_sources ? "READING CAMPAIGNS" : lib_problem(library->error, 0));
        lib_back(page);
        return;
    }
    lib_add(page, LK_FRESH, "FRESH START");
    for (unsigned i = 0; i < list->count; ++i) {
        const TlCard *source = list->cards + i;
        if (!(source->flags & TL_CAN_COPY))
            continue;
        char name[48], label[104];
        lib_name(name, source);
        snprintf(label, sizeof label, "COPY: %s", name);
        lib_add(page, LK_CARD + source->slot, label);
        if (point_equal(browser->source.id, source->id))
            page->focus = page->count - 1;
    }
    if ((list->page + 1) * TL_PAGE < list->total)
        lib_add(page, LK_NEXT, "NEXT PAGE");
    if (list->page)
        lib_add(page, LK_PREV, "PREVIOUS PAGE");
    lib_back(page);
}

static void lib_editor(AcPage *page, const CampaignUi *browser, const TlLibrary *library) {
    char line[48];
    bool rename = browser->mode == TL_RENAME;
    snprintf(line, sizeof line, "%s: %s%s", rename ? "LOCAL NAME" : "NAME", browser->name,
             strlen(browser->name) < TL_NAME - 1 ? "_" : "");
    lib_add(page, 0, line);
    if (browser->mode == TL_NEW && lib_has_mods(library)) {
        snprintf(line, sizeof line, "GAMEPLAY: %s", td_gameplay_name(browser->gameplay));
        ac_group(page, LK_GAMEPLAY, line, "");
        if (td_accepts_original(browser->gameplay) && (library->shelf.flags & TL_CAN_COPY)) {
            if (point_empty(browser->source.id))
                ac_group(page, LK_SOURCE, "START: FRESH", "");
            else {
                char name[48], label[64];
                lib_name(name, &browser->source);
                snprintf(label, sizeof label, "COPY: %s", name);
                ac_group(page, LK_SOURCE, label, "");
                lib_add(page, 0, "KEEPS STORY AND AC PROGRESS");
            }
        }
    }
    bool legacy = browser->mode == TL_ADOPT;
    if (legacy)
        lib_add(page, 0, "ORIGINAL SAVE WILL BE KEPT");
    lib_add(page, LK_CONFIRM, rename ? "SAVE NAME" : legacy ? "LINK CAMPAIGN" : "CREATE CAMPAIGN");
    lib_back(page);
}
