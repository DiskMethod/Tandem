/* Native command lists use real session values, not simulated key presses
   on a desktop. A stale grant, vanished applicant, or remapped row must
   not turn one pilot's approval into another's. */
static TsIntent action_of(unsigned op) {
    TsIntent a = pilot_link.service.intent;
    CHECK(a.op == op);
    pilot_link.service.intent = (TsIntent){0};
    return a;
}

static void published_campaigns(unsigned n) {
    pilot_link.hosting = n;
    for (unsigned i = 0; i < pilot_link.count; i++)
        pilot_link.roster[i].opening = i < n ? 2000 + i : 0;
}

static void native_sessions(void) {
    c = (Campaign){.mission = -1, .peer_mission = -1, .epoch = 1};
    pilot_link = (WingLink){
        .online = true,
        .available = true,
        .epoch = 1,
        .now = clock_ms,
        .last_list = 100,
        .count = 17,
        .playing = 13,
        .service = {.enabled = true, .lobby = true, .owner = 88, .overlay = true, .invite = true}};
    TsService *v = &pilot_link.service;
    TsSession *s = &v->session;
    for (unsigned j = 0; j < pilot_link.count; j++) {
        WingFriend *p = pilot_link.roster + j;
        p->id = j + 300;
        p->online = j <= 14;
        p->playing = j < 13;
        snprintf(p->name, sizeof p->name, "Raven %u", j);
    }
    TsPilot me = {.id = 88, .name = "Leader"}, other = {.id = 73, .name = "Visitor"};
    screen_init(MENU_VIEW, "01_070_CommandList", title, 6);
    next();
    click("CO-OP");
    CHECK(rows(vec()) == 3);
    click("JOIN CAMPAIGN");
    action_of(TS_BROWSE);
    next();
    CHECK(position("NO OPEN CAMPAIGNS") == 0 && position("REFRESH") == 1 && rows(vec()) == 3);
    click("REFRESH");
    action_of(TS_BROWSE);
    CHECK(!pilot_link.peer.id);
    published_campaigns(13);
    next();
    CHECK(rows(vec()) == 8 && word(LIST_FOCUS) == position("REFRESH"));
    setd(view, LIST_FOCUS, position("BACK"));
    published_campaigns(0);
    next();
    CHECK(word(LIST_FOCUS) == position("BACK"));
    published_campaigns(13);
    next();
    CHECK(word(LIST_FOCUS) == position("BACK"));
    click("BACK");
    click("JOIN CAMPAIGN");
    action_of(TS_BROWSE);
    CHECK(word(LIST_FOCUS) == position("Raven 0"));
    click("NEXT PAGE");
    CHECK(rows(vec()) == AC_ROWS && position("Raven 4") == 1);
    click("NEXT PAGE");
    click("NEXT PAGE");
    CHECK(position("Raven 12") == 1);
    click("PREVIOUS PAGE");
    click("PREVIOUS PAGE");
    click("PREVIOUS PAGE");
    setd(view, LIST_FOCUS, position("Raven 1"));
    WingFriend swap = pilot_link.roster[1];
    pilot_link.roster[1] = pilot_link.roster[3];
    pilot_link.roster[3] = swap;
    next();
    CHECK(word(LIST_FOCUS) == position("Raven 1"));
    published_campaigns(1);
    next();
    CHECK(word(LIST_FOCUS) == position("BACK"));
    /* Clicking the same name after this pilot creates a new session
       must not deliver the stale selection to the new campaign. */
    press("Raven 0");
    unsigned stale = core.rejected;
    pilot_link.roster[0].opening++;
    CHECK(!process() && !v->intent.op && core.rejected == stale + 1);
    click("Raven 0");
    TsIntent join = action_of(TS_REQUEST);
    CHECK(join.token == 2001 && join.peer == 300);
    CHECK(ts_join(s, (TsPilot){.id = join.peer, .name = "Raven 0"}, 88, join.token, 100, clock_ms));
    next();
    CHECK(position("REQUESTING TO JOIN...") == 0 && position("Raven 0") == 1);
    s->joining.heard = clock_ms;
    next();
    CHECK(position("WAITING FOR APPROVAL") == 0);
    click("CANCEL REQUEST");
    TsIntent abort = action_of(TS_CANCEL);
    CHECK(abort.peer == 300 && abort.token == 100);
    s->joining = (TsApplication){0};
    next();
    click("BACK");
    CHECK(word(LIST_FOCUS) == position("JOIN CAMPAIGN"));
    click("HOST CAMPAIGN");
    action_of(TS_CREATE);
    CHECK(ts_host(s, me, 2, 51, clock_ms));
    v->posted = 51;
    v->heartbeat = pilot_link.now;
    next();
    CHECK(position("HOSTING CAMPAIGN") == 0 && rows(vec()) == 5
          && position("WAITING FOR PILOT...") == 1
          && word(LIST_FOCUS) == position("INVITE FRIEND"));
    click("INVITE FRIEND");
    CHECK(action_of(TS_INVITE).token == 51);
    click("BACK");
    CHECK(!core.owner && !v->intent.op && s->room.id == 51);
    next();
    click("CO-OP");
    CHECK(ts_consider(s, other, 51, 121, clock_ms) == TS_PENDING);
    next();
    CHECK(position("JOIN REQUEST") == 0 && position("Visitor") == 1
          && word(LIST_FOCUS) == position("DECLINE"));
    press("ACCEPT");
    stale = core.rejected;
    ts_forget_request(s, clock_ms);
    CHECK(ts_consider(s, other, 51, 122, clock_ms) == TS_PENDING);
    CHECK(!process() && core.rejected == stale + 1 && !v->intent.op);
    click("DECLINE");
    TsIntent refuse = action_of(TS_DECLINE);
    CHECK(refuse.peer == other.id && refuse.token == 122);
    ts_forget_request(s, clock_ms);
    v->overlay = false;
    next();
    click("INVITE FRIEND");
    CHECK(core.menu.page == WING_INVITE && position("SHOW ALL FRIENDS") > 0);
    CHECK(position("PLAYING AC6: 1 OF 4") == 0 && position("Raven 0") == 1);
    click("SHOW ALL FRIENDS");
    click("NEXT PAGE");
    click("NEXT PAGE");
    CHECK(rows(vec()) == AC_ROWS && position("Raven 10: AC6") == 1);
    click("Raven 14");
    CHECK(word(LIST_FOCUS) == position("BACK") && !v->intent.op);
    click("SEND INVITE");
    TsIntent offer = action_of(TS_SEND_INVITE);
    CHECK(offer.peer == 314 && offer.token == 51 && s->room.count == 1);
    ts_notice(v, TS_SENT, pilot_link.now);
    next();
    CHECK(position("INVITATION SENT") == 1);
    ts_notice(v, TS_INVITE_ERROR, pilot_link.now);
    next();
    CHECK(position("INVITATION FAILED") == 1);
    v->notice = TS_IDLE;
    next();
    click("CLOSE SESSION");
    CHECK(action_of(TS_CLOSE).token == 51);
    *s = (TsSession){0};
    next();
    CHECK(position("HOST CAMPAIGN") == 0);
    CHECK(ts_host(s, me, 2, 70, clock_ms));
    CHECK(ts_consider(s, other, 70, 123, clock_ms) == TS_PENDING);
    next();
    click("ACCEPT");
    TsIntent consent = action_of(TS_ACCEPT);
    CHECK(consent.peer == other.id && consent.token == 123);
    CHECK(ts_accept(s, consent.peer, consent.token, 551, clock_ms));
    pilot_link.peer = (WingFriend){.id = 73, .name = "Visitor"};
    next();
    CHECK(!core.owner);
    next();
    click("CO-OP");
    CHECK(position("PAIRING...") == 0);
    click("BACK");
    next();
    c.linked = true;
    c.room = 32;
    pilot_link.flow = (TcFlow){.accepted = true, .room = 32, .host = true};
    next();
    CHECK(!core.owner);
    next();
    click("CO-OP");
    CHECK(position("HOST: YOU") == 1 && position("PILOT: Visitor") == 2);
    click("BACK");
    end();
    c = (Campaign){.mission = -1};
    pilot_link = (WingLink){0};
    puts("Friends: complete native session lifecycle, open listings only, focus by pilot, stale "
         "room and request, private Steam invitation confirmation.");
}
