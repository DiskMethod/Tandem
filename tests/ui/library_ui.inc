/* Exercise list ownership and the real profile coordinator. Synthetic
   save service: no game memory or personal data. */
#include "ui/library/name.h"

static _Alignas(16) uint8_t svc_mem[0x80], cfg_mem[0x278], flow_mem[0x1010], data_mem[0x200],
    directory_mem[0x270], summary_mem[0x50], dialog_mem[0x700];
static uintptr_t service_ptr = (uintptr_t)svc_mem, config_ptr = (uintptr_t)cfg_mem,
                 flow_ptr = (uintptr_t)flow_mem, data_ptr = (uintptr_t)data_mem;
static unsigned checks, creates, launches, in_flight, simulated_occupied;

static bool lib_read(uintptr_t at, void *dst, size_t n) {
    uintptr_t give = at == IMAGE_BASE + AC_SAVE_SERVICE ? service_ptr
                     : at == IMAGE_BASE + AC_SAVE_FLOW  ? flow_ptr
                     : at == IMAGE_BASE + AC_GAME_DATA  ? data_ptr
                                                        : 0;
    if (!give)
        return inspect_data(at, dst, n);
    CHECK(n == 8);
    memcpy(dst, &give, n);
    return true;
}

static bool lib_writable(uintptr_t at, size_t n) {
    return writable(at, n) || (at == config_ptr + AC_EXT && n == sizeof(AcWide)) || n == ITEM_SIZE;
}

static void lib_copy(AcVector *v, const AcItem *src) {
    uintptr_t action;
    memcpy(&action, src->bytes + 0x130, 8);
    bool own = action == (uintptr_t)src + 0xf8;
    push(v, src);
    if (own)
        setq(v->end - ITEM_SIZE, 0x130, v->end - ITEM_SIZE + 0xf8);
}

static void *lib_set(uintptr_t at, const uint16_t *txt, uint64_t len) {
    CHECK(at == config_ptr + AC_EXT && (len == 7 || len == 6) && !in_flight && !txt[7]);
    AcWide *a = (AcWide *)at;
    memcpy(a->contents.small, txt, 16);
    a->length = len;
    return a;
}

static uint8_t lib_submit(bool load) {
    CHECK(!in_flight);
    setq(service_ptr, 0x28, ACCOUNTS);
    setq(service_ptr, load ? 0x18 : 0x10, ACCOUNTS);
    setd(flow_ptr, 0xcc4, load ? 2 : 1);
    flow_mem[0xcc8] = (uint8_t)(load ? 9 : 11);
    in_flight = 3;
    return 1;
}

static uint8_t lib_load(void) {
    checks++;
    return lib_submit(true);
}

static uint8_t lib_create(uint8_t x) {
    CHECK(!x);
    creates++;
    return lib_submit(false);
}

static void lib_clear(uintptr_t p) {
    CHECK(p == (uintptr_t)directory_mem);
    directory_mem[8] = 0;
}

static void lib_summary(void) {
    CHECK(in_flight);
}

static void lib_idle(void) {
    setq(service_ptr, 0x28, 0);
    setq(service_ptr, 0x10, 0);
    setq(service_ptr, 0x18, 0);
    setd(flow_ptr, 0xcc4, 0);
    flow_mem[0xcc8] = 0xff;
}

static uint32_t lib_created(float dt) {
    CHECK(dt == 0 && in_flight && flow_mem[0xcc8] == 11);
    if (--in_flight)
        return 1;
    lib_idle();
    return 0;
}

static void *lib_directory(uint32_t *state, uint32_t *ctx) {
    CHECK(in_flight && flow_mem[0xcc8] == 9);
    if (--in_flight) {
        state[0] = 1;
        return state;
    }
    lib_idle();
    directory_mem[8] = (uint8_t)simulated_occupied;
    ctx[1] = simulated_occupied == 3 ? 6 : 2;
    state[0] = simulated_occupied == 3 ? 3 : 2;
    return state;
}

static void lib_dispatch(uintptr_t v, AcItem *a, uint8_t confirm) {
    uintptr_t at = (uintptr_t)a;
    CHECK(v == view && confirm == 1 && !in_flight);
    CHECK(matches(at, 0xf8, IMAGE_BASE + (directory_mem[8] ? AC_STOCK_CONTINUE : AC_STOCK_NEW)));
    CHECK(matches(at, 0x100, (uintptr_t)dialog_mem) && matches(at, 0x130, at + 0xf8));
    uint32_t id;
    memcpy(&id, a->bytes + 0x10, 4);
    CHECK(id == (directory_mem[8] ? 600010u : 600012u));
    launches++;
}

static TlCard test_card(unsigned n, const char *name, const char *who) {
    TlCard card = {.id = {{(uint8_t)n}},
                   .slot = n,
                   .flags = TL_INITIALIZED | TL_STARTED,
                   .mate = {7},
                   .cycle = 1,
                   .clears = 5,
                   .when = "11 MAR 2030"};
    snprintf(card.name, sizeof card.name, "%s", name);
    snprintf(card.wing, sizeof card.wing, "%s", who);
    return card;
}

static void lib_title(bool existing) {
    core = (SquadUi){.features = AC_PROFILES | AC_LISTS};
    c = (Campaign){.library = true, .mission = -1, .peer_mission = -1, .epoch = 1};
    pilot_link =
        (WingLink){.online = true,
                   .available = true,
                   .epoch = 1,
                   .now = clock_ms,
                   .last_list = 100,
                   .count = 1,
                   .service = {.enabled = true, .lobby = true, .owner = 37, .invite = true},
                   .library = {.enabled = true, .loaded = true}};
    pilot_link.roster[0] =
        (WingFriend){.id = 73, .online = true, .playing = true, .name = "Pilot B", .opening = 879};
    pilot_link.playing = pilot_link.hosting = 1;
    screen_init(MENU_VIEW, "01_070_CommandList", title + !existing, existing ? 6 : 5);
    unsigned n = existing ? 2 : 1;
    for (unsigned i = 0; i < n; i++) {
        uintptr_t row = vec()->begin + i * ITEM_SIZE;
        setq(row, 0xf8, IMAGE_BASE + (i == n - 1 ? AC_STOCK_NEW : AC_STOCK_CONTINUE));
        setq(row, 0x100, (uintptr_t)dialog_mem);
        setq(row, 0x130, row + 0xf8);
    }
}

static void lib_repaint(void) {
    next();
    ac_menu_end();
}

static uint64_t name_key(char ch) {
    const char *at = strchr(campaign_keys, ch);
    CHECK(at);
    return UINT64_C(1) << (at - campaign_keys);
}

static void type_text(CampaignUi *draft, const char *text) {
    for (unsigned i = 0; text[i]; i++) {
        campaign_name_input(draft, name_key(text[i]), clock_ms);
        campaign_name_input(draft, 0, clock_ms);
    }
}

static void library_name_test(void) {
    CampaignUi draft = {.suggested = true, .name = "RAVENS"};
    campaign_name_input(&draft, name_key('E'), 1);
    campaign_name_input(&draft, name_key('E'), 2);
    CHECK(!strcmp(draft.name, "RAVENS") && draft.suggested);
    campaign_name_input(&draft, 0, 3);
    type_text(&draft, "  BLUE SKY-2");
    CHECK(!strcmp(draft.name, "BLUE SKY-2") && tl_name(draft.name));
    campaign_name_input(&draft, name_key('\b'), 10);
    campaign_name_input(&draft, name_key('\b'), 340);
    CHECK(!strcmp(draft.name, "BLUE SKY-"));
    campaign_name_input(&draft, name_key('\b'), 400);
    CHECK(!strcmp(draft.name, "BLUE SKY"));
    campaign_name_input(&draft, 0, 401);
    type_text(&draft, "1234567890");
    CHECK(!strcmp(draft.name, "BLUE SKY12345678") && tl_name(draft.name));
    type_text(&draft, "\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b\b");
    CHECK(!draft.name[0] && !tl_name(draft.name));
}

static void library_load_test(void) {
    lib_title(true);
    TlLibrary *v = &pilot_link.library;
    TlResponse *r = &v->shelf;
    r->count = r->total = 2;
    r->selected = r->cards[0] = test_card(95, "RAVENS", "Pilot B");
    r->last = r->selected.id;
    r->cards[1] = test_card(44, "NIGHT SKY", "Alyssa");
    next();
    CHECK(position("JOIN NEW CAMPAIGN") == 3);
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    CHECK(rows(vec()) == 4 && position("RAVENS: Pilot B") == 0);
    click("NIGHT SKY: Alyssa");
    TlFlight *f = &v->flight;
    CHECK(core.campaigns.page == LIB_WAIT && v->waiting && f->mode == TL_RESUME);
    CHECK(f->card.slot == 44 && point_equal(f->mine.id, r->cards[1].id) && !f->solo && !f->as_lead
          && !f->job.ticket && !f->mine.armed && !core.frame.profile.ticket);
    CHECK(rows(vec()) == 3 && position("NIGHT SKY") == 0 && position("LOADING CAMPAIGN") == 1
          && position("CANCEL") == 2);
    click("CANCEL");
    CHECK(v->cancel && !v->waiting && core.campaigns.page == LIB_SHELF);
    /* The real worker releases the slot and refreshes the list. */
    *f = (TlFlight){0};
    v->cancel = false;
    next();
    CHECK(word(LIST_FOCUS) == position("NIGHT SKY: Alyssa"));
    click("BACK");
    next();
    click("CONTINUE: RAVENS");
    CHECK(f->mode == TL_RESUME && v->waiting && f->card.slot == 95 && !f->mine.armed);
    CHECK(position("LOADING CAMPAIGN") == 1);
    f->registered = true; /* No verified garage: still require a joint launch. */
    next();
    CHECK(position("WAITING FOR Pilot B") == 1);
    /* If both pilots choose different runs there is no automatic switch,
       and the remedy leads straight back to the campaign list. */
    pilot_link.now = clock_ms;
    f->exposed = clock_ms;
    f->remote.id = r->cards[1].id;
    next();
    CHECK(position("YOU: RAVENS") == 0 && position("WINGMATE: NIGHT SKY") == 2);
    CHECK(!core.frame.profile.ticket && f->card.slot == 95);
    click("CHANGE CAMPAIGN");
    CHECK(v->cancel && !v->waiting && core.campaigns.page == LIB_SHELF);
    end();

    lib_title(true);
    r->count = r->total = 1;
    r->cards[0] = test_card(31, "FLIGHT", "Pilot B");
    r->cards[0].flags |= TL_MISSING;
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("FLIGHT: MISSING SAVE");
    CHECK(position("LOCAL SAVE MISSING") == 1 && !v->flight.mode && !core.frame.profile.ticket);
    click("BACK");
    CHECK(core.campaigns.page == LIB_SHELF);
    end();

    lib_title(true);
    next();
    click("NEW CAMPAIGN");
    click("CREATE CAMPAIGN"); /* Controller: the suggestion needs no editing step. */
    CHECK(v->flight.mode == TL_NEW && !strcmp(v->flight.mine.name, "RAVENS"));
    CHECK(!v->flight.job.ticket && !v->flight.registered);
    end();
}

static void library_gameplay_test(unsigned target) {
    lib_title(true);
    TlLibrary *v = &pilot_link.library;
    TlResponse *shelf = &v->shelf;
    shelf->flags = (6u << TL_INSTALLED_SHIFT) | TL_CAN_COPY;
    shelf->total = shelf->count = 1;
    shelf->cards[0] = test_card(41, "ORIGINAL DUO", "Wing");
    shelf->cards[0].flags |= TL_CAN_COPY;
    CHECK(tl_catalog(shelf));
    next();
    click("NEW CAMPAIGN");
    CHECK(rows(vec()) == 4 && position("CREATE CAMPAIGN") == 2);
    click("GAMEPLAY: ORIGINAL");
    click(target == TD_ARMOURY ? "RUBICON'S INFERNO" : "AC6 ARMOURY");
    click("START: FRESH");
    CHECK(v->fetching_sources && !v->management.op && !v->flight.mode);
    v->sources = *shelf;
    v->fetching_sources = false;
    next();
    click("COPY: ORIGINAL DUO");
    CHECK(core.campaigns.page == LIB_DRAFT
          && point_equal(core.campaigns.source.id, shelf->cards[0].id));
    click("CREATE CAMPAIGN");
    CHECK(core.campaigns.page == LIB_SWITCH && !v->management.op);
    click("BACK");
    click(target == TD_ARMOURY ? "GAMEPLAY: RUBICON'S INFERNO" : "GAMEPLAY: AC6 ARMOURY");
    click(td_gameplay_name(target));
    CHECK(point_empty(core.campaigns.source.id));
    click("START: FRESH");
    v->fetching_sources = false;
    next();
    click("COPY: ORIGINAL DUO");
    CHECK(position("KEEPS STORY AND AC PROGRESS") == 3);
    click("COPY: ORIGINAL DUO");
    v->fetching_sources = false;
    next();
    click("FRESH START");
    CHECK(point_empty(core.campaigns.source.id) && position("START: FRESH") == 2);
    click("START: FRESH");
    v->fetching_sources = false;
    next();
    click("COPY: ORIGINAL DUO");
    click("CREATE CAMPAIGN");
    CHECK(position("ORIGINAL CAMPAIGN WILL BE KEPT") == 2);
    click("RESTART GAME");
    CHECK(v->management.op == TL_SWITCH && v->management.page == target
          && v->management.mission == TL_CREATE_AGAIN
          && point_equal(v->management.id, shelf->cards[0].id) && !v->flight.mode
          && !core.frame.profile.ticket);
    end();
}

static void library_manage_test(void) {
    lib_title(false);
    TlLibrary *v = &pilot_link.library;
    TlResponse *r = &v->shelf;
    r->count = r->total = 1;
    r->cards[0] = test_card(32, "ECHO", "Pilot B");
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("MANAGE CAMPAIGNS");
    CHECK(core.campaigns.page == LIB_OPTIONS && !v->flight.mode);
    click("LOAD EARLIER SAVE");
    CHECK(v->flight.mode == TL_RESUME && v->flight.mine.recover && !v->flight.mine.armed);
    end();

    lib_title(true);
    r->count = r->total = 1;
    r->cards[0] = test_card(33, "UNFINISHED", "Pilot B");
    r->cards[0].flags = TL_UNFINISHED;
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("MANAGE CAMPAIGNS");
    CHECK(rows(vec()) == 4 && position("DELETE CAMPAIGN") == 2);
    click("REOPEN FOR ORIGINAL PILOT");
    CHECK(v->flight.mode == TL_NEW && point_equal(v->flight.mine.id, r->cards[0].id)
          && !v->flight.registered);
    end();

    lib_title(true);
    r->count = TL_PAGE;
    r->total = 3 * TL_PAGE;
    r->flags = TL_LEGACY;
    for (unsigned i = 0; i < TL_PAGE; ++i) {
        r->cards[i] = test_card(i + 1, "RAVENS", "Pilot B");
        r->cards[i].flags |= TL_REPEATED;
    }
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    CHECK(rows(vec()) == AC_ROWS && position("BACK") == AC_ROWS - 1);
    click("NEXT PAGE");
    CHECK(v->refresh && v->page == 1);
    r->page = 1;
    v->refresh = false;
    next();
    CHECK(rows(vec()) == AC_ROWS && position("PREVIOUS PAGE") < position("BACK"));
    click("MANAGE CAMPAIGNS");
    CHECK(rows(vec()) == AC_ROWS && position("MANAGE CAMPAIGNS") == 0);
    click("RAVENS (SKY-032): Pilot B");
    CHECK(!v->flight.mode && core.campaigns.card.slot == 2);
    click("BACK");
    CHECK(word(LIST_FOCUS) == position("RAVENS (SKY-032): Pilot B"));
    click("RAVENS (SKY-032): Pilot B");
    click("HOST SESSION");
    CHECK(v->flight.mode == TL_RESUME && v->flight.as_lead && v->flight.card.slot == 2);
    end();
}

static void library_edit_test(void) {
    lib_title(true);
    TlLibrary *v = &pilot_link.library;
    TlResponse *r = &v->shelf;
    r->count = r->total = 1;
    r->cards[0] = test_card(32, "ECHO", "Pilot B");
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("MANAGE CAMPAIGNS");
    click("RENAME CAMPAIGN");
    CHECK(position("LOCAL NAME: ECHO_") == 0);
    click("BACK");
    CHECK(core.campaigns.page == LIB_OPTIONS && !v->management.op);
    click("RENAME CAMPAIGN");
    campaign_name_input(&core.campaigns, 0, clock_ms);
    type_text(&core.campaigns, "RAVENS");
    click("SAVE NAME");
    CHECK(v->management.op == TL_RENAME && point_equal(v->management.id, r->cards[0].id)
          && !strcmp(v->management.name, "RAVENS") && !v->flight.mode && v->refresh);
    CHECK(position("SAVING NAME") == 0 && !strcmp(r->cards[0].name, "ECHO"));
    /* The launcher, not the open title page, owns the next catalogue. */
    v->management = (TlRequest){0};
    v->refresh = false;
    r->cards[0] = test_card(32, "RAVENS", "Pilot B");
    next();
    CHECK(word(LIST_FOCUS) == position("RAVENS: Pilot B"));
    click("MANAGE CAMPAIGNS");
    click("DELETE CAMPAIGN");
    CHECK(position("RAVENS: Pilot B") == 1 && word(LIST_FOCUS) == position("CANCEL"));
    click("CANCEL");
    CHECK(core.campaigns.page == LIB_OPTIONS && !v->management.op);
    /* An old review may not delete another run that replaced this row. */
    click("DELETE CAMPAIGN");
    r->cards[0].id.b[3] = 1;
    click("DELETE");
    CHECK(!v->management.op && position("COULD NOT UPDATE CAMPAIGN") == 0);
    click("BACK");
    CHECK(v->refresh);
    v->refresh = false;
    next();
    click("MANAGE CAMPAIGNS");
    click("DELETE CAMPAIGN");
    click("DELETE");
    CHECK(v->management.op == TL_DELETE && point_equal(v->management.id, r->cards[0].id)
          && !v->flight.mode && v->refresh && position("DELETING CAMPAIGN") == 0);
    v->management = (TlRequest){0};
    v->refresh = false;
    *r = (TlResponse){0};
    next();
    CHECK(position("NO SAVED CAMPAIGNS") == 0 && word(LIST_FOCUS) == position("BACK"));
    end();
}

static void library_ui_test(void) {
    library_title = true;
    game.read = lib_read;
    game.writable = lib_writable;
    game.push = lib_copy;
    profile_api = (AcProfileApi){.assign = lib_set,
                                 .create = lib_create,
                                 .clear_directory = lib_clear,
                                 .clear_summary = lib_summary,
                                 .created = lib_created,
                                 .load = lib_load,
                                 .directory = lib_directory,
                                 .dispatch = lib_dispatch};
    setq(service_ptr, 0, config_ptr);
    setq(service_ptr, 8, config_ptr);
    setq(data_ptr, 0xb8, (uintptr_t)directory_mem);
    setq(data_ptr, 0xb0, (uintptr_t)summary_mem);
    setq((uintptr_t)dialog_mem, 0, IMAGE_BASE + AC_OWNER_TITLE);
    setd(flow_ptr, 0xcbc, UINT32_MAX);
    AcWide *pre = (AcWide *)(cfg_mem + 8), *suf = (AcWide *)(cfg_mem + AC_EXT);
    *pre = (AcWide){
        .allocator = ACCOUNTS, .capacity = 7, .length = 3, .contents.small = {'A', 'C', '6', 0}};
    *suf = (AcWide){.allocator = ACCOUNTS,
                    .capacity = 7,
                    .length = 4,
                    .contents.small = {'.', 's', 'l', '2', 0}};
    lib_title(false);
    CHECK(gesture(view, false)); /* before mount: never a raw New Game */
    next();
    CHECK(rows(vec()) == 6 && position("NEW CAMPAIGN") == 0);
    click("NEW CAMPAIGN");
    CHECK(rows(vec()) == 3 && position("NAME: RAVENS_") == 0
          && word(LIST_FOCUS) == position("CREATE CAMPAIGN"));
    CampaignUi *draft = &core.campaigns;
    campaign_name_input(draft, 0, clock_ms);
    type_text(draft, "B");
    next();
    CHECK(position("NAME: B_") == 0);
    draft->keys.typing = true;
    click("CREATE CAMPAIGN"); /* Space bound to native Confirm. */
    CHECK(!pilot_link.library.flight.mode && draft->page == LIB_DRAFT);
    draft->keys.typing = false;
    press("CREATE CAMPAIGN");
    type_text(draft, "I "); /* Last letter and Enter in the same sample. */
    CHECK(!process());
    TlLibrary *v = &pilot_link.library;
    CHECK(v->flight.mode == TL_NEW && !strcmp(v->flight.mine.name, "BI") && !v->flight.job.ticket);
    TsSession *ts = &pilot_link.service.session;
    CHECK(ts_host(ts, (TsPilot){.id = 37, .name = "Me"}, 2, 100, clock_ms));
    next();
    CHECK(core.menu.page == WING_HOSTING);
    CHECK(ts_consider(ts, (TsPilot){.id = 73, .name = "Pilot B"}, 100, 98, clock_ms) == TS_PENDING);
    pilot_link.now = clock_ms;
    next();
    CHECK(core.menu.page == WING_REVIEW);
    click("ACCEPT");
    CHECK(action_of(TS_ACCEPT).peer == 73);
    end();
    lib_title(true);
    next();
    click("JOIN CAMPAIGN");
    action_of(TS_BROWSE);
    click("Pilot B");
    CHECK(action_of(TS_REQUEST).token == 879);
    TlFlight *a = &v->flight;
    pilot_link.peer = pilot_link.roster[0];
    a->room = 55;
    a->mate = 73;
    TlSignal other = {.magic = TL_SIGNAL,
                      .content = td_content_stamp(),
                      .id = {{3}},
                      .mode = TL_NEW,
                      .name = "TWO",
                      .flags = TL_YES};
    CHECK(tl_receive(a, 55, 73, &other, sizeof other, clock_ms));
    next();
    CHECK(!a->reviewed);
    CHECK(rows(vec()) == 4 && position("TWO") == 0 && position("HOST: Pilot B") == 1);
    click("JOIN THIS CAMPAIGN");
    CHECK(a->reviewed && tl_same(&a->mine, &other));
    a->registered = a->prepared = true;
    a->card = test_card(42, "TWO", "Pilot B");
    a->card.flags = TL_EMPTY;
    a->job = (AcActivation){1, 42, AC_CREATE};
    setd(flow_ptr, 0xcbc, 0);
    for (unsigned j = 0; j < 4; j++)
        lib_repaint();
    CHECK(!creates && !launches && equal16(suf->contents.small, ".sl2"));
    setd(flow_ptr, 0xcbc, UINT32_MAX);
    for (unsigned j = 0; j < 6; j++)
        lib_repaint();
    CHECK(creates == 1 && !checks && !launches && equal16(suf->contents.small, ".tc0042"));
    CHECK(v->activated == ac_result(1, AC_VACANT));
    a->job.action = AC_PROCEED;
    lib_repaint();
    CHECK(!launches); /* no pair */
    c.linked = true;
    c.room = a->room;
    a->verified = true;
    a->mine.flags = a->theirs.flags = TL_READY | TL_RECORDED | TL_YES | TL_PAIRED;
    for (unsigned j = 0; j < 4; j++)
        lib_repaint();
    CHECK(launches == 1 && v->activated == ac_result(1, AC_SENT));
    end();
    /* After returning, use the existing dedicated title file, not the
       most recently played slot. Refuse a late ticket or a live writer. */
    CHECK(!profile_foyer((uintptr_t)dialog_mem, 2));
    CHECK(!profile_foyer(view, 1));
    setd(flow_ptr, 0xcbc, 0);
    CHECK(!profile_foyer((uintptr_t)dialog_mem, 1) && equal16(suf->contents.small, ".tc0042"));
    setd(flow_ptr, 0xcbc, UINT32_MAX);
    CHECK(profile_foyer((uintptr_t)dialog_mem, 1) && equal16(suf->contents.small, ".tmenu"));
    CHECK(!profile_foyer((uintptr_t)dialog_mem, 1));
    library_name_test();
    library_load_test();
    library_gameplay_test(TD_ARMOURY);
    library_gameplay_test(TD_INFERNO);
    library_manage_test();
    library_edit_test();
    /* An empty foyer now loads a previously named campaign. AC6 didn't
       offer Continue at boot. Keep the stock New Game closure untouched. */
    lib_title(false);
    TlResponse *r = &v->shelf;
    r->count = r->total = 2;
    r->selected = r->cards[0] = test_card(95, "RAVENS", "Pilot B");
    r->last = r->selected.id;
    r->cards[1] = test_card(44, "NIGHT SKY", "Alyssa");
    next();
    CHECK(rows(vec()) == 8 && position("CONTINUE: RAVENS") == 0 && position("LOAD CAMPAIGN") == 1);
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("NIGHT SKY: Alyssa");
    CHECK(!a->solo && a->card.slot == 44 && point_equal(r->last, r->cards[0].id));
    a->solo = true; /* Launcher confirmed a garage on this selection. */
    a->prepared = a->registered = true;
    next();
    CHECK(position("OPENING GARAGE") == 1);
    a->job = (AcActivation){2, 44, AC_CHECK};
    simulated_occupied = 1;
    for (unsigned j = 0; j < 6; j++)
        lib_repaint();
    CHECK(creates == 1 && checks == 1 && launches == 1 && equal16(suf->contents.small, ".tc0044"));
    CHECK(v->activated == ac_result(2, AC_OCCUPIED));
    a->job.action = AC_PROCEED;
    for (unsigned j = 0; j < 4; j++)
        lib_repaint();
    CHECK(launches == 2 && matches(lookup(view)->stock.begin, 0xf8, IMAGE_BASE + AC_STOCK_NEW));
    a->job = (AcActivation){3, 95, AC_CHECK};
    simulated_occupied = 3;
    for (unsigned j = 0; j < 6; j++)
        lib_repaint();
    CHECK(v->activated == ac_result(3, AC_INVALID_PROFILE));
    a->job.action = AC_PROCEED;
    lib_repaint();
    CHECK(launches == 2);
    end();
    lib_title(true);
    r = &v->shelf;
    r->total = r->count = 1;
    r->cards[0] = test_card(45, "DAWN", "Pilot B");
    r->cards[0].flags |= TL_FOREIGN;
    r->cards[0].clears = r->cards[0].cycle = 0;
    CHECK(tl_catalog(r));
    next();
    click("LOAD CAMPAIGN");
    v->refresh = false;
    next();
    click("DAWN: OTHER CONTENT");
    CHECK(position("REQUIRES DIFFERENT CONTENT") == 1 && position("BACK") == 2);
    CHECK(!v->flight.mode && launches == 2);
    end();
    lib_title(true);
    v->selection = (TDSelection){.status = TDP_SAVE_CONFLICT};
    next();
    click("WRONG SAVE SELECTED");
    CHECK(position("USE A DEDICATED CO-OP PROFILE") >= 0 && !v->flight.mode && launches == 2);
    end();
    lib_title(true);
    v->selection = (TDSelection){.status = TDP_MISSING_RULES};
    next();
    click("UNSUPPORTED MOD SET");
    CHECK(position("TRY A VANILLA CO-OP PROFILE") >= 0 && !v->flight.mode && launches == 2);
    end();
    lib_title(true);
    v->selection = (TDSelection){.status = TDP_UNAVAILABLE};
    next();
    click("ACTIVE MODS UNVERIFIED");
    CHECK(position("NO ACTIVE MOD DATA FROM LOADER") >= 0 && !v->flight.mode && launches == 2);
    end();
    lib_title(true);
    v->selection = (TDSelection){.status = TDP_VERSION};
    next();
    click("UNSUPPORTED BUILD");
    CHECK(position("CHECK AC6 AND TANDEM VERSIONS") >= 0 && !v->flight.mode && launches == 2);
    end();
    lib_title(true);
    v->loaded = false;
    v->error = TL_UNAVAILABLE;
    next();
    click("CAMPAIGN SERVICE UNAVAILABLE");
    CHECK(position("CHECK YOUR TANDEM INSTALLATION") >= 0 && !v->flight.mode && launches == 2);
    end();
    puts("Library UI: direct load, crossed choices, management, typing, guest consent, writer "
         "veto, distinct slots, one-shot dispatch and failed reload refused.");
}
