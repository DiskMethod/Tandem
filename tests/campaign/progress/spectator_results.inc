/* The pilot's health does not grant or veto campaign credit. The two
   journal readbacks are independent, even after matching result calls. */
static void spectator_result_test(void) {
    unsigned matched = 0, split = 0;
    for (unsigned j = 0; j < CONTRACTS; j++) {
        const Contract *x = &contracts[j];
        if (x->follow || sequence_area(&areas[x->area])->ending)
            continue;
        for (unsigned down = 0; down < 2; down++)
            for (unsigned lag = 0; lag < 3; lag++) {
                flight(x->id);
                cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
                spin(4);
                assert(admitted(0) && admitted(1));
                rigs[down].c.down = true;
                spin(6);
                assert(rigs[down].cache.me.down && !rigs[!down].cache.me.down);
                for (unsigned side = 0; side < 2; side++) {
                    Fixture *f = &rigs[side];
                    put32(f->journal, 8, 1);
                    put32(f->entries[0], 4, x->id);
                    result_command(side, (StoryTalkCall){.code = 218}, ESD_BEGIN);
                    result_clear(side);
                    result_command(
                        side, (StoryTalkCall){.code = 225, .argc = 3, .known = 7, .arg = {0, 1, 1}},
                        ESD_RESULTS);
                }
                spin(4);
                for (unsigned side = 0; side < 2; side++) {
                    assert(rigs[side].out.due == x->id);
                    if (lag != side + 1)
                        put32(rigs[side].entries[0], 0, 3);
                }
                spin(4);
                rigs[down].c.down = false;
                result_garage();
                if (lag) {
                    spin(55);
                    assert(!protectable(0) && !protectable(1));
                    assert(rigs[lag - 1].out.due == x->id && !rigs[2 - lag].out.due);
                    for (unsigned side = 0; side < 2; side++) {
                        select_rig(side);
                        assert(!story_point_awards() || side != lag - 1);
                        assert(pending_other(
                            &(Ballot){.id = x->id == 2030 ? 2020 : 2030, .mode = MODE_STORY}));
                    }
                    assert(!rigs[0].launches && !rigs[1].launches);
                    put32(rigs[lag - 1].entries[0], 0, 3);
                    spin(10);
                    split++;
                } else
                    matched++;
                for (unsigned side = 0; side < 2; side++) {
                    assert(protectable(side));
                    assert(!story.me.due && (story.me.cleared & bit_for(x->id)));
                    assert(story_point_awards() == bit_for(x->id));
                }
            }
    }
    printf("Spectating at results: %u paired clears and %u split journals held until real "
           "readback, either seat.\n",
           matched, split);
}
