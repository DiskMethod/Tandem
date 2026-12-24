#ifndef TEST_ARENA_FIXTURE_H
#define TEST_ARENA_FIXTURE_H
/* Real story state machines plus the real F2 model. Steam presence,
   input samples and AC6's menus and mission journal are only fixtures.
   No file I/O, player data, game or renderer. */
#include "tests/campaign/fixture.h"
#include "ui/menu.h"
#include "pilot/camera/spectator.h"
#include "pilot/pilot.h"

static WingLink peers[2];
static CoMenu menus_by_role[2];
static WingPanel panels[2];
static unsigned fights, panels_shown, passive, lists, losses, returns, orders, negative;
static unsigned observed[4][4];
static bool pad;
static uint64_t arena_user;

uint64_t wing_owner(void) {
    return arena_user;
}

bool wing_switch(WingLink *l, uint64_t expected, bool old_host) {
    (void)l;
    (void)expected;
    (void)old_host;
    abort();
}

bool assembly_callsign(const Campaign *c, bool guest, char *out, size_t size) {
    assert(c && guest);
    snprintf(out, size, "%s", c->host ? "Kite" : "Heron");
    return true;
}

bool player_linked(void) {
    return true;
}

bool recovery_gauge(uint64_t n, unsigned *ap, unsigned *max, unsigned *acs) {
    (void)n;
    *ap = 5000;
    *max = 9800;
    *acs = 0;
    return true;
}

unsigned camera_marker(ContactMark *out) {
    (void)out;
    return 0;
}

bool wing_connect(WingLink *l, unsigned i, uint64_t peer, bool host) {
    (void)l;
    (void)i;
    (void)peer;
    (void)host;
    abort();
}

bool wing_overlay(void) {
    return false;
}

void wing_leave(WingLink *l) {
    (void)l;
    abort();
}

void cockpit_note(const char *s, unsigned ms) {
    assert(s && *s && ms);
}

static void refresh(unsigned j, const char *notice_text) {
    select_rig(j);
    Campaign *c = &active->c;
    WingLink *l = peers + j;
    CoMenu *m = menus_by_role + j;
    WingPanel *v = panels + j;
    arena_user = 1 + j;
    if (c->linked)
        l->flow.last_seen = c->now;
    menu_sessions(m, l, c);
    menu_draw(m, l, c, story_status(), "Session", notice_text, pad, v);
    if (story_personal(c->mission) && !m->page) {
        assert(v->compact && v->hidden && !v->rows && !v->mark && !v->capacity);
        assert(!v->offer.stage && !v->decision.kind);
        passive++;
    }
    save_rig();
}

static void arena_input(unsigned j, unsigned input) {
    select_rig(j);
    assert(!menu_input(menus_by_role + j, peers + j, &active->c, panels + j, input));
    save_rig();
    refresh(j, NULL);
}

static void solo_card(unsigned j, bool both) {
    refresh(j, "Connection update");
    WingPanel *v = panels + j;
    assert(v->hidden && !v->page);
    arena_input(j, NAV_OPEN);
    assert(v->page == WING_ACTIVE && !v->compact && !v->hidden && v->rows
           && strstr(v->head, "Arena"));
    if (!rigs[j].c.linked)
        assert(strstr(v->summary, "Disconnected"));
    else if (both)
        assert(strstr(v->summary, "Arena"));
    for (unsigned i = 0; i < v->rows; i++)
        assert(strcmp(v->label[i], "Mission") && strcmp(v->label[i], "Load earlier save")
               && strcmp(v->label[i], "Retry checkpoint")
               && strcmp(v->label[i], "Return to garage"));
    arena_input(j, NAV_BACK);
    assert(v->hidden && !v->page);
    panels_shown++;
}

static unsigned facts(unsigned j, PointBook *book) {
    select_rig(j);
    return story_point_facts(&active->c, book);
}

static void check_solo(void) {
    for (unsigned j = 0; j < 2; j++) {
        PointBook book;
        assert(!facts(j, &book) && !(book.available | book.locked | book.cleared));
        assert(!story_approved(&active->c) && !story_decision(&active->c).kind);
        assert(!active->launches && !active->retirements && !active->controls.wait);
        assert(!active->controls.skip && !active->controls.cue_scope && !active->controls.activity);
        assert(!active->pauses && !story_point_awards());
        assert(!story_retire_pending());
    }
}

static void garage(unsigned i, unsigned stamp) {
    Fixture *f = rigs + i;
    enter(f, 9001, stamp);
    f->c.mission_view = (uintptr_t)f->view;
    put32(f->view, 0x5c4, 1);
}

static void matching(PointBook *prior, bool first) {
    for (unsigned i = 0; i < 2; i++) {
        PointBook b;
        unsigned flags = facts(i, &b);
        assert((flags & (PR_LIST | PR_GARAGE | PR_BOOKS | PR_WRITING))
               == (PR_LIST | PR_GARAGE | PR_BOOKS));
        if (first && !i)
            *prior = b;
        assert(b.cleared == prior->cleared && b.available == prior->available
               && b.locked == prior->locked && b.chapter == prior->chapter
               && b.cycle == prior->cycle);
        lists++;
    }
}

static void itinerary(unsigned a, unsigned b, unsigned mode) {
    unsigned who = (a + 3 * b + mode) & 1u, back = (a + b / 3 + mode / 2) & 1u;
    const Match pair[] = {arena_matches[a], arena_matches[b]};
    memset(menus_by_role, 0, sizeof menus_by_role);
    memset(panels, 0, sizeof panels);
    pad = ((mode + a) & 1u) != 0;
    reset();
    spin(8);
    for (unsigned i = 0; i < 2; i++) {
        /* The peer activity is communicated. The arena opponent index is
           intentionally never written into the campaign book. */
        assert(arena_opponent(pair[i].mission, pair[i].opponent));
        garage(i, i);
        put32(rigs[i].entries[0], 0, 2);
        peers[i] = (WingLink){.available = true,
                              .online = true,
                              .flow = {.accepted = true, .host = !i, .room = 257},
                              .peer = {.id = 2 - i}};
        strcpy(peers[i].peer.name, i ? "Heron" : "Kite");
    }
    spin(10);
    PointBook before = {0};
    matching(&before, true);
    for (unsigned i = 0; i < 2; i++) {
        refresh(i, NULL);
        arena_input(i, NAV_OPEN);
        assert(panels[i].page);
    }
    /* A garage menu open before entry must not follow the player. */
    enter(&rigs[who], pair[who].mission, 2);
    spin(6);
    check_solo();
    solo_card(who, false);
    if (mode == 1 || mode == 3) {
        rigs[0].c.linked = rigs[1].c.linked = false;
        clock_ms += 300304;
        spin(7);
        check_solo();
        solo_card(who, false);
        losses++;
    }
    enter(&rigs[!who], pair[!who].mission, 3);
    spin(8);
    cycle(CAMPAIGN_PAUSE, CAMPAIGN_SKIP);
    spin(4);
    check_solo();
    solo_card(0, true);
    solo_card(1, true);
    if (mode == 2) {
        rigs[0].c.linked = rigs[1].c.linked = false;
        spin(6);
        check_solo();
        solo_card(0, true);
        solo_card(1, true);
        losses++;
    }
    if (mode == 1 || mode == 2)
        rigs[0].c.linked = rigs[1].c.linked = true;
    spin(9);
    check_solo();
    solo_card(0, true);
    solo_card(1, true);
    fights += 2;
    /* Test the main garage separately from a highlighted mission. */
    bool list = ((a / 3 + b + mode) & 1u) != 0;
    garage(back, 4);
    if (!list)
        rigs[back].c.mission_view = 0;
    spin(7);
    check_solo();
    atomic_store(&rigs[back].mail.lobby, (clock_ms << 8) | (list ? LOBBY_SORTIE : LOBBY_GARAGE));
    refresh(back, NULL);
    assert(panels[back].compact);
    bool visible = !panels[back].hidden && !panels[back].offer.stage
                   && strstr(panels[back].hint, mode == 3 ? "disconnected" : "Arena");
    uint64_t since = menus_by_role[back].recap_until;
    assert(since == rigs[back].c.now + 3200);
    spin(28);
    atomic_store(&rigs[back].mail.lobby, (clock_ms << 8) | (list ? LOBBY_SORTIE : LOBBY_GARAGE));
    refresh(back, NULL);
    bool quiet = panels[back].hidden;
    arena_input(back, NAV_OPEN);
    assert(panels[back].page);
    bool requested = strstr(panels[back].summary, mode == 3 ? "Reconnecting" : "Arena") != NULL;
    arena_input(back, NAV_BACK);
    unsigned lane = (list ? 1u : 0u) | (mode == 3 ? 2u : 0u);
    observed[lane][0]++;
    observed[lane][1] += visible;
    observed[lane][2] += quiet;
    observed[lane][3] += requested;
    if (!list) {
        rigs[back].c.mission_view = (uintptr_t)rigs[back].view;
        spin(5);
    }
    solo_card(!back, false);
    check_solo();
    returns++;
    if (mode == 3)
        rigs[0].c.linked = rigs[1].c.linked = true;
    spin(8);
    check_solo();
    refresh(back, NULL);
    refresh(!back, NULL);
    /* Exercise writer gating on the second return. */
    put32(rigs[!back].flow, 0xcc4, 1);
    garage(!back, 5);
    spin(12);
    refresh(0, NULL);
    refresh(1, NULL);
    PointBook waiting;
    assert(!(facts(!back, &waiting) & PR_BOOKS));
    put32(rigs[!back].flow, 0xcc4, 0);
    spin(12);
    matching(&before, false);
    /* A mismatched actual campaign bit still has to matter. */
    put32(rigs[!back].entries[2], 0, 2);
    spin(8);
    for (unsigned i = 0; i < 2; i++) {
        assert(!(facts(i, &waiting) & PR_BOOKS));
        negative++;
    }
    put32(rigs[!back].entries[2], 0, 1);
    spin(8);
    matching(&before, false);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(4);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(9);
    for (unsigned i = 0; i < 2; i++) {
        assert(rigs[i].launches == 1 && rigs[i].cache.post);
        enter(&rigs[i], 2020, 6 + i);
    }
    spin(10);
    assert(admitted(0) && admitted(1));
    orders++;
}

int arena_itineraries(void) {
    install_test();
    const unsigned n = sizeof arena_matches / sizeof *arena_matches;
    assert(n == 41);
    for (unsigned i = 0; i < n; i++)
        for (unsigned j = 0; j < n; j++)
            for (unsigned mode = 0; mode < 4; mode++)
                itinerary(i, j, mode);
    printf(
        "Arena: %u matching starts / %u personal activities / %u link-loss cases / %u first "
        "returns. "
        "%u passive samples, %u requested cards, %u matching book reads and %u mismatch holds.\n",
        orders, fights, losses, returns, passive, panels_shown, lists, negative);
    assert(orders == n * n * 4 && fights == orders * 2 && losses == 3 * n * n);
    for (unsigned j = 0; j < 4; j++) {
        printf("lane %u: total %u recap %u quiet %u requested %u\n", j, observed[j][0],
               observed[j][1], observed[j][2], observed[j][3]);
        assert(observed[j][0] && observed[j][0] == observed[j][1]
               && observed[j][0] == observed[j][2] && observed[j][0] == observed[j][3]);
    }
    story_uninstall();
    return 0;
}

#endif
