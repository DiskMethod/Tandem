/* The stock failure screen belongs only to the failed game. A matching
   failure on both screens must not bury either in a second menu. */
static void split_test(void) {
    StoryTalkCall offer = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 0, 1}};
    StoryTalkCall other = {.code = 225, .argc = 3, .known = 7, .arg = {1, 1, 1}};
    StoryTalkCall clear = {.code = 221, .argc = 3, .known = 7, .arg = {-1, 1, 1}};
    unsigned runs = 0;
    for (unsigned j = 0; j < CONTRACTS; j++)
        for (unsigned i = 0; i < 2; i++) {
            unsigned live = !i, id = contracts[j].id;
            flight(id);
            cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
            spin(6);
            assert(admitted(0) && admitted(1));
            result_command(i, offer, ESD_OFFER);
            spin(8);
            assert(!rigs[live].cache.split_stamp);
            for (unsigned k = 0; k < 2; k++) {
                select_rig(k);
                assert(story_simulation(&active->c) && bridge.active);
            }
            result_command(i, other, ESD_OTHER);
            spin(2);
            assert(!rigs[live].cache.split_held);
            for (unsigned k = 0; k < 2; k++) {
                select_rig(k);
                assert(story_approved(&active->c) && !story_simulation(&active->c));
                assert(!bridge.active && !bridge.moments.armed && bridge.listening);
            }
            spin(12);
            assert(rigs[live].cache.split_held && rigs[live].controls.waiting);
            assert(!rigs[i].cache.split_held && !rigs[i].controls.waiting);
            assert(!rigs[i].retries && !rigs[live].retries);
            result_command(live, offer, ESD_OFFER);
            result_command(live, other, ESD_OTHER);
            spin(6);
            assert(!rigs[live].cache.split_held && !rigs[live].controls.waiting);
            runs++;
        }
    for (unsigned i = 0; i < 2; i++) {
        flight(2010);
        spin(6);
        result_command(i, other, ESD_OTHER);
        spin(9);
        assert(!rigs[!i].cache.split_stamp);
        result_command(i, offer, ESD_OFFER);
        spin(8);
        assert(rigs[!i].cache.split_held);
        result_command(!i, clear, ESD_CLEAR);
        spin(8);
        assert(!rigs[!i].cache.split_held && !rigs[!i].controls.waiting);
        flight(2010);
        spin(5);
        result_command(i, offer, ESD_OFFER);
        result_command(i, other, ESD_OTHER);
        spin(15);
        assert(rigs[!i].cache.split_held);
        unseat(i);
        spin(8);
        assert(rigs[!i].controls.waiting);
        unseat(!i);
        spin(4);
        enter(rigs, 2010, 16);
        enter(rigs + 1, 2010, 29);
        spin(15);
        for (unsigned k = 0; k < 2; k++)
            assert(!rigs[k].cache.split_stamp && !rigs[k].cache.split_held);
    }
    assert(runs == 118);
    printf("Failure: %u one-sided AC6 losses, both roles, no synthetic credit/retry, genuine "
           "result and reload releases.\n",
           runs);
}
