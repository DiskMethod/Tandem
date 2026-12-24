static void encounter_test(void) {
    for (unsigned mission = 0; mission < 2; mission++) {
        flight(mission ? 7930 : 3230);
        encounter_ok = entity_ok = true;
        if (mission)
            cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
        for (unsigned i = 0; i < 2; i++) {
            rigs[i].c.guest = &rigs[i].guest;
            rigs[i].c.synced = true;
        }
        spin(3);
        unsigned kind = mission ? WAVE_REGION : BOSS_SHIELD;
        registering = true;
        assert(!input(1, kind, false));
        assert(input(0, kind, true));
        registering = false;
        spin(4);
        assert(input(1, kind, false));
        registering = true;
        assert(!input(1, kind, false));
        registering = false;
        spin(3);
        assert(!input(1, kind, false));
        registering = true;
        assert(input(0, kind, true));
        registering = false;
        spin(3);
        assert(input(1, kind, false));
        if (!mission)
            continue; /* both Ice Worm AP checks are compound */
        kind = WAVE_COUNT;
        input(1, kind, false);
        input(0, kind, true);
        spin(5);
        assert(!input(1, kind, false)); /* host can't create kills or AP thresholds */
        assert(input(1, kind, true));
        encounter_ok = entity_ok = false;
        spin(3);
        assert(input(1, kind, true));
    }
    puts("encounters: same-slot re-registration, shield, wave, active ownership, genuine AP and "
         "count gates");
}
