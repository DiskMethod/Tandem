static void preparation_test(void) {
    test_back_closes_both_preparation_screens();
    menus(1, 0);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(4);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(5);
    for (unsigned i = 0; i < 2; i++) {
        Fixture *f = &rigs[i];
        f->c.mission_view = 0;
        put64(f->view, 0, IMAGE + 0x39c23f8);
        put32(f->view, 0x3bfc, 2020);
        put32(f->view, 0x5c4, 2);
        ptr(f->view, 0xda0, f->rows + 4);
        put64(f->lambda[0], 0, IMAGE + 0x39c2560);
        put32(f->lambda[0], 8, 2020);
    }
    assert(rigs[0].cache.post && rigs[0].cache.post == rigs[1].cache.post);
    rigs[0].mail.confirmed = rigs[0].cache.post;
    for (unsigned j = 0; j < 40; j++) {
        cycle(0, 0);
        select_rig(1);
        if (j == 13)
            put32(active->view, 0x5c4, 0);
        follow_preparation((uintptr_t)active->view, (uintptr_t)active->misc);
        save_rig();
        if (j < 13)
            assert(active->launches == 1);
    }
    assert(rigs[1].launches == 2 && rigs[0].launches == 1);
    puts("preparation: Assembly untouched, one native Sortie prompt, no automatic warning "
         "responses");
}
