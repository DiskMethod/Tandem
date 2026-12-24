static void garage_view(const char *name, uint32_t id) {
    Fixture *f = &rigs[1];
    put64(f->view, 0, IMAGE + STORY_GARAGE);
    put64(f->view, 0x10, IMAGE + STORY_GARAGE + 0x130);
    for (unsigned i = 0; i < 17; i++)
        put16(f->misc, 2 * i, i < strlen(name) ? (uint8_t)name[i] : 0);
    ptr(f->view, 0xce0, f->misc);
    put32(f->view, 0x5c4, 0);
    put32(f->rows[2], 0x10, id);
}

static void parked(unsigned n) {
    for (unsigned j = 0; j < n; j++) {
        cycle(0, 0);
        select_rig(1);
        follow_garage((uintptr_t)active->view, (uintptr_t)active->misc);
        save_rig();
    }
}

static void garage_test(void) {
    menus(1, 0);
    select_rig(1);
    garage_view("01_GarageTopMenu", 102001);
    follow_garage((uintptr_t)active->view, (uintptr_t)active->misc);
    assert(story_lobby() == LOBBY_GARAGE);
    garage_view("01_GarageSubMenu", 102001);
    follow_garage((uintptr_t)active->view, (uintptr_t)active->misc);
    assert(story_lobby() == LOBBY_DESIGN);
    garage_view("01_GarageSubMenu", 103003);
    follow_garage((uintptr_t)active->view, (uintptr_t)active->misc);
    assert(story_lobby() == LOBBY_STORE && !active->launches);
    callback_clock += 600;
    assert(story_lobby() == LOBBY_UNKNOWN);
    menus(1, 0);
    rigs[1].c.mission_view = 0;
    garage_view("01_GarageTopMenu", 100004);
    spin(6);
    cycle(CAMPAIGN_CONFIRM, 0);
    parked(20);
    assert(rigs[1].moves == 1 && rigs[1].launches == 1);
    garage_view("01_GarageSubMenu", 102002);
    parked(12); /* assembly group, never act */
    assert(rigs[1].launches == 1);
    garage_view("01_GarageSubMenu", 104001);
    parked(20);
    assert(rigs[1].moves == 2 && rigs[1].launches == 2);
    put64(rigs[1].view, 0, IMAGE + STORY_LIST);
    rigs[1].c.mission_view = (uintptr_t)rigs[1].view;
    spin(6);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(6);
    assert(rigs[0].launches == 1 && rigs[1].launches == 3);
    puts("garage: resource + local caption, one-shot rows, unrelated assembly left alone");
}
