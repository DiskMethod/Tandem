static void world_test(void) {
    flight(2010);
    assert(admitted(0) && admitted(1));
    input(0, REGION, true);
    rigs[0].drops = 2;
    spin(5);
    assert(input(1, REGION, false));
    assert(!input(1, REGION, false));
    input(1, ACCESS_RATIO, true);
    spin(6);
    assert(input(0, ACCESS_RATIO, false));
    assert(!input(0, ACCESS_RATIO, false));
    input(1, ACCESS_INT, true);
    spin(2);
    rigs[1].c.epoch++;
    spin(5);
    assert(!admitted(0) && !admitted(1) && !rigs[0].mail.active && !rigs[1].mail.active);
    flight(2010);
    assert(!input(0, ACCESS_INT, false));
    rigs[0].c.world = rigs[1].c.world = false;
    assert(!input(0, FILM_END, true));
    spin(3);
    assert(!input(0, FILM_END, true));
    assert(!input(1, FILM_END, false)); /* peer end cannot end the local film */
    assert(!input(1, FILM_END, true));
    spin(2);
    assert(input(0, FILM_END, true));
    assert(input(1, FILM_END, true));
    flight(2020);
    assert(admitted(0));
    enter(&rigs[1], 2025, 1);
    spin(3);
    assert(!admitted(0) && !admitted(1)); /* same map, different variant */
    flight(2080);
    assert(!admitted(0) && !admitted(1));
    cycle(CAMPAIGN_CONFIRM, 0);
    spin(3);
    assert(!admitted(0));
    cycle(0, CAMPAIGN_CONFIRM);
    spin(3);
    assert(admitted(0) && admitted(1));
    flight(2010);
    put8(rigs[0].entries[0], 0, 3);
    spin(5);
    assert(rigs[0].out.credit == 2010 && waiting_result());
    put8(rigs[1].entries[0], 0, 3);
    spin(5);
    assert(rigs[1].out.credit == 2010 && !waiting_result());
    puts("world: peer pulse, Access, no echo, epoch fence, cutscene, variants, consent, local "
         "credit");
}

static bool enter_volume(unsigned peer, unsigned i, bool inside) {
    select_rig(peer);
    const Area *a = story_map(active->c.mission);
    assert(story_boundary(&sensors[a->input + i]));
    bool crossed = run_probe(a, i, inside);
    save_rig();
    return crossed;
}
