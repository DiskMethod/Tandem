/* Exercise intervals not modeled by static panel fixtures. */
#include "tests/ui/arena_fixture.h"

static void activity_pair(unsigned role, uint16_t id) {
    reset();
    spin(8);
    memset(menus_by_role, 0, sizeof menus_by_role);
    memset(panels, 0, sizeof panels);
    for (unsigned i = 0; i < 2; i++) {
        enter(rigs + i, 9001, i);
        peers[i] = (WingLink){.available = true,
                              .online = true,
                              .flow = {.accepted = true, .host = !i, .room = 257},
                              .peer = {.id = 2 - i}};
        strcpy(peers[i].peer.name, i ? "Heron" : "Kite");
    }
    spin(8);
    refresh(0, NULL);
    refresh(1, NULL);
    enter(rigs + !role, id, 3);
    spin(10);
}

static void lobby(unsigned role, enum StoryLobby place) {
    atomic_store(&rigs[role].mail.lobby, (clock_ms << 8) | place);
}

static void clock_advance(unsigned ms) {
    clock_ms += ms;
    rigs[0].c.now = rigs[1].c.now = clock_ms;
}

static void wait_ready(unsigned i, uint16_t id) {
    CoMenu *m = menus_by_role + i;
    WingPanel *p = panels + i;
    activity_pair(i, id);
    refresh(i, NULL);
    assert(p->hidden && m->recap_pending && !m->recap_until);
    clock_advance(9000);
    for (unsigned layer = 0; layer < 7; layer++) {
        Fixture *f = rigs + i;
        lobby(i, layer == 0 ? LOBBY_STORE : layer == 1 ? LOBBY_DESIGN : LOBBY_GARAGE);
        f->cache.me.film = layer == 2;
        f->cache.me.reel.phase = layer == 3 ? REEL_PLAY : REEL_IDLE;
        f->cache.input.reader.local = layer == 4;
        f->cache.input.reader.waiting = layer == 5;
        f->cache.me.pending = layer == 6 ? 2020 : 0;
        refresh(i, NULL);
        assert(m->recap_pending && !m->recap_until && p->hidden);
        clock_advance(100);
    }
    rigs[i].cache.me.pending = 0;
    lobby(i, LOBBY_GARAGE);
    refresh(i, "Important message");
    assert(!p->hidden && strstr(p->hint, "Important message") && m->recap_pending);
    clock_advance(5600);
    lobby(i, LOBBY_GARAGE);
    refresh(i, NULL);
    assert(!m->recap_pending && !p->hidden && p->compact && !p->offer.stage && !p->rows
           && !p->mark);
    assert(strstr(p->hint, story_personal_name(id)) && m->recap_until == clock_ms + 3200);
    clock_advance(3199);
    lobby(i, LOBBY_GARAGE);
    refresh(i, NULL);
    assert(!p->hidden && !p->page && !p->rows && !p->offer.stage);
    clock_advance(1);
    lobby(i, LOBBY_GARAGE);
    refresh(i, NULL);
    assert(p->hidden && !m->recap_pending);
    /* A long solo break must not renew timers or show a passive invitation. */
    clock_advance(600000);
    lobby(i, LOBBY_GARAGE);
    refresh(i, NULL);
    assert(p->hidden && !m->recap_pending && !m->page);
    arena_input(i, NAV_OPEN);
    assert(p->page && !p->hidden && strstr(p->summary, story_personal_name(id)));
    arena_input(i, NAV_BACK);
    assert(p->hidden && !p->page);
    /* Losing an already-away pilot informs once. No new choice or input grab. */
    rigs[i].c.linked = false;
    refresh(i, NULL);
    assert(!p->hidden && p->compact && strstr(p->hint, "disconnected") && !p->rows);
    clock_advance(3600);
    lobby(i, LOBBY_GARAGE);
    refresh(i, NULL);
    assert(p->hidden && m->quiet_reconnect);
}

static void manual(unsigned i, uint16_t id, unsigned mode) {
    activity_pair(i, id);
    CoMenu *m = menus_by_role + i;
    WingPanel *p = panels + i;
    if (mode <= 2) {
        menu_page(m, mode == 0 ? WING_MISSION : mode == 1 ? WING_POINTS : WING_CONFIRM_POINT);
        refresh(i, NULL);
        assert(m->page == WING_ACTIVE && p->page == WING_ACTIVE && !p->offer.stage);
        assert(strstr(p->summary, story_personal_name(id)) && !m->recap_pending);
        arena_input(i, NAV_BACK);
        assert(p->hidden && !m->page);
    } else {
        refresh(i, NULL);
        assert(m->recap_pending);
        if (mode == 3)
            peers[i].peer.id += 100;
        if (mode == 4)
            peers[i].flow.room = rigs[i].c.room = 999;
        if (mode == 5)
            enter(&rigs[i], 2020, 7);
        if (mode == 6)
            enter(&rigs[i], id, 8);
        if (mode == 7)
            arena_input(i, NAV_OPEN);
        if (mode == 8)
            peers[i].flow.conflict = true;
        if (mode == 9)
            peers[i].flow.incompatible = true;
        if (mode == 3 || mode == 4)
            rigs[i].c.peer_mission = 9001;
        lobby(i, LOBBY_GARAGE);
        refresh(i, NULL);
        assert(!m->recap_pending && !m->recap_until);
        assert(!strstr(p->hint, "Wingmate: "));
        if (mode == 6)
            assert(p->hidden && !p->page);
    }
}

int main(void) {
    install_test();
    unsigned cases = 0;
    for (unsigned j = 0; j < 2; j++)
        for (unsigned k = 0; k < 25; k++)
            for (unsigned pad_index = 0; pad_index < 2; pad_index++) {
                pad = pad_index != 0;
                uint16_t id = k < 16    ? 9400 + k + (k >= 7)
                              : k < 23  ? 9200 + k - 16
                              : k == 23 ? 9100
                                        : 9407;
                wait_ready(j, id);
                cases++;
                for (unsigned m = 0; m < 10; m++) {
                    manual(j, id, m);
                    cases++;
                }
            }
    printf("Passed %u handoff controls incl. delayed lobby, 3199/3200ms, long absence, stale "
           "subpages, "
           "movie, reading, conflicts, change of friend or room. No action dispatched.\n",
           cases);
    assert(cases == 1100);
    story_uninstall();
    return 0;
}
