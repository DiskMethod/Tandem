#include "tests/ui/menu_env.h"
#include "ui/pointer.h"
#include "ui/placement.h"
#include <stdlib.h>
#define CHECK(x)                                            \
    do {                                                    \
        if (!(x)) {                                         \
            fprintf(stderr, "menu:%d: %s\n", __LINE__, #x); \
            exit(1);                                        \
        }                                                   \
    } while (0)
static Campaign c;
static WingLink l;
static CoMenu menu;
static WingPanel panel;

void cockpit_note(const char *s, unsigned ms) {
    CHECK(s && *s && ms);
}

static void draw(void) {
    menu_sessions(&menu, &l, &c);
    menu_draw(&menu, &l, &c, "", "Flight", NULL, false, &panel);
    CHECK(panel.rows <= CO_ROWS);
}

static unsigned press(unsigned mask) {
    unsigned event = menu_input(&menu, &l, &c, &panel, mask);
    draw();
    return event;
}

static unsigned pick(const char *label) {
    for (unsigned i = 0; i < panel.rows; i++)
        if (!strcmp(label, panel.label[i]))
            return press(NAV_FIRST << i);
    fprintf(stderr, "missing row %s on %s\n", label, panel.head);
    exit(1);
}

static void recovery_pages(void) {
    PointPanel v = {
        .code = P_SAFE,
        .ui = {.flags = PV_CHOOSE | PV_PROTECTED | PV_CURRENT,
               .current = 5,
               .count = 2,
               .rows = {{.id = {{1, 2, 3, 4, 0}}, .count = 5, .when = "17 Dec 26 22:20"},
                        {.id = {{1, 2, 3, 4, 1}}, .count = 4, .when = "17 Dec 26 21:00"}}}};
    c.points = &v;
    press(NAV_OPEN);
    CHECK(panel.rows == 3 && !strcmp(panel.label[0], "Load earlier save"));
    panel_wait = 0x100000005;
    draw();
    CHECK(panel.rows == 4 && !strcmp(panel.label[0], "Keep waiting"));
    CHECK(!strcmp(panel.label[1], "End my wait") && !panel.disabled);
    panel_wait++;
    CHECK(!pick("End my wait") && menu.page == WING_ACTIVE);
    CHECK(pick("End my wait") == CAMPAIGN_END_WAIT && !menu.page);
    panel_wait = 0;
    press(NAV_OPEN);
    panel_skip = true;
    draw();
    CHECK(!strcmp(panel.label[0], "Mission"));
    panel_skip = false;
    draw();
    pick("Load earlier save");
    CHECK(menu.page == WING_POINTS && panel.rows == 3);
    v.ui.listed = 2;
    draw();
    CHECK(!strcmp(panel.label[1], "17 Dec 26 21:00"));
    v.code = P_TITLE;
    draw();
    CHECK(strstr(panel.hint, "Choose a save"));
    v.code = P_SAVE;
    draw();
    CHECK(strstr(panel.hint, "Point saved"));
    v.code = P_DAMAGED;
    draw();
    CHECK(panel.warning && strstr(panel.hint, "failed"));
    v.code = P_LOCAL_QUIET;
    draw();
    CHECK(panel.warning && strstr(panel.hint, "backup service"));
    v.code = P_PEER_QUIET;
    draw();
    CHECK(panel.warning && strstr(panel.hint, "wingmate"));
    v.code = P_REVIEW_INTERRUPTED;
    draw();
    CHECK(panel.warning && strstr(panel.hint, "before deploying"));
    v.code = P_SAFE;
    draw();
    press(NAV_DOWN);
    press(NAV_ACCEPT);
    CHECK(menu.page == WING_CONFIRM_POINT);
    /* Keep the same short code, change just the invisible ID. */
    v.ui.rows[1].id.b[15] = 5;
    CHECK(!pick("Request load") && menu.page == WING_POINTS);
    CHECK(!press(NAV_FIRST << 1) && menu.page == WING_CONFIRM_POINT);
    CHECK(!press(NAV_ACCEPT) && menu.page == WING_POINTS); /* default is Back */
    v.ui.other = v.ui.rows[1].id;
    v.code = P_INVITE;
    draw();
    press(NAV_FIRST << 1);
    CHECK(pick("Accept") == CAMPAIGN_RECOVER_FIRST + 1);
    v.ui.mine = v.ui.other;
    v.code = P_EXIT;
    v.ui.flags = PV_EXIT | PV_CANCEL;
    draw();
    CHECK(!panel.disabled && panel.rows == 2 && !panel.selected && strstr(panel.head, "quit"));
    CHECK(!press(NAV_ACCEPT) && !menu.page);
    press(NAV_OPEN);
    pick("Load earlier save");
    CHECK(pick("Withdraw request") == CAMPAIGN_NO_ROLLBACK);
    v.ui = (PointDisplay){0};
    draw();
    CHECK(panel.disabled == 1 && !press(NAV_FIRST));
    press(NAV_OPEN);
    c.points = NULL;
}

static void pointers(void) {
    unsigned sizes[][2] = {{800, 600},   {1280, 720},  {1280, 800}, {1920, 1080},
                           {2560, 1440}, {3440, 1440}, {3840, 2160}};
    unsigned trials = 0;
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        unsigned sw = sizes[i][0], sh = sizes[i][1], x, y;
        WingPanel box = {.compact = true, .mark = MARK_VISIBLE};
        for (unsigned px = 0; px <= 10; px++)
            for (unsigned py = 0; py <= 10; py++) {
                box.u = px / 10.f;
                box.v = py / 10.f;
                panel_anchor(&box, sw, sh, 202, 31, &x, &y);
                CHECK(x >= 6 && x + 202 <= sw - 6 && y >= 6 && y + 31 <= sh - 6);
                CHECK(!(x < sw / 2 && x + 202 > sw / 2 && y < sh / 2 && y + 31 > sh / 2));
            }
        box.mark = MARK_OFFSCREEN;
        for (int deg = -179; deg <= 180; deg++)
            for (unsigned kind = 0; kind < 4; kind++) {
                unsigned width = (kind & 1 ? 102 : 202) + (kind & 2 ? 48 : 0);
                box.edge_angle = deg;
                panel_anchor(&box, sw, sh, width, 31, &x, &y);
                CHECK(x >= 16 && x + width <= sw - 16 && y + 1 >= sh * .13
                      && y + 31 <= sh * .79 + 1);
                double right = (double)x + (double)width / 2 - sw * .5;
                double up = sh * .5 - y - 15.5;
                double a = deg * .017453292519943295;
                CHECK(fabs(right * cos(a) - up * sin(a)) < .72
                      && right * sin(a) + up * cos(a) > 80.);
                CHECK(x == 16 || x + width == sw - 16 || fabs(y - sh * .13) <= .51
                      || fabs(y + 31 - sh * .79) <= .51);
            }
        box.mark = MARK_ABSENT;
        panel_anchor(&box, sw, sh, 440, 119, &x, &y);
        CHECK(2 * x + 440 == sw && y >= 16);
    }
    for (unsigned mode = 0; mode < sizeof sizes / sizeof *sizes; mode++) {
        for (unsigned rows = 1; rows <= CO_ROWS; rows++) {
            WingPanel v = {.layout = 12, .page = WING_JOIN, .rows = rows, .pages = true};
            CoMenu m = {.page = v.page};
            unsigned sw = sizes[mode][0], sh = sizes[mode][1];
            int h = ui_height(rows);
            unsigned width = sw >= 1920 ? 628 : 503, height = width * h / UI_W;
            UiPlane plane = {12,    1,      sw,  sh, sw - width - 16, (sh - height) / 2,
                             width, height, 1200};
            int client_w = sw * 2 / 3, client_h = sh * 2 / 3;
            for (unsigned j = 0; j < rows; j++) {
                UiPointer p = {0};
                int x = (int)((plane.x + width / 2) * 2 / 3);
                int y =
                    (int)((plane.y + height * (UI_FIRST + j * UI_ROW + UI_ITEM / 2) / h) * 2 / 3);
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, false,
                                  false));
                CHECK(m.cursor == j);
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, true,
                                  false));
                CHECK(ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, false,
                                 false)
                      == ((unsigned)NAV_FIRST << j));
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, true,
                                  false));
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, 4, 1, false, 0, 0, false,
                                  false));
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, true,
                                  false));
                ++v.layout;
                CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, x, y, false, 0, 0, false,
                                  false));
                --v.layout;
                CHECK(ui_hit(&v, 27, UI_FIRST + (int)j * UI_ROW + UI_ITEM) == UI_MISS);
                v.disabled = 1u << j;
                CHECK(ui_hit(&v, 27, UI_FIRST + (int)j * UI_ROW) == UI_MISS);
                v.disabled = 0;
                trials++;
            }
            CHECK(ui_hit(&v, 450, 66) == UI_PREV && ui_hit(&v, 510, 66) == UI_NEXT);
            UiPointer p = {0};
            v.selected = 0;
            CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, 0, 0, true, 0, 0, false,
                              false));
            CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, 0, 0, true, 10,
                              (rows - 1) * UI_ROW, false, false));
            CHECK(p.visible && m.cursor == rows - 1);
            CHECK(
                !ui_pointer(&p, &m, &v, &plane, client_w, client_h, 0, 0, true, 0, 0, true, false));
            CHECK(ui_pointer(&p, &m, &v, &plane, client_w, client_h, 0, 0, true, 0, 0, false, false)
                  == ((unsigned)NAV_FIRST << (rows - 1)));
            CHECK(!ui_pointer(&p, &m, &v, &plane, client_w, client_h, 0, 0, true, 0, 0, false, true)
                  && !p.visible);
        }
    }
    printf("Pointer: %u scaled hits, relative cursor, page arrows, disabled rows, gaps, drag-off "
           "and stale list rejected.\n",
           trials);
    puts("HUD: 10080 edge intersections and 847 visible positions on seven aspect / size "
         "combinations.");
}

static void tags(void) {
    panel_mark = MARK_OFFSCREEN;
    panel_angle = -152;
    panel_rear = true;
    c.sight[1] = 0; /* no aim sample: the finished camera is sufficient */
    draw();
    CHECK(!panel.hidden && panel.mark == MARK_OFFSCREEN && !panel.small && panel.rear
          && panel.angle == -150 && !panel.bearing);
    l.flow.last_seen = c.now += 1999;
    draw();
    CHECK(!panel.small);
    l.flow.last_seen = ++c.now;
    draw();
    CHECK(panel.small);
    panel_ap = 2347;
    draw();
    CHECK(!panel.small);
    panel_ap = 2348;
    draw();
    CHECK(panel.small);
    c.peer_down = true;
    draw();
    CHECK(panel.down && !panel.small);
    c.peer_down = false;
    panel_ap = 4817;
    draw();
    CHECK(panel.small);
    ++c.epoch;
    draw();
    CHECK(!panel.small);
    press(NAV_OPEN);
    pick("Mission");
    CHECK(panel.rows == 6 && !strcmp(panel.detail[4], "Auto"));
    CHECK(!pick("Wingmate marker") && menu.tag == TAG_FULL && !strcmp(panel.detail[4], "Full"));
    press(NAV_OPEN);
    draw();
    l.flow.last_seen = c.now += 3500;
    draw();
    CHECK(!panel.small && !panel.hidden);
    press(NAV_OPEN);
    pick("Mission");
    pick("Wingmate marker");
    CHECK(menu.tag == TAG_HIDDEN && !strcmp(panel.detail[4], "Hidden"));
    press(NAV_OPEN);
    CHECK(panel.hidden);
    panel_mark = MARK_VISIBLE;
    draw();
    CHECK(panel.hidden);
    c.peer_down = true;
    draw();
    CHECK(!panel.hidden && !panel.mark && strstr(panel.hint, "checkpoint"));
    CHECK(panel.casualty && !panel.capacity);
    unsigned x, y;
    panel_anchor(&panel, 1920, 1080, 228, 27, &x, &y);
    CHECK(y >= 216 && y + 27 < 430 && x + 228 < 720);
    l.flow.last_seen = c.now += 2599;
    draw();
    CHECK(panel.casualty && !panel.hidden);
    l.flow.last_seen = ++c.now;
    draw();
    CHECK(panel.hidden && !panel.casualty);
    press(NAV_OPEN);
    CHECK(!panel.hidden && strstr(panel.hint, "checkpoint"));
    press(NAV_OPEN);
    CHECK(panel.hidden);
    menu_draw(&menu, &l, &c, "Restart?", "", NULL, false, &panel);
    CHECK(!panel.hidden && !strcmp(panel.hint, "Restart?"));
    menu_draw(&menu, &l, &c, "", "Flight", "Important", false, &panel);
    CHECK(!panel.hidden && !strcmp(panel.hint, "Important"));
    draw();
    CHECK(panel.hidden);
    c.peer_down = false;
    draw();
    CHECK(panel.hidden);
    c.down = true;
    draw();
    CHECK(panel.casualty && !panel.hidden && !panel.down);
    l.flow.last_seen = c.now += 9000;
    draw();
    CHECK(panel.hidden);
    c.down = false;
    draw();
    c.peer_down = true;
    draw();
    CHECK(panel.casualty && !panel.hidden);
    c.peer_down = false;
    menu_draw(&menu, &l, &c, "Restart?", "", NULL, false, &panel);
    CHECK(!panel.hidden && !strcmp(panel.hint, "Restart?"));
    press(NAV_OPEN);
    pick("Mission");
    pick("Wingmate marker");
    press(NAV_OPEN);
    CHECK(menu.tag == TAG_AUTO && panel.mark == MARK_VISIBLE && !panel.hidden);
    c.sight[1] = 1000;
    panel_angle = -90;
    panel_rear = false;
}

static void title_test(void) {
    TandemState startup = {.mission = -1, .selection = -1};
    Campaign q = {.now = 100, .epoch = 1, .mission = -1, .state = &startup};
    WingLink link = {0};
    CoMenu m = {0};
    WingPanel v;
    for (unsigned k = 0; k < 2; k++) {
        bool pad = k != 0;
        for (unsigned i = 0; i < 6; i++) {
            q.now += i < 3 ? 18001u : 900000u;
            menu_sessions(&m, &link, &q);
            menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
            CHECK(!v.warning && v.compact && !v.page && !v.hidden && !v.rows);
            CHECK(!strcmp(v.summary, "CO-OP") && !strcmp(v.hint, "F2 or hold R3"));
            if (i == 3) {
                menu_input(&m, &link, &q, &v, NAV_OPEN);
                menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
                CHECK(v.page == WING_HOME && v.rows && !v.compact);
                menu_input(&m, &link, &q, &v, NAV_BACK);
            }
        }
        menu_draw(&m, &link, &q, "", "", "Issue marked.", pad, &v);
        CHECK(v.warning && !strcmp(v.hint, "Issue marked."));
        link.peer.id = 5;
        strcpy(link.peer.name, "Wing");
        menu_sessions(&m, &link, &q);
        menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
        CHECK(strcmp(v.hint, "F2 or hold R3"));
        link.peer.id = 0;
        panel_lobby = LOBBY_GARAGE;
        menu_draw(&m, &link, &q, "", "", NULL, pad, &v);
        CHECK(v.hidden);
        panel_lobby = LOBBY_UNKNOWN;
    }
    q.world = true;
    q.mission = 9001;
    q.epoch = 2;
    menu_sessions(&m, &link, &q);
    menu_draw(&m, &link, &q, "", "", NULL, false, &v);
    CHECK(v.hidden);
    q.world = false;
    q.mission = -1;
    for (unsigned i = 0; i < 6; i++) {
        q.now += 1000;
        menu_sessions(&m, &link, &q);
        menu_draw(&m, &link, &q, "", "", NULL, false, &v);
        CHECK(v.hidden == (i < 4));
    }
    q.mission = 2080;
    q.world = true;
    menu_sessions(&m, &link, &q);
    menu_draw(&m, &link, &q, "", "", NULL, false, &v);
    CHECK(v.hidden);
    puts("Title reminder: long start, keyboard and pad, reopen, superseding notices, garage and "
         "gameplay hidden.");
}

#include "tests/network/presence.inc"
#include "tests/ui/friend_picker.inc"

int main(void) {
    title_test();
    personal_hud();
    check_picker();
    pointers();
    c.now = 50500;
    draw();
    CHECK(panel.hidden);
    press(NAV_OPEN);
    CHECK(panel.page == WING_HOME && panel.rows == 3 && panel.disabled == 3);
    press(NAV_FIRST);
    CHECK(menu.page == WING_HOME);
    l.online = l.available = true;
    l.count = 8;
    for (unsigned i = 0; i < l.count; i++) {
        l.roster[i].id = 800 + i;
        snprintf(l.roster[i].name, sizeof l.roster[i].name, "Pilot %u", i);
    }
    draw();
    pick("Host campaign");
    CHECK(panel.rows == 2 && !strcmp(panel.summary, "No friends in AC6"));
    pick("Show all friends");
    CHECK(menu_friends(&menu) && panel.rows == TC_FRIEND_PAGE + 1);
    press(NAV_NEXT);
    CHECK(panel.rows == 4);
    press(NAV_PREV);
    l.roster[0].id = 998;
    pick("Pilot 0");
    CHECK(!l.peer.id);
    press(NAV_FIRST | NAV_FIRST << 1);
    CHECK(!l.peer.id);
    CHECK(menu.cursor == panel.rows - 1);
    press(NAV_DOWN);
    press(NAV_DOWN);
    press(NAV_ACCEPT);
    CHECK(l.peer.id == 801 && l.flow.host && panel.compact && !panel.connected
          && strstr(panel.hint, "Waiting"));
    for (unsigned i = 0; i < 1400; i++) {
        c.now += 450;
        draw();
        CHECK(!panel.page && l.peer.id);
    }
    l.flow.conflict = true;
    draw();
    CHECK(strstr(panel.hint, "same role"));
    press(NAV_OPEN);
    CHECK(!strcmp(panel.label[0], "Switch to join"));
    l.flow.conflict = false;
    CHECK(!pick("Switch to join") && l.flow.host && menu.page == WING_ACTIVE);
    l.flow.conflict = true;
    panel_self = 999;
    draw();
    CHECK(!strcmp(panel.label[0], "Keep waiting"));
    panel_self = 1;
    draw();
    CHECK(!pick("Switch to join") && !l.flow.host && !menu.page && l.peer.id == 801);
    l.flow.conflict = true;
    press(NAV_OPEN);
    CHECK(!strcmp(panel.label[0], "Switch to host"));
    CHECK(pick("Cancel connection") == CAMPAIGN_LEAVE && !l.peer.id);
    press(NAV_OPEN);
    press(NAV_DOWN);
    press(NAV_ACCEPT);
    CHECK(menu.page == WING_JOIN);
    pick("Show all friends");
    press(NAV_PREV);
    press(NAV_FIRST);
    CHECK(l.peer.id == 805 && !l.flow.host);
    l.flow.accepted = true;
    l.flow.room = c.room = 302;
    l.flow.last_seen = c.now;
    c.linked = true;
    draw();
    CHECK(panel.connected && !panel.page);
    press(NAV_OPEN);
    CHECK(panel.rows == 2 && !strcmp(panel.label[0], "Mark an issue"));
    panel_skip = true;
    draw();
    pick("Mission");
    CHECK(!pick("Restart mission") && menu.page == WING_MISSION);
    ++panel_clip;
    CHECK(!pick("Skip cutscene") && menu.page == WING_MISSION);
    ++c.peer_epoch;
    CHECK(!pick("Skip cutscene") && menu.page == WING_MISSION);
    CHECK(pick("Skip cutscene") == CAMPAIGN_SKIP && !menu.page);
    press(NAV_OPEN);
    pick("Mission");
    panel_skip = false;
    press(NAV_BACK);
    CHECK(menu.page == WING_ACTIVE);
    press(NAV_BACK);
    c.world = c.synced = true;
    c.mission = c.peer_mission = 2010;
    c.guest = (const CandidateIdentity *)1;
    TandemState state = {0};
    c.state = &state;
    c.sight[1] = 1000;
    c.peer_xyz[0] = 20000;
    draw();
    CHECK(panel.capacity == 9390 && panel.bearing && panel.angle == 90
          && strstr(panel.compass, "20 m"));
    CHECK(panel.mark == MARK_VISIBLE && !panel.hidden);
    panel_mark = MARK_ABSENT;
    draw();
    CHECK(panel.hidden);
    tags();
    panel_quiet = true;
    draw();
    CHECK(panel.hidden);
    c.down = c.peer_down = true;
    menu_draw(&menu, &l, &c, "", "Flight", "Spectating", false, &panel);
    CHECK(panel.hidden);
    c.down = c.peer_down = false;
    panel_quiet = false;
    panel_mark = MARK_VISIBLE;
    press(NAV_OPEN);
    CHECK(strstr(panel.summary, "AP: 4817") && panel.rows == 4);
    CHECK(!strcmp(panel.label[0], "Pause together"));
    CHECK(pick("Pause together") == CAMPAIGN_PAUSE);
    panel_decision =
        (StoryDecision){.kind = ASK_RESTART, .ticket = 70, .actions = ASK_YES | ASK_NO};
    press(NAV_OPEN);
    CHECK(!strcmp(panel.detail[0], "Full restart"));
    panel_decision.ticket = 71;
    CHECK(!pick("Confirm") && menu.page == WING_ACTIVE);
    CHECK(pick("Confirm") == CAMPAIGN_CONFIRM && !menu.page);
    panel_decision =
        (StoryDecision){.kind = ASK_CHOICE, .ticket = 4, .option = 2, .actions = ASK_YES | ASK_NO};
    press(NAV_OPEN);
    CHECK(!strcmp(panel.label[0], "Use host's option 2"));
    panel_decision.option = 1;
    CHECK(!pick("Use host's option 2") && menu.page == WING_ACTIVE);
    CHECK(pick("Use host's option 1") == CAMPAIGN_CONFIRM && !menu.page);
    panel_decision = (StoryDecision){.kind = ASK_RETRY, .actions = ASK_NO};
    press(NAV_OPEN);
    CHECK(!strcmp(panel.label[0], "Keep waiting") && !panel.selected);
    CHECK(!press(NAV_ACCEPT) && !menu.page);
    panel_decision = (StoryDecision){0};
    c.mission = 9001;
    c.synced = false;
    draw();
    CHECK(panel.hidden);
    recovery_pages();
    panel_offer = (StoryOffer){.stage = CARD_LIST, .mission = 7970, .name = "Artillery"};
    panel_decision =
        (StoryDecision){.kind = ASK_LIST, .mission = 7970, .actions = ASK_YES, .mode = MODE_STORY};
    draw();
    CHECK(!panel.hidden && panel.offer.mission == 7970 && !panel.mark);
    press(NAV_OPEN);
    CHECK(!strcmp(panel.summary, "Artillery"));
    panel_offer.mission = 7920;
    CHECK(!pick("Confirm") && menu.page == WING_ACTIVE); /* target changed */
    panel_offer.stage = CARD_LAUNCH;
    panel_offer.ticket = 83;
    panel_offer.cancelable = true;
    panel_decision =
        (StoryDecision){.kind = ASK_PREP, .mission = 7920, .actions = ASK_NO, .mode = MODE_STORY};
    panel_wait = 123;
    draw();
    CHECK(!pick("Keep waiting") && !menu.page);
    press(NAV_OPEN);
    CHECK(pick("End my wait") == CAMPAIGN_END_WAIT);
    panel_wait = 0;
    press(NAV_OPEN);
    draw();
    CHECK(!strcmp(panel.detail[0], "Choose Sortie"));
    CHECK(pick("Cancel sortie") == CAMPAIGN_DECLINE);
    panel_decision = (StoryDecision){
        .kind = ASK_SORTIE, .mission = 7920, .actions = ASK_NO | ASK_RECORDED, .mode = MODE_STORY};
    panel_offer.stage = CARD_PROPOSED;
    panel_offer.ready = true;
    draw();
    CHECK(panel.offer.cancelable);
    press(NAV_OPEN);
    CHECK(!strcmp(panel.label[0], "Keep waiting") && !strcmp(panel.label[1], "Cancel selection"));
    CHECK(pick("Cancel selection") == CAMPAIGN_DECLINE);
    c.mission = 9200;
    c.peer_mission = 9001;
    draw();
    CHECK(panel.hidden && !panel.offer.stage);
    press(NAV_OPEN);
    CHECK(!strcmp(panel.head, "Training: Solo"));
    CHECK(!strcmp(panel.label[0], "Return to AC6"));
    press(NAV_BACK);
    c.mission = 9408;
    c.peer_mission = 9411;
    draw();
    CHECK(panel.hidden && !panel.offer.stage);
    press(NAV_OPEN);
    CHECK(!strcmp(panel.head, "Arena: Solo") && strstr(panel.summary, "Arena"));
    CHECK(!strcmp(panel.label[0], "Return to AC6"));
    press(NAV_BACK);
    c.peer_mission = 2010;
    panel_decision = (StoryDecision){0};
    panel_offer = (StoryOffer){0};
    c.mission = 2010;
    c.synced = true;
    draw();
    c.peer_down = true;
    draw();
    CHECK(!panel.ap && panel.down);
    c.down = true;
    c.peer_down = false;
    press(NAV_OPEN);
    CHECK(pick("Switch camera") == CAMPAIGN_SPECTATE);
    c.down = false;
    panel_checkpoint = 0;
    press(NAV_OPEN);
    pick("Mission");
    CHECK((panel.disabled & 1) && !strcmp(panel.detail[0], "No shared checkpoint"));
    CHECK(!pick("Retry checkpoint") && menu.page == WING_MISSION);
    panel_checkpoint = 790;
    draw();
    panel_checkpoint = 911;
    CHECK(!pick("Retry checkpoint") && menu.page == WING_MISSION);
    CHECK(pick("Retry checkpoint") == CAMPAIGN_RETRY);
    press(NAV_OPEN);
    pick("Mission");
    CHECK(pick("Retry checkpoint") == CAMPAIGN_RETRY);
    press(NAV_OPEN);
    pick("Mission");
    panel_split = true;
    CHECK(!pick("Retry checkpoint") && menu.page == WING_MISSION);
    draw();
    CHECK(panel.disabled & 1);
    CHECK(!pick("Retry checkpoint"));
    CHECK(pick("Restart mission") == CAMPAIGN_RESTART);
    panel_split = false;
    press(NAV_OPEN);
    pick("Mission");
    CHECK(pick("Restart mission") == CAMPAIGN_RESTART);
    press(NAV_OPEN);
    CHECK(pick("Mark an issue") == CAMPAIGN_MARK);
    press(NAV_OPEN);
    pick("Leave session");
    press(NAV_ACCEPT);
    CHECK(l.peer.id);
    pick("Leave session");
    CHECK(pick("End mission and leave") == CAMPAIGN_DISBAND && l.peer.id);
    press(NAV_OPEN);
    pick("Mission");
    pick("Return to garage");
    CHECK(pick("Return to garage") == CAMPAIGN_RETURN && l.peer.id);
    press(NAV_OPEN);
    pick("Mission");
    pick("Return to garage");
    ++c.epoch;
    CHECK(!pick("Return to garage") && l.peer.id && menu.page == WING_ACTIVE);
    press(NAV_BACK);
    panel_exit = EXIT_GAP;
    c.linked = false;
    draw();
    CHECK(panel.warning && strstr(panel.hint, "Contact lost"));
    press(NAV_OPEN);
    CHECK(!pick("Keep waiting") && !menu.page);
    press(NAV_OPEN);
    pick("Return to garage");
    CHECK(!press(NAV_ACCEPT) && menu.page == WING_ACTIVE);
    pick("Return to garage");
    panel_exit = EXIT_NONE;
    c.linked = true;
    CHECK(!pick("Return to garage") && l.peer.id);
    press(NAV_BACK);
    panel_exit = EXIT_GAP;
    c.linked = false;
    l.flow.ended = true;
    draw();
    CHECK(!l.peer.id && panel.warning);
    press(NAV_OPEN);
    pick("Return to garage");
    CHECK(pick("Return to garage") == CAMPAIGN_RETURN);
    panel_exit = EXIT_NONE;
    c.mission = 9001;
    c.linked = true;
    l.peer.id = 805;
    l.flow.accepted = true;
    l.flow.room = c.room = 302;
    l.flow.last_seen = c.now;
    draw();
    press(NAV_OPEN);
    pick("Leave session");
    CHECK(pick("Leave session") == CAMPAIGN_LEAVE && !l.peer.id);
    puts("Duo menu: roles, pagination, changed identity, unattended connection, conflict, pairing, "
         "controls, AP and compass, two-step leave");
    return 0;
}
