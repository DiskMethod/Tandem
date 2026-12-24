/* An expired partner session must not survive a visit to Arena. Also cover solo visits with and
 * without a pending invitation. */
static void personal_hud(void) {
    unsigned checks = 0;
    for (unsigned i = 0; i < 25; i++)
        for (unsigned state = 0; state < 5; state++)
            for (unsigned pad = 0; pad < 2; pad++) {
                CoMenu m = {0};
                WingPanel v = {0};
                WingLink link = {.available = true, .online = state != 3};
                Campaign q = {.now = 450000,
                              .epoch = 22,
                              .world = true,
                              .linked = state == 1,
                              .room = 8,
                              .mission = i < 16    ? 9400 + (int)i + (i >= 7)
                                         : i < 23  ? 9200 + (int)i - 16
                                         : i == 23 ? 9100
                                                   : 9407,
                              .peer_mission = 9001};
                link.flow.room = 8;
                link.flow.accepted = state && state != 4;
                link.flow.last_seen = q.linked ? q.now : q.now - 318500;
                if (state) {
                    link.peer.id = 77;
                    strcpy(link.peer.name, "Osprey");
                }
                menu_page(&m, WING_ACTIVE);
                menu_sessions(&m, &link, &q);
                CHECK(!m.page);
                for (unsigned n = 0; n < 3; n++) {
                    menu_draw(&m, &link, &q, "Wingmate is away", "Link lost",
                              n == 1 ? "Disconnected." : NULL, pad, &v);
                    CHECK(v.compact && v.hidden && !v.mark && !v.rows && !v.capacity
                          && !v.offer.stage);
                    q.now += 60000;
                    if (q.linked)
                        link.flow.last_seen = q.now;
                    menu_sessions(&m, &link, &q);
                }
                CHECK(!menu_input(&m, &link, &q, &v, NAV_OPEN));
                menu_sessions(&m, &link, &q);
                menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
                CHECK(v.page && !v.compact && !v.hidden && v.rows && strstr(v.head, "Solo"));
                if (i < 16)
                    CHECK(strstr(v.head, "Arena"));
                if (state == 2 || state == 3)
                    CHECK(strstr(v.summary, "Disconnected"));
                CHECK(!menu_input(&m, &link, &q, &v, NAV_BACK));
                menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
                CHECK(v.hidden);
                /* Load gap and a single short, current garage status. */
                q.world = false;
                q.mission = -1;
                menu_sessions(&m, &link, &q);
                q.world = true;
                q.mission = 9001;
                menu_sessions(&m, &link, &q);
                menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
                if (state > 0 && state < 4)
                    CHECK(!v.hidden && strstr(v.hint, q.linked ? "garage" : "disconnected"));
                q.now += 6000;
                if (q.linked)
                    link.flow.last_seen = q.now;
                menu_sessions(&m, &link, &q);
                menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
                CHECK(v.hidden
                      == (state != 4)); /* explicitly pending invites are not stale connections */
                checks++;
            }
    WingPanel v = {0};
    CoMenu m = {0};
    WingLink link = {.available = true, .online = true};
    Campaign q = {.now = 45000,
                  .world = true,
                  .linked = true,
                  .mission = 9001,
                  .peer_mission = 9408,
                  .room = 8};
    link.flow = (TcFlow){.accepted = true, .last_seen = q.now, .room = 8};
    link.peer.id = 77;
    strcpy(link.peer.name, "Osprey");
    for (unsigned pass = 0; pass < 2; pass++) {
        q.peer_mission = pass ? 9001 : 9408;
        menu_sessions(&m, &link, &q);
        menu_draw(&m, &link, &q, "", "", NULL, false, &v);
        CHECK(!v.hidden && strstr(v.hint, pass ? "garage" : "Arena"));
        q.now += 4000;
        link.flow.last_seen = q.now;
        menu_sessions(&m, &link, &q);
        menu_draw(&m, &link, &q, pass ? "" : "Your wingmate is playing solo.", "", NULL, false, &v);
        CHECK(v.hidden);
        if (!pass) {
            menu_input(&m, &link, &q, &v, NAV_OPEN);
            menu_draw(&m, &link, &q, "", "", NULL, false, &v);
            CHECK(strstr(v.summary, "Arena"));
            menu_input(&m, &link, &q, &v, NAV_BACK);
        }
    }
    printf("Solo HUD: %u activity/link/input combinations, quiet without hiding deliberate F2, "
           "single garage status.\n",
           checks);
}
