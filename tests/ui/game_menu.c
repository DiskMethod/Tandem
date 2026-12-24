/* Exercise the real API, game-owner handoff and both menu consumers.
   This in-process test replaces allocator, view and input (not a game). */
#include "tests/ui/menu_env.h"
#include "ui/squad.h"
#include "ui/ac6/list.h"
#include "ui/ac6/toast.h"
#include "ui/ac6/title.h"
#include "ui/ac6/contact.h"
#include "ui/ac6/observer.h"
#include <stdlib.h>
#define CHECK(x)                                                 \
    do {                                                         \
        if (!(x)) {                                              \
            fprintf(stderr, "native-ui:%d: %s\n", __LINE__, #x); \
            exit(1);                                             \
        }                                                        \
    } while (0)

enum { IMAGE_BASE = 0x1000000, ACCOUNTS = 0x20000 };

static uint64_t clock_ms = 2000;
static unsigned outstanding, painted, noted, signals, returned;
static bool online, can_write = true;
static unsigned wrong_label = FE_COUNT;
static _Alignas(8) unsigned char memory[0x1da0], notice_view[0x670], manager_mem[0x720],
    session_mem[0x88];
static const uintptr_t view = (uintptr_t)memory, nview = (uintptr_t)notice_view;
static AcToastModel model;
static uint8_t toast_on;
static uint16_t resource_name[40];
static SquadUi core;
static WingLink pilot_link;
static Campaign c;
static CoMenu dev;

static AcVector *vec(void) {
    return (AcVector *)(void *)(memory + LIST_DATA);
}

static void setq(uintptr_t p, size_t off, uintptr_t v) {
    memcpy((void *)(p + off), &v, 8);
}

static void setd(uintptr_t p, size_t off, uint32_t v) {
    memcpy((void *)(p + off), &v, 4);
}

static uint32_t word(unsigned off) {
    uint32_t n;
    memcpy(&n, memory + off, 4);
    return n;
}

static bool inspect_data(uintptr_t at, void *dst, size_t n) {
    uintptr_t value = 0;
    if (at == IMAGE_BASE + AC6_SESSION_RVA)
        value = (uintptr_t)session_mem;
    if (at == IMAGE_BASE + MENU_MANAGER)
        value = (uintptr_t)manager_mem;
    if (at >= IMAGE_BASE + FE_NAMES && at < IMAGE_BASE + FE_NAMES + 8 * FE_COUNT) {
        unsigned i = (unsigned)(at - IMAGE_BASE - FE_NAMES) / 8;
        value = IMAGE_BASE + fade_path[i] + (i == wrong_label);
    }
    if (at == IMAGE_BASE + HUD_ICON_GROUP) {
        uint32_t group = 32;
        CHECK(n == 4);
        memcpy(dst, &group, n);
        return true;
    }
    if (value) {
        CHECK(n == 8);
        memcpy(dst, &value, 8);
        return true;
    }
    if (at == (uintptr_t)session_mem + 8 && n == 4) {
        uint32_t v = online;
        memcpy(dst, &v, n);
        return true;
    }
    if (!valid(at))
        return false;
    memcpy(dst, (void *)at, n);
    return true;
}

static uint64_t tick(void) {
    return clock_ms;
}

static bool writable(uintptr_t p, size_t n) {
    return can_write
           && ((p == view + LIST_DATA && n == 32) || (p == nview + TOAST_MODEL && n == 8));
}

static AcWide *wide(AcWide *dest, const AcWide *src, uint64_t start, uint64_t n) {
    CHECK(!start && n <= src->length && src->capacity >= 8);
    uint16_t *b = dest->contents.small;
    if (n > 7) {
        b = calloc(n + 1, 2);
        CHECK(b);
        dest->contents.data = b;
        outstanding++;
    }
    memcpy(b, src->contents.data, 2 * n);
    b[n] = 0;
    dest->capacity = n > 7 ? n : 7;
    dest->length = n;
    return dest;
}

static const uint16_t *string_of(const AcWide *p) {
    return p->capacity > 7 ? p->contents.data : p->contents.small;
}

static AcItem *init(AcItem *a) {
    *a = (AcItem){0};
    setq((uintptr_t)a, 0, IMAGE_BASE + ITEM_TYPE);
    a->bytes[0x300] = 2;
    ((AcText *)(void *)(a->bytes + 0x18))->wide.capacity = 7;
    ((AcText *)(void *)(a->bytes + 0x58))->wide.capacity = 7;
    return a;
}

static void finish(AcItem *a) {
    for (unsigned i = 0x18; i < 0x98; i += 0x40) {
        AcText *label = (AcText *)(void *)(a->bytes + i);
        if (label->wide.capacity > 7) {
            free((void *)label->wide.contents.data);
            outstanding--;
        }
    }
}

static void push(AcVector *v, const AcItem *src) {
    unsigned n = rows(v);
    AcItem *items = realloc((void *)v->begin, (n + 1) * sizeof *items);
    CHECK(items);
    if (!n)
        outstanding++;
    items[n] = *src;
    for (unsigned i = 0x18; i < 0x98; i += 0x40) {
        AcText *text = (AcText *)(void *)(items[n].bytes + i);
        AcWide input = text->wide;
        if (input.capacity > 7)
            wide(&text->wide, &input, 0, input.length);
    }
    v->begin = (uintptr_t)items;
    v->limit = v->end = v->begin + (n + 1) * ITEM_SIZE;
}

static void reserve(AcVector *v, uint64_t count) {
    CHECK(v && count <= 17);
}

static void release(AcVector *v) {
    if (!v->begin)
        return;
    for (uintptr_t r = v->begin; r < v->end; r += ITEM_SIZE)
        finish((AcItem *)r);
    free((void *)v->begin);
    outstanding--;
    *v = (AcVector){0};
}

static void bind(uintptr_t l, AcVector *v, unsigned n) {
    CHECK(l == view + LIST_CTRL && v == vec() && n < rows(v));
    CHECK(((AcItem *)v->begin)[n].bytes[0x300] & 2);
    setd(view, LIST_COUNT, rows(v));
    setd(view, LIST_FOCUS, n);
    painted++;
}

static void help(uintptr_t v) {
    CHECK(v == view);
}

static void notify_view(uintptr_t v, float dt, uintptr_t input) {
    CHECK(v == nview && dt > 0 && input == 45);
    returned++;
    uintptr_t p;
    memcpy(&p, (void *)(v + TOAST_MODEL), 8);
    const AcToastModel *m = (const AcToastModel *)p;
    if (m != &model) {
        CHECK(!toast_on && *m->visible && !m->text.literal && m->text.wide.length);
        CHECK(string_of(&m->text.wide)[m->text.wide.length] == 0);
        signals++;
    }
}

void cockpit_note(const char *s, unsigned duration) {
    CHECK(s && *s && duration);
    noted++;
}

static void toast_step(void) {
    toast_tick(nview, 1.0f / 60, 45, notify_view);
    CHECK(matches(nview, TOAST_MODEL, (uintptr_t)&model));
}

static void screen_init(unsigned type, const char *name, const unsigned *items, unsigned n) {
    CHECK(!vec()->begin && !outstanding);
    memset(memory, 0, sizeof memory);
    setq(view, 0, IMAGE_BASE + type);
    ac_text(resource_name, 40, name);
    setq(view, VIEW_NAME, (uintptr_t)resource_name);
    vec()->allocator = ACCOUNTS;
    for (unsigned i = 0; i < n; i++) {
        AcItem a;
        init(&a);
        setd((uintptr_t)&a, 0x10, items[i]);
        setq((uintptr_t)&a, 0x130, 900000 + i);
        push(vec(), &a);
    }
    setd(view, LIST_COUNT, n);
}

static void end(void) {
    dispose_list(view);
    release(vec());
    CHECK(!outstanding);
}

static unsigned sample(unsigned dt, bool developer) {
    clock_ms += dt;
    c.now = clock_ms;
    if (c.linked)
        pilot_link.flow.last_seen = c.now;
    return squad_tick(&core, &dev, &pilot_link, &c, clock_ms, "", "OK", NULL, developer);
}

static void frame(void) {
    list_tick(view, word(0) - IMAGE_BASE);
}

static void next(void) {
    CHECK(!sample(180, false));
    frame();
}

static bool equal16(const uint16_t *w, const char *s) {
    for (; *s; s++, w++)
        if (*w != (unsigned char)*s)
            return false;
    return !*w;
}

static unsigned position(const char *text) {
    for (unsigned i = 0; i < rows(vec()); i++) {
        AcText *label = (AcText *)(vec()->begin + i * ITEM_SIZE + 0x18);
        if (equal16(string_of(&label->wide), text))
            return i;
    }
    fprintf(stderr, "No command: %s\n", text);
    for (unsigned i = 0; i < rows(vec()); i++) {
        AcText *label = (AcText *)(vec()->begin + i * ITEM_SIZE + 0x18);
        const uint16_t *s = string_of(&label->wide);
        while (*s)
            fputc((char)*s++, stderr);
        fputc('\n', stderr);
    }
    exit(2);
}

static void press(const char *label) {
    next();
    setd(view, LIST_FOCUS, position(label));
    CHECK(gesture(view, false));
}

static unsigned process(void) {
    unsigned command = sample(4, false);
    frame();
    return command;
}

static void click(const char *text) {
    press(text);
    CHECK(!process());
}

static void api(void) {
    uint16_t out[12];
    ac_text(out, 12, "  <Hi> \t there\n");
    CHECK(equal16(out, "(Hi) there"));
    ac_text(out, 4,
            "a\xf0\x9f\x94\xa5"
            "b");
    CHECK(out[0] == 'a' && out[1] == 0x2026 && !out[2]);
    ac_text(out, 12,
            "a\xe2\x80\xae"
            "b\xed\xa0\x80\xc1\x80");
    CHECK(out[0] == 'a' && out[1] == 'b' && out[2] == 0xfffd);
    ac_text(out, 12, "\xe2\x82");
    CHECK(out[0] == 0xfffd);
    AcFrame v = {0};
    CHECK(!ac_register(&v, 1, "Invalid", ""));
    CHECK(ac_register(&v, 1u << AC_TITLE, "Sample", "A non-Tandem consumer."));
    CHECK(!ac_register(&v, 1u << AC_GARAGE, "Invalid", ""));
    CHECK(ac_add(&v.page, 0, "Select an option", ""));
    CHECK(ac_add(&v.page, 1, "First", "") && v.page.focus == 1);
    CHECK(!ac_add(&v.page, 1, "Duplicate", ""));
    CHECK(!ac_publish(&v));
}

static const unsigned title[] = {600010, 600012, 600013, 600014, 600016, 600020};

static void negative(void) {
    for (unsigned k = 0; k < 10; k++) {
        unsigned ids[6] = {600010, 600012, 600013, 600014, 600016, 600020};
        if (k == 1)
            ids[3] = 600012;
        if (k == 2)
            ids[4] = 123;
        screen_init(MENU_VIEW, k ? "01_070_CommandList" : "01_GarageTopMenu", ids, 6);
        if (k == 3)
            setq(view, 0x68, ACCOUNTS);
        if (k == 4)
            setd(view, LIST_COUNT, 7);
        if (k == 5)
            online = true;
        if (k == 6)
            can_write = false;
        if (k == 7)
            memory[0x1870] = 1;
        if (k == 8)
            setd(view, LIST_FOCUS, 7);
        if (k == 9)
            setq(vec()->begin, 0, 0);
        next();
        CHECK(!lookup(view) && !gesture(view, false) && rows(vec()) == 6);
        end();
        can_write = true;
        online = false;
    }
    unsigned failures[] = {120004, 120002, 120003, 102001, 121000};
    screen_init(XML_VIEW, "01_MainMenu", failures, 5);
    next();
    CHECK(!lookup(view));
    end();
    unsigned arena[] = {120030, 120001, 120031};
    screen_init(MENU_VIEW, "01_MainMenu", arena, 3);
    next();
    CHECK(!lookup(view));
    end();
    unsigned restricted[] = {100002, 102002, 102003, 0, 100004};
    screen_init(XML_VIEW, "01_GarageTopMenu", restricted, 5);
    next();
    CHECK(!lookup(view));
    end();
}

static void title_flow(void) {
    screen_init(MENU_VIEW, "01_070_CommandList", title, 6);
    next();
    CHECK(rows(vec()) == 7 && word(LIST_FOCUS) == 0 && !gesture(view, false));
    CHECK(!gesture(view, true));
    uintptr_t saved = vec()->begin;
    for (unsigned i = 0; i < 7; i++)
        next();
    CHECK(vec()->begin == saved && position("CO-OP") == 2);
    CHECK(((AcItem *)vec()->begin)[2].bytes[0x300] & 8);
    click("CO-OP");
    CHECK(child_back(view) && word(LIST_FOCUS) == position("HOST CAMPAIGN"));
    CHECK(gesture(view, false));
    CHECK(!process() && core.menu.page == WING_HOME);
    click("HOST CAMPAIGN");
    CHECK(menu_friends(&core.menu));
    CHECK(position("NO FRIENDS IN AC6") == 0 && word(LIST_FOCUS) == position("SHOW ALL FRIENDS"));
    click("SHOW ALL FRIENDS");
    CHECK(core.menu.friends.all);
    next();
    setd(view, LIST_FOCUS, position("Pilot 2"));
    uint64_t page_id = core.frame.page.layout, revision = core.frame.page.revision;
    pilot_link.roster[1].online = false;
    next();
    CHECK(core.frame.page.layout == page_id && core.frame.page.revision != revision);
    CHECK(word(LIST_FOCUS) == position("Pilot 2"));
    pilot_link.roster[1].online = true;
    next();
    click("NEXT PAGE");
    CHECK(core.menu.offset == 5);
    click("PREVIOUS PAGE");
    CHECK(core.menu.offset == 0);
    press("Pilot 0");
    pilot_link.roster[0].id++;
    CHECK(!process() && !pilot_link.peer.id && core.rejected == 1);
    click("Pilot 0");
    CHECK(pilot_link.peer.id == pilot_link.roster[0].id && pilot_link.flow.host);
    CHECK(vec()->begin == saved && rows(vec()) == 7 && word(LIST_FOCUS) == 2);
    CHECK(!atomic_load(&ac_meter.owner) && !child_back(view));
    next();
    click("CO-OP");
    CHECK(core.menu.page == WING_ACTIVE);
    CHECK(word(LIST_FOCUS) == position("BACK"));
    next();
    CHECK(gesture(view, true));
    CHECK(!process() && vec()->begin == saved);
    wing_leave(&pilot_link);
    next();
    click("CO-OP");
    click("JOIN CAMPAIGN");
    click("BACK");
    CHECK(word(LIST_FOCUS) == position("JOIN CAMPAIGN"));
    click("JOIN CAMPAIGN");
    click("SHOW ALL FRIENDS");
    click("NEXT PAGE");
    click("Pilot 6");
    CHECK(!pilot_link.flow.host && pilot_link.peer.id == 1016);
    next();
    end();
    /* Fresh pair, no CONTINUE row. */
    wing_leave(&pilot_link);
    screen_init(MENU_VIEW, "01_070_CommandList", title + 1, 5);
    next();
    click("CO-OP");
    next();
    CHECK(!sample(5, true));
    frame();
    CHECK(rows(vec()) == 6 && !core.owner);
    next();
    click("CO-OP");
    clock_ms += 901;
    frame();
    CHECK(!atomic_load(&ac_meter.owner) && rows(vec()) == 6);
    next();
    click("CO-OP");
    end();
    CHECK(!atomic_load(&ac_meter.owner) && !child_back(view));
}

static void garage(void) {
    const unsigned parent[] = {102002, 100002, 101001, 104000, 0, 100004};
    screen_init(XML_VIEW, "01_GarageTopMenu", parent, 6);
    c = (Campaign){.world = true,
                   .room = 4,
                   .epoch = 8,
                   .peer_epoch = 5,
                   .mission = 9001,
                   .peer_mission = 9001,
                   .linked = true};
    pilot_link.peer = pilot_link.roster[0];
    pilot_link.flow = (TcFlow){.accepted = true, .room = 4};
    next();
    CHECK(lookup(view) && rows(vec()) == 7);
    for (unsigned i = 0; i < 6; i++) {
        unsigned shifted = i + (i >= 5);
        setd(view, LIST_FOCUS, shifted);
        CHECK(!gesture(view, false)
              && matches(vec()->begin + shifted * ITEM_SIZE, 0x130, 900000 + i));
    }
    /* Role labels are fixed; Steam display names retain their case. */
    pilot_link.service.owner = 37;
    TsRoom *room = &pilot_link.service.session.room;
    *room = (TsRoom){.id = c.room, .owner = 37, .count = 2, .capacity = 2};
    room->members[0].pilot = (TsPilot){.id = 37, .name = "Leader"};
    room->members[1].pilot = (TsPilot){.id = pilot_link.peer.id, .name = "Blue Sky"};
    click("CO-OP");
    CHECK(core.menu.page == WING_ACTIVE);
    CHECK(position("HOST: YOU") == 1 && position("PILOT: Blue Sky") == 2);
    room->owner = pilot_link.peer.id;
    next();
    CHECK(position("PILOT: YOU") == 1 && position("HOST: Blue Sky") == 2);
    *room = (TsRoom){0};
    pilot_link.service.owner = 0;
    next();
    CHECK(position("WINGMAN: Osprey") == 0); /* Pilot callsign when the room list is absent. */
    uintptr_t begin, tail;
    CHECK(ac_parent(view, &begin, &tail) && tail - begin == 7 * ITEM_SIZE);
    click("LEAVE SESSION");
    CHECK(core.menu.page == WING_CONFIRM_LEAVE);
    CHECK(word(LIST_FOCUS) == position("STAY CONNECTED"));
    next();
    CHECK(gesture(view, true) && !process() && core.menu.page == WING_ACTIVE);
    CHECK(word(LIST_FOCUS) == position("LEAVE SESSION"));
    click("LEAVE SESSION");
    press("LEAVE SESSION");
    c.epoch++;
    CHECK(!process() && pilot_link.peer.id && !atomic_load(&ac_meter.owner));
    next();
    click("CO-OP");
    panel_offer = (StoryOffer){.suggestion = "Wingman suggests: Test mission. Open Missions."};
    next();
    next();
    unsigned back = position("BACK");
    CHECK(equal16(core.frame.page.items[back].help, panel_offer.suggestion));
    click("BACK");
    CHECK(!core.owner && pilot_link.peer.id && c.linked);
    panel_offer = (StoryOffer){0};
    next();
    click("CO-OP");
    press("LEAVE SESSION");
    dispose_list(view);
    CHECK(!process() && !core.owner && pilot_link.peer.id);
    end();
    screen_init(MENU_VIEW, "01_GarageSubMenu", parent, 6);
    next();
    CHECK(!lookup(view));
    end();
}

static void pause_page(void) {
    const unsigned pause[] = {120004, 120002, 120003, 120001};
    static _Alignas(8) unsigned char owner[0x198];
    uintptr_t root = (uintptr_t)owner, predicate = root + 0x148;
    setq((uintptr_t)manager_mem, 0x18, root);
    setq(root, 8, (uintptr_t)manager_mem);
    setq(root, 0x68, root + 0x90);
    setq(root, 0x70, 8);
    setq(root, 0x180, predicate);
    setq(predicate, 0, IMAGE_BASE + PAUSE_PREDICATE);
    c.mission = c.peer_mission = 2010;
    c.epoch++;
    screen_init(XML_VIEW, "01_MainMenu", pause, 4);
    next();
    CHECK(!gesture(view, true) && !pause_duplicate(predicate));
    click("CO-OP");
    CHECK(word(LIST_FOCUS) == position("MISSION") && rows(vec()) == 4);
    panel_checkpoint = 0;
    click("MISSION");
    CHECK(!core.frame.page.items[position("RETRY CHECKPOINT")].key);
    CHECK(word(LIST_FOCUS) == position("RESTART MISSION"));
    panel_checkpoint = 790;
    next(); /* enable row, then honor layout debounce */
    unsigned rejected = core.rejected;
    press("RETRY CHECKPOINT");
    panel_checkpoint = 911;
    CHECK(!process() && core.menu.page == WING_MISSION && core.rejected == rejected + 1);
    CHECK(core.frame.page.items[position("RETRY CHECKPOINT")].key);
    click("ALLY TAG: AUTO");
    CHECK(word(LIST_FOCUS) == position("ALLY TAG: FULL") && dev.tag == TAG_FULL);
    next();
    CHECK(gesture(view, false));
    CHECK(!process());
    CHECK(word(LIST_FOCUS) == position("ALLY TAG: HIDDEN") && dev.tag == TAG_HIDDEN);
    next();
    CHECK(gesture(view, false));
    CHECK(!process());
    CHECK(word(LIST_FOCUS) == position("ALLY TAG: AUTO") && dev.tag == TAG_AUTO);
    CHECK(!pause_duplicate(predicate)); /* settings never swallow Start */
    next();
    CHECK(gesture(view, true));
    CHECK(pause_duplicate(predicate));
    CHECK(!pause_duplicate(predicate));
    CHECK(!process());
    CHECK(word(LIST_FOCUS) == position("MISSION"));
    click("MISSION");
    next();
    CHECK(gesture(view, true));
    setq(root, 0x70, 9);
    CHECK(!pause_duplicate(predicate));
    CHECK(!process());
    click("MISSION");
    next();
    CHECK(gesture(view, true));
    ac_menu_end();
    CHECK(!pause_duplicate(predicate));
    CHECK(!process());
    click("MISSION");
    next();
    CHECK(gesture(view, true));
    CHECK(!pause_duplicate(predicate + 8));
    CHECK(!process());
    click("MISSION");
    next();
    CHECK(gesture(view, true));
    online = true;
    CHECK(!pause_duplicate(predicate));
    online = false;
    CHECK(!process());
    click("MISSION");
    click("RETURN TO GARAGE");
    CHECK(word(LIST_FOCUS) == position("GO BACK"));
    click("GO BACK");
    CHECK(core.menu.page == WING_MISSION && word(LIST_FOCUS) == position("RETURN TO GARAGE"));
    next();
    CHECK(gesture(view, false) && !process());
    CHECK(word(LIST_FOCUS) == position("GO BACK"));
    next();
    CHECK(gesture(view, true) && pause_duplicate(predicate) && !process());
    CHECK(core.menu.page == WING_MISSION && word(LIST_FOCUS) == position("RETURN TO GARAGE"));
    click("RETURN TO GARAGE");
    press("RETURN TO GARAGE");
    CHECK(process() == CAMPAIGN_RETURN);
    next();
    CHECK(rows(vec()) == 5);
    CHECK(!gesture(view, true) && !pause_duplicate(predicate));
    end();
    setq((uintptr_t)manager_mem, 0x18, 0);
}

static void notices(void) {
    setq(nview, 0, IMAGE_BASE + TOAST_VIEW);
    setq(nview, TOAST_MODEL, (uintptr_t)&model);
    setq((uintptr_t)manager_mem, 0x6f8, (uintptr_t)&model);
    model.visible = &toast_on;
    model.text.wide.capacity = 7;
    c.down = true;
    atomic_store(&ac_meter.watching, 0);
    next();
    next();
    CHECK(equal16(core.frame.notice, "AC disabled. Awaiting a shared checkpoint."));
    atomic_store(&ac_meter.watching, 1);
    next();
    next();
    CHECK(equal16(core.frame.notice, "AC disabled. Spectating wingman."));
    atomic_store(&ac_meter.watching, 0);
    panel_cue = CUE_WAIT_TRANSFER;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Waiting for both games to start the transfer."));
    panel_cue = CUE_STALLED_TRANSFER;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Transfer stalled. Restart the mission together."));
    c.down = false;
    panel_cue = CUE_NONE;
    next();
    for (unsigned k = CUE_BOARD_LIFT; k <= CUE_WAIT_SUPPLY; k++) {
        panel_cue = (enum StoryCue)k;
        unsigned before = signals;
        next();
        toast_step();
        CHECK(signals == before);
        next();
        toast_step();
        CHECK(signals == before + 1);
        CHECK(!sample(3600, false));
        toast_step();
        CHECK(signals == before + 1);
        CHECK(!sample(9130, false));
        toast_step();
        CHECK(signals == before + 2);
        panel_cue = CUE_NONE;
        next();
        toast_step();
        CHECK(signals == before + 2);
    }
    panel_cue = CUE_WAIT_LIFT;
    next();
    next();
    toast_on = 1;
    unsigned n = signals;
    toast_step();
    CHECK(signals == n);
    toast_on = 0;
    next();
    toast_step();
    CHECK(signals == n);
    panel_cue = CUE_NONE;
    next();
    next();
    toast_step();
    CHECK(signals == n);
    panel_cue = CUE_SUPPLY;
    next();
    next();
    toast_step();
    CHECK(signals == n + 1);
    panel_quiet = true;
    next();
    toast_step();
    CHECK(signals == n + 1);
    panel_quiet = false;
    WingPanel fake = {.compact = true};
    CHECK(!squad_compact(&core, &fake, clock_ms));
    fake.page = WING_HOME;
    CHECK(squad_compact(&core, &fake, clock_ms));
    online = true;
    next();
    next();
    toast_step();
    CHECK(signals == n + 1);
    online = false;
}

static void garage_arrival_notice(void) {
    Campaign saved = c;
    TcFlow flow = pilot_link.flow;
    c = (Campaign){
        .world = true, .library = true, .mission = 9001, .peer_mission = 9001, .room = 7};
    pilot_link.flow = (TcFlow){.room = c.room};
    panel_cue = CUE_NONE;
    next();
    next();
    CHECK(!core.frame.notice[0]); /* Background search. */
    pilot_link.flow.accepted = true;
    pilot_link.flow.last_seen = c.now;
    next();
    next();
    CHECK(!core.frame.notice[0]); /* Transport only. */
    c.linked = true;
    next();
    next();
    CHECK(!core.frame.notice[0]); /* Partner hasn't entered this campaign. */
    c.crew_present = true;
    panel_lobby = LOBBY_DESIGN;
    next();
    CHECK(!sample(15000, false) && !core.frame.notice[0]);
    panel_lobby = LOBBY_GARAGE;
    panel_issue = ISSUE_RECORDS;
    next();
    next();
    CHECK(equal16(core.frame.notice, squad_warning(&c)));
    panel_issue = ISSUE_NONE;
    next();
    next();
    CHECK(core.frame.notice_key && equal16(core.frame.notice, "Wingmate connected: Pilot 0"));
    toast_on = 1;
    toast_step();
    toast_on = 0;
    CHECK(!sample(4000, false) && core.frame.notice[0] && !core.accepted);
    toast_step();
    next();
    CHECK(core.accepted && core.frame.notice[0]);
    CHECK(!sample(2800, false) && !core.frame.notice[0]);
    c.mission = c.peer_mission = 2010;
    next();
    c.mission = c.peer_mission = 9001;
    next();
    next();
    CHECK(!core.frame.notice[0]);
    c.room = pilot_link.flow.room = 8;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Wingmate connected: Pilot 0"));
    CHECK(!sample(13000, false) && !core.frame.notice[0]); /* Missed its window. */
    panel_lobby = LOBBY_UNKNOWN;
    c = saved;
    pilot_link.flow = flow;
    next();
}

static void garage_save_review(void) {
    const unsigned parent[] = {102002, 100002, 101001, 104000, 0, 100004};
    Campaign saved = c;
    TcFlow flow = pilot_link.flow;
    PointPanel p = {.code = P_INVITE,
                    .advice = P_INVITE,
                    .ui = {.count = 1,
                           .flags = PV_CHOOSE,
                           .rows = {{.id = {{1, 2, 3, 4}}, .when = "17 Dec 26 12:15"}}}};
    p.ui.other = p.ui.rows[0].id;
    strcpy(p.title[0], "First mission");
    c = (Campaign){.mission = 9001,
                   .peer_mission = 9001,
                   .world = true,
                   .library = true,
                   .room = 79,
                   .points = &p,
                   .point_advice = true};
    pilot_link.flow = (TcFlow){.accepted = true, .room = c.room};
    panel_lobby = LOBBY_UNKNOWN;
    screen_init(XML_VIEW, "01_GarageTopMenu", parent, 6);
    for (int j = 0; j < 5; ++j)
        next();
    CHECK(!core.owner && !core.frame.save_review); /* Not yet linked. */
    c.linked = c.crew_present = true;
    panel_lobby = LOBBY_STORE;
    for (int j = 0; j < 5; ++j)
        next();
    CHECK(!core.owner && !core.frame.save_review);
    /* A mounted garage is positive evidence even without a world
       sample or lobby callback. The same signal feeds the toast. */
    panel_lobby = LOBBY_UNKNOWN;
    panel_quiet = true;
    c.world = false;
    c.points = NULL;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Wingmate connected: Pilot 0"));
    c.points = &p;
    setd(view, LIST_FOCUS, 2);
    for (int j = 0; j < 5; ++j)
        next();
    CHECK(core.automatic_review && core.menu.page == WING_CONFIRM_POINT);
    CHECK(word(LIST_FOCUS) == position("NOT NOW") && position("ACCEPT") > 0);
    CHECK(position("AC6 REOPENS ON EXIT") < position("ACCEPT"));
    click("NOT NOW");
    CHECK(!core.owner && word(LIST_FOCUS) == 2);
    for (int j = 0; j < 6; ++j)
        next();
    CHECK(!core.owner && !core.frame.save_review); /* No repeat while still pending. */

    p.ui.other = (PointID){0};
    p.code = p.advice = P_SAFE;
    next();
    p.code = p.advice = P_INVITE;
    p.ui.other = p.ui.rows[0].id;
    for (int j = 0; j < 5; ++j)
        next();
    press("ACCEPT");
    p.code = p.advice = P_SAFE;
    p.ui.other = (PointID){0};
    CHECK(!process() && !core.owner); /* A withdrawn offer cannot become a local request. */
    p.code = p.advice = P_INVITE;
    p.ui.other = p.ui.rows[0].id;
    for (int j = 0; j < 5; ++j)
        next();
    press("ACCEPT");
    CHECK(process() == CAMPAIGN_RECOVER_FIRST);
    p.code = p.advice = P_EXIT;
    p.ui.flags = PV_EXIT | PV_CANCEL;
    p.ui.mine = p.ui.other;
    next();
    next();
    CHECK(position("QUIT AC6 NORMALLY") && position("TANDEM WILL REOPEN AC6"));
    press("WITHDRAW");
    CHECK(process() == CAMPAIGN_NO_ROLLBACK);
    end();
    panel_quiet = false;
    c = saved;
    pilot_link.flow = flow;
    next();
}

static void review_notice(void) {
    Campaign prev = c;
    panel_cue = CUE_NONE;
    c.mission = c.peer_mission = 9001;
    c.epoch++;
    c.host = true;
    panel_offer = (StoryOffer){.stage = CARD_LIST,
                               .suggestion = "Wingman suggests: Test route. Select to agree."};
    next();
    next();
    CHECK(core.frame.notice_key && !core.frame.prompt
          && equal16(core.frame.notice, panel_offer.suggestion));
    uint64_t first = core.frame.notice_key;
    toast_on = 1;
    toast_step();
    CHECK(!sample(6200, false));
    CHECK(core.frame.notice_key == first && !core.accepted);
    toast_on = 0;
    CHECK(!sample(400, false));
    toast_step();
    next();
    CHECK(core.accepted && !sample(3600, false) && !core.frame.notice[0]);
    CHECK(!sample(13800, false) && !core.frame.notice[0]);
    c.host = false;
    panel_offer = (StoryOffer){.mission = 2080,
                               .stage = CARD_PROPOSED,
                               .ticket = 19,
                               .in_list = true,
                               .route = true,
                               .name = "Test route"};
    next();
    next();
    CHECK(equal16(core.frame.notice, "Host's route: Test route. Select it to agree.")
          && !core.frame.prompt);
    panel_offer.ready = true;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "Route selected: Test route. Waiting for wingman. Back cancels."));
    /* The only visible second confirmation is an actual backup opt-out. */
    panel_offer.save = CARD_NO_BACKUP;
    panel_offer.prompt = 567;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "No shared backup yet. Select again to continue without one. Back cancels."));
    CHECK(core.frame.prompt == 567 && !ac_notice_current(567));
    toast_on = 1;
    toast_step();
    next();
    next();
    toast_step();
    CHECK(!ac_notice_current(567));
    toast_on = 0;
    next();
    toast_step();
    next();
    toast_step();
    next();
    toast_step();
    CHECK(!ac_notice_current(567));
    next();
    toast_step();
    next();
    toast_step();
    CHECK(ac_notice_current(567) && !ac_notice_current(568));
    /* Same caption and row, new local vote: even a delayed key must
       see the new notice before it can be a confirmation. */
    panel_offer.prompt = 568;
    next();
    CHECK(!ac_notice_current(567));
    next();
    toast_step();
    CHECK(!ac_notice_current(568));
    CHECK(!sample(940, false));
    toast_step();
    CHECK(!ac_notice_current(568));
    CHECK(!sample(410, false));
    toast_step();
    CHECK(ac_notice_current(568));
    toast_on = 1;
    toast_step();
    CHECK(!ac_notice_current(568));
    toast_on = 0;
    CHECK(!sample(410, false));
    toast_step();
    CHECK(!sample(420, false));
    toast_step();
    CHECK(ac_notice_current(568));
    CHECK(!sample(410, true) && !ac_notice_current(568));
    CHECK(!sample(7100, false) && !core.frame.notice[0] && !ac_notice_current(568));
    panel_offer.ready = panel_offer.partner_ready = true;
    panel_offer.save = CARD_SAVING;
    panel_offer.prompt = 0;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Saving shared progress... Back cancels mission selection."));
    CHECK(!core.frame.prompt);
    /* The mission selection used to mask a stopped backup service with
       "Saving..." on one machine and a generic second vote on the other. */
    PointPanel outage = {.code = P_LOCAL_QUIET, .advice = P_LOCAL_QUIET};
    const PointPanel *prior_panel = c.points;
    c.points = &outage;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Your backup service is not responding. Back cancels."));
    CHECK(!core.frame.prompt);
    outage.code = outage.advice = P_PEER_QUIET;
    next();
    next();
    CHECK(equal16(core.frame.notice, "No backup reply from your wingman. Back cancels."));
    panel_offer.save = CARD_NO_BACKUP;
    panel_offer.prompt = 690;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "No backup reply from wingman. Select again to skip backup. Back cancels."));
    CHECK(core.frame.prompt == 690);
    outage.code = outage.advice = P_LOCAL_QUIET;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "Your backup service is offline. Select again to skip backup. Back cancels."));
    CHECK(core.frame.prompt == 690);
    outage.code = outage.advice = P_REVIEW_INTERRUPTED;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Check Load Earlier Save in CO-OP before deploying."));
    CHECK(!core.frame.prompt && !ac_notice_current(690));
    c.points = prior_panel;
    panel_offer.prompt = 569;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "No shared backup yet. Select again to continue without one. Back cancels."));
    CHECK(core.frame.prompt == 569 && !ac_notice_current(568));
    panel_offer.save = CARD_SKIP_SENT;
    panel_offer.prompt = 0;
    next();
    next();
    CHECK(equal16(core.frame.notice,
                  "Waiting for wingman to agree to continue without a backup. Back cancels."));
    CHECK(!core.frame.prompt);
    panel_offer = (StoryOffer){0};
    next();
    toast_step();
    c = prev;
    puts("Native selection: one-shot busy toast and route receipt; only a visible backup opt-out "
         "requires another choice.");
}

static unsigned offered, received, cleared, late_ms;

static void record_advice(const char *key, int64_t a, int64_t b, int64_t detail) {
    if (strcmp(key, "ui.advice"))
        return;
    CHECK(a && detail >= 0);
    if (b == 0)
        cleared++;
    else if (b == 1)
        offered++;
    else {
        CHECK(b == 2);
        received++;
        late_ms = (unsigned)detail;
    }
}

static void advice(void) {
    Campaign prev = c;
    c.mission = c.peer_mission = 9001;
    c.epoch++;
    c.report = record_advice;
    c.point_advice = true;
    panel_cue = CUE_NONE;
    for (unsigned k = 1; k < ISSUE_COUNT; k++) {
        panel_issue = (enum StoryIssue)k;
        const char *line = squad_warning(&c);
        CHECK(line && *line && strlen(line) < AC_LINE && !strstr(line, "F2")
              && !strstr(line, "R3"));
        next();
        next();
        CHECK(core.frame.notice_key && equal16(core.frame.notice, line));
    }
    /* AC6 owns the toast for longer than the whole nominal display
       interval. The callback is alive but hasn't consumed the issue. */
    panel_issue = ISSUE_RECORDS;
    toast_on = 1;
    next();
    next();
    toast_step();
    uint64_t first = core.frame.notice_key;
    CHECK(first && !sample(15700, false));
    toast_step();
    CHECK(core.frame.notice_key == first && !received && !core.accepted);
    toast_on = 0;
    next();
    toast_step();
    CHECK(!core.accepted);
    next();
    toast_step();
    next();
    CHECK(received == 1 && late_ms > 15700 && core.accepted);
    CHECK(!sample(3100, false) && core.frame.notice_key == first);
    CHECK(!sample(500, false) && !core.frame.notice[0]);
    CHECK(!sample(9100, false) && core.frame.notice_key && core.frame.notice_key != first);
    /* A receipt for the previous generation cannot consume a replacement. */
    toast_step();
    panel_issue = ISSUE_UNLOCKS;
    next();
    next();
    CHECK(received == 2 && !core.accepted);
    CHECK(!sample(7200, true) && !core.frame.notice[0]);
    CHECK(!sample(180, false) && core.frame.notice[0]);
    toast_on = 1;
    toast_step();
    next();
    panel_issue = ISSUE_NONE;
    next();
    toast_on = 0;
    CHECK(!sample(23000, false));
    toast_step();
    next();
    CHECK(!core.frame.notice[0] && !core.frame.notice_key && received == 2
          && cleared == offered - 1);
    /* A new, protected point only, never an old title or incomplete row. */
    PointPanel p = {.code = P_SAFE, .advice = P_SAFE, .saved_at = c.now};
    c.points = &p;
    p.ui.count = 1;
    p.ui.rows[0].id.b[0] = 29;
    p.ui.flags = PV_PROTECTED;
    next();
    next();
    CHECK(!core.frame.notice_key);
    p.ui.flags |= PV_CURRENT;
    next();
    next();
    CHECK(core.frame.notice_key
          && equal16(core.frame.notice, "Point saved. Both campaign records match."));
    /* A live Windows run entered/exited recap twelve times during
       display stalls. One point must still be one announcement. */
    unsigned before = signals;
    toast_step();
    panel_quiet = true;
    for (unsigned j = 0; j < 12; j++) {
        panel_lobby = LOBBY_DESIGN;
        next();
        toast_step();
        panel_lobby = LOBBY_GARAGE;
        next();
        next();
        toast_step();
    }
    CHECK(received == 3 && signals == before + 1);
    p.ui.rows[0].id.b[0]++;
    p.saved_at = c.now;
    next();
    next();
    toast_step();
    next();
    CHECK(received == 4 && signals == before + 2);
    panel_quiet = false;
    panel_lobby = LOBBY_UNKNOWN;
    CHECK(!sample(12600, false) && !core.frame.notice[0]);
    p.code = P_DIFFER;
    next();
    next();
    CHECK(!core.frame.notice[0]);
    p.advice = P_DIFFER;
    next();
    next();
    CHECK(core.frame.notice_key);
    panel_issue = ISSUE_RECORDS;
    next();
    next();
    CHECK(core.advice == ISSUE_RECORDS);
    p.advice = p.code = P_DAMAGED;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Co-op save failed verification. No new point saved."));
    panel_issue = ISSUE_NONE;
    c = prev;
    next();
    puts("Native advice: all impediments; 15 s stock priority, receipt generation, replacement, "
         "resolution and fresh-point gates.");
}

static void title_pairing(void) {
    Campaign saved = c;
    c.mission = c.peer_mission = -1;
    c.world = false;
    c.epoch++;
    panel_cue = CUE_NONE;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Checking both games."));
    panel_cue = CUE_PAIRED;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Paired with Pilot 0."));
    panel_offer = (StoryOffer){.mission = 2010, .stage = CARD_PROPOSED, .name = "Contract"};
    panel_cue = CUE_DIFFER_LIST;
    next();
    next();
    CHECK(equal16(core.frame.notice, "Select a mission available to both pilots."));
    panel_cue = CUE_NONE;
    panel_offer = (StoryOffer){0};
    PointPanel points = {.code = P_TITLE, .ui = {.count = 5, .flags = PV_CHOOSE, .listed = 1}};
    for (unsigned i = 0; i < 5; i++) {
        PointRow *r = &points.ui.rows[i];
        r->count = 15 - i;
        r->id = (PointID){{0x30 + i, 0x59, 0x29, 0xb3}};
        strcpy(r->when, "17 Dec 26 11:59");
    }
    points.ui.other = points.ui.rows[1].id;
    strcpy(points.title[0], "First mission");
    strcpy(points.title[1], "Second mission");
    strcpy(points.title[3], "Destroy the Ice Worm");
    strcpy(points.title[4], "Eliminate \"Honest\" Brute");
    points.ui.rows[1].cycle = 1;
    c.points = &points;
    screen_init(MENU_VIEW, "01_070_CommandList", title, 6);
    next();
    click("CO-OP");
    click("LOAD EARLIER SAVE");
    CHECK(rows(vec()) == 7 && word(LIST_FOCUS) == position("FIRST MISSION"));
    CHECK(position("17 DEC 11:59") == 3);
    CHECK(position("11:59 ICE WORM") == 4 && position("\"HONEST\" BRUTE") == 5);
    strcpy(points.title[2], "Underground Exploration – Depth 2");
    next();
    next();
    CHECK(position("11:59 DEPTH 2") == 3);
    strcpy(points.title[2], "Underground Exploration: Depth 3");
    next();
    next();
    CHECK(position("11:59 DEPTH 3") == 3);
    click("REQUESTED: 11:59");
    CHECK(word(LIST_FOCUS) == position("NOT NOW") && position("WINGMATE: LOAD SAVE?") == 0);
    CHECK(position("17 DEC 26 11:59") == 2 && position("PROGRESS AND PURCHASES") == 4);
    click("NOT NOW");
    CHECK(word(LIST_FOCUS) == position("REQUESTED: 11:59"));
    click("REQUESTED: 11:59");
    CHECK(word(LIST_FOCUS) == position("NOT NOW"));
    press("ACCEPT");
    /* Identical description, different actual 128-bit receipt. */
    points.ui.rows[1].id.b[15] = 42;
    unsigned stale = core.rejected;
    CHECK(!process() && core.rejected == stale + 1 && position("SAVE UNAVAILABLE") == 0);
    click("GO BACK");
    CHECK(word(LIST_FOCUS) == position("BACK"));
    click("FIRST MISSION");
    press("REQUEST LOAD");
    CHECK(process() == CAMPAIGN_RECOVER_FIRST);
    end();
    c = saved;
    panel_quiet = true;
    panel_lobby = LOBBY_GARAGE;
    c.mission = 9001;
    for (int i = 0; i < 2; i++) {
        clock_ms += 160;
        c.now = clock_ms;
        pilot_link.flow.last_seen = c.now;
        CHECK(!squad_tick(&core, &dev, &pilot_link, &c, clock_ms, "", "OK", "Recovery unavailable.",
                          false));
    }
    CHECK(equal16(core.frame.notice, "Recovery unavailable."));
    panel_quiet = false;
    panel_lobby = LOBBY_UNKNOWN;
    c = saved;
}

#include "tests/ui/stock_widgets.h"
#include "tests/ui/spectator_hud.h"
#include "tests/network/native_sessions.inc"
#include "tests/ui/library_ui.inc"

int main(void) {
    game = (AcRetail){.base = IMAGE_BASE,
                      .read = inspect_data,
                      .init = init,
                      .finish = finish,
                      .push = push,
                      .release = release,
                      .reserve = reserve,
                      .bind = bind,
                      .help = help,
                      .assign = wide,
                      .writable = writable,
                      .clock = tick};
    atomic_store(&features, AC_LISTS | AC_TOAST);
    core.features = AC_LISTS | AC_TOAST;
    pilot_link.available = pilot_link.online = true;
    pilot_link.count = 7;
    for (unsigned i = 0; i < pilot_link.count; i++) {
        pilot_link.roster[i].id = 1010 + i;
        pilot_link.roster[i].online = true;
        snprintf(pilot_link.roster[i].name, sizeof pilot_link.roster[i].name, "Pilot %u", i);
    }
    api();
    negative();
    title_flow();
    garage();
    pause_page();
    notices();
    garage_arrival_notice();
    garage_save_review();
    review_notice();
    advice();
    title_pairing();
    title_stamp_test();
    contact_test();
    spectator_hud_test();
    native_sessions();
    library_ui_test();
    CHECK(!outstanding && !noted);
    printf("Native UI: %u binds; %u toast calls (%u supplied); %u stale actions refused.\n",
           painted, returned, signals, core.rejected);
    return 0;
}
