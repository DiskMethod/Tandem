static void retry_test(void) {
    flight(2010);
    for (unsigned i = 0; i < 2; i++)
        set_checkpoint(&rigs[i], 911);
    spin(4);
    cycle(CAMPAIGN_RETRY, 0);
    spin(5);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(0, CAMPAIGN_CONFIRM);
    spin(12);
    assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
    flight(2010);
    for (unsigned i = 0; i < 2; i++)
        set_checkpoint(&rigs[i], 911);
    rigs[1].c.engine = false;
    spin(4);
    cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
    spin(12);
    assert(!rigs[0].retries && !rigs[1].retries);
    rigs[1].c.engine = true;
    spin(12);
    assert(rigs[0].cp_retries == 1 && rigs[1].cp_retries == 1);
    flight(2010);
    for (unsigned i = 0; i < 2; i++) {
        set_checkpoint(&rigs[i], 911);
        rigs[i].c.down = true;
    }
    spin(50);
    for (unsigned k = 0; k < 2; k++)
        assert(rigs[k].defeats == 1 && !rigs[k].retries);
    flight(2010);
    set_checkpoint(&rigs[0], 911);
    set_checkpoint(&rigs[1], 910);
    spin(4);
    cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
    spin(12);
    assert(!rigs[0].retries && !rigs[1].retries);
    flight(2010);
    for (unsigned i = 0; i < 2; i++)
        rigs[i].c.down = true;
    spin(30);
    assert(!rigs[0].retries && !rigs[1].retries);
    spin(50);
    for (unsigned k = 0; k < 2; k++)
        assert(rigs[k].defeats == 1 && !rigs[k].retries);
    flight(2010);
    for (unsigned i = 0; i < 2; i++)
        rigs[i].c.down = true;
    spin(15);
    cycle(0, CAMPAIGN_DECLINE);
    spin(70);
    assert(!rigs[0].retries && !rigs[1].retries);
    flight(2010);
    cycle(CAMPAIGN_RETRY, CAMPAIGN_RETRY);
    spin(10);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
    spin(10);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1 && !rigs[0].cp_retries
           && !rigs[1].cp_retries);
    flight(2010);
    set_checkpoint(&rigs[0], 911);
    set_checkpoint(&rigs[1], 910);
    spin(4);
    cycle(0, CAMPAIGN_RESTART);
    spin(6);
    assert(!rigs[0].retries && !rigs[1].retries);
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(10);
    assert(rigs[0].retries == 1 && rigs[1].retries == 1 && !rigs[0].cp_retries
           && !rigs[1].cp_retries);
    puts("retry: matched checkpoint, native defeat without auto-reload, manual full restart "
         "consent");
}
