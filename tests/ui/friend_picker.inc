/* Synthetic identities only. Exercise every visible menu path, not
   just a direct call to the transport with a large array index. */
static WingFriend more[TC_FRIEND_LIMIT - TC_FRIENDS];
static uint16_t by_name[TC_FRIEND_LIMIT];
static unsigned visits, deepest, seen[TC_FRIEND_LIMIT];

static WingFriend *at_slot(unsigned i) {
    return i < TC_FRIENDS ? l.roster + i : more + (i - TC_FRIENDS);
}

static void make_roster(unsigned total, unsigned playing, bool pin) {
    CHECK(playing <= total && total <= TC_FRIEND_LIMIT);
    menu = (CoMenu){0};
    l = (WingLink){.available = true,
                   .online = true,
                   .last_list = 100,
                   .count = total,
                   .playing = playing,
                   .overflow = more,
                   .by_name = by_name};
    /* Alphabetical positions and raw Steam indexes intentionally differ. */
    for (unsigned i = 0; i < total; i++) {
        unsigned j = total - 1 - i;
        by_name[i] = (uint16_t)j;
        WingFriend *f = at_slot(j);
        *f = (WingFriend){
            .id = 10000 + j, .playing = j < playing, .online = j < playing || j % 4 == 2};
        snprintf(f->name, sizeof f->name, "Friend %04u", i);
    }
    if (pin && total)
        l.previous = at_slot(by_name[0])->id;
    menu_page(&menu, WING_JOIN);
    draw();
}

static void all_routes(unsigned depth) {
    CHECK(menu.friends.all && depth == menu.friends.depth && depth <= 4 && !menu.offset);
    if (depth > deepest)
        deepest = depth;
    unsigned pages = panel.friend_pages;
    CHECK(pages <= 5 && (pages || !l.count));
    for (unsigned n = 0; n < pages; n++) {
        unsigned rows = panel.rows;
        CHECK(rows >= 2 && rows <= CO_ROWS && panel.friend_page == n + 1
              && !strcmp(panel.label[rows - 1], "Back"));
        for (unsigned i = 0; i + 1 < rows; i++) {
            MenuChoice a = menu.choice[i];
            CHECK(a.op == CHOICE_NAMES || a.op == CHOICE_PICK);
            if (a.op == CHOICE_NAMES) {
                CHECK(pages == 1);
                press(NAV_FIRST << i);
                all_routes(depth + 1);
                if (i % 2)
                    press(NAV_BACK);
                else
                    pick("Back");
                CHECK(menu.friends.depth == depth && menu.friends.all && panel.selected == i
                      && menu.choice[i].identity == a.identity);
            } else {
                CHECK(a.arg < l.count && a.identity == 10000 + a.arg && !seen[a.arg]);
                CHECK(a.arg == by_name[visits]);
                CHECK(!strcmp(panel.label[i], at_slot(a.arg)->name));
                if (l.previous == a.identity)
                    CHECK(!visits && strstr(panel.detail[i], "Last wingman"));
                seen[a.arg]++;
                visits++;
            }
        }
        if (n + 1 < pages)
            press(NAV_NEXT);
    }
}

static void check_picker(void) {
    c = (Campaign){.now = 40000};
    make_roster(0, 0, false);
    l.scanning = true;
    l.last_list = 0;
    draw();
    CHECK(panel.rows == 1 && strstr(panel.summary, "Checking"));
    l.last_list = 100;
    l.scanning = false;
    draw();
    CHECK(panel.rows == 2 && !panel.pages && !strcmp(panel.summary, "No friends in AC6"));
    pick("Show all friends");
    CHECK(panel.rows == 1 && !strcmp(panel.summary, "No Steam friends listed"));
    press(NAV_BACK);
    CHECK(!menu.friends.all && menu.page == WING_JOIN);
    l.online = false;
    draw();
    CHECK(panel.rows == 1 && !strcmp(panel.summary, "Steam offline"));
    make_roster(8192, 0, true);
    pick("Show all friends");
    CHECK(menu.choice[0].arg == 8191);
    press(NAV_FIRST);
    CHECK(l.peer.id == 18191 && !l.flow.host);
    make_roster(420, 2, false);
    CHECK(panel.rows == 4 && !panel.pages && menu.choice[1].arg == 1);
    l.playing = 1;
    l.roster[1].playing = false;
    press(NAV_FIRST << 1);
    CHECK(!l.peer.id && panel.rows == 3); /* same ID, now hidden */
    l.playing = 2;
    l.roster[1].playing = true;
    draw();
    press(NAV_DOWN);
    CHECK(panel.selected == 1);
    WingFriend tmp = l.roster[1];
    l.roster[1] = l.roster[0];
    l.roster[0] = tmp;
    draw();
    CHECK(!panel.selected && menu.choice[0].identity == tmp.id);
    press(NAV_ACCEPT);
    CHECK(l.peer.id == tmp.id);
    unsigned sizes[] = {1,  2,   4,   5,   6,   10,  11,   24,   25,  26,
                        27, 125, 128, 129, 501, 626, 1499, 3126, 8192};
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; k++) {
        for (unsigned pin = 0; pin <= 1; pin++) {
            unsigned n = sizes[k];
            make_roster(n, 0, pin != 0);
            CHECK(panel.rows == 2 && panel.selected == 0
                  && menu.choice[0].op == CHOICE_ALL_FRIENDS);
            visits = 0;
            memset(seen, 0, sizeof seen);
            pick("Show all friends");
            all_routes(0);
            CHECK(visits == n && !l.peer.id);
            press(NAV_BACK);
            CHECK(!menu.friends.all && menu.page == WING_JOIN);
            make_roster(n, n, false);
            unsigned walked = 0, npages = panel.friend_pages;
            for (unsigned page = 0; page < npages; page++) {
                CHECK(panel.rows >= 3 && panel.rows <= CO_ROWS);
                CHECK(menu.choice[panel.rows - 2].op == CHOICE_ALL_FRIENDS);
                for (unsigned i = 0; i + 2 < panel.rows; i++) {
                    CHECK(menu.choice[i].op == CHOICE_PICK && menu.choice[i].arg == walked);
                    walked++;
                }
                if (page + 1 < npages)
                    press(NAV_NEXT);
            }
            CHECK(walked == n);
            unsigned before = menu.offset;
            pick("Show all friends");
            press(NAV_BACK);
            CHECK(menu.offset == before && menu.choice[panel.selected].op == CHOICE_ALL_FRIENDS);
        }
    }
    CHECK(deepest == 4);
    make_roster(8192, 4, true);
    pick("Show all friends");
    for (unsigned i = 0; i < 4; i++)
        press(NAV_FIRST << ((i == 0) ? 5 : 4));
    CHECK(menu.friends.depth == 4);
    l.count = 3;
    l.playing = 0;
    l.previous = 0;
    l.by_name = NULL;
    for (unsigned i = 0; i < 3; i++)
        l.roster[i].playing = false;
    draw();
    CHECK(menu.friends.all && !menu.friends.depth && !menu.offset && panel.rows == 4);
    press(NAV_BACK);
    CHECK(!menu.friends.all && panel.rows == 2);
    /* Large, clipped multibyte boundaries must not swallow a range. */
    make_roster(700, 0, false);
    for (unsigned i = 0; i < l.count; i++)
        memset(at_slot(i)->name, 0x80, 95);
    pick("Show all friends");
    CHECK(panel.rows == 6);
    c = (Campaign){0};
    l = (WingLink){0};
    menu = (CoMenu){0};
    panel = (WingPanel){0};
    puts("Friends: filtered and all, 19 sizes to 8192, pinned or not, four range levels, all "
         "indexes once, stale and hidden status.");
}
