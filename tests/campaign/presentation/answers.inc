static int choose(unsigned i, int id, int value, int answer) {
    select_rig(i);
    TalkResult r = {.type = 2, .value = value};
    coordinate_dialog(bridge.active, id, &r, answer);
    save_rig();
    return r.value;
}

static void dialog_test(void) {
    flight(2025);
    for (unsigned i = 0; i < 2; i++) {
        assert(choose(i, 58, 1, 0) == 1);
        assert(choose(i, 58, 0, i + 1) == 1);
    }
    spin(10);
    assert(choose(0, 58, 0, 1) == 1 && choose(1, 58, 0, 2) == 1);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(5);
    assert(!choose(0, 58, 0, 1) && !choose(1, 58, 0, 2));
    assert(choose(0, 22, 1, 0) == 1 && choose(1, 22, 2, 0) == 1);
    assert(choose(1, 22, 2, 0) == 2);
    flight(2170);
    for (unsigned i = 0; i < 2; i++) {
        choose(i, 58, 1, 0);
        choose(i, 58, 0, 2);
    }
    spin(8);
    assert(!choose(0, 58, 0, 2) && !choose(1, 58, 0, 2));
    flight(2025);
    for (unsigned i = 0; i < 2; i++) {
        choose(i, 58, 1, 0);
        choose(i, 58, 0, i + 1);
    }
    spin(5);
    cycle(CAMPAIGN_DECLINE, 0);
    spin(3);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(7);
    assert(choose(0, 58, 0, 1) == 1 && choose(1, 58, 0, 2) == 1);
    cycle(CAMPAIGN_RETRY, 0);
    spin(4);
    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
    spin(8);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1);
    puts("dialogs: wait, local disagreement, explicit replacement, release once, agreement");
}
