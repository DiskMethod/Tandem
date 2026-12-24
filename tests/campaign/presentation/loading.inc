#include "tests/campaign/fixture/loading.h"

static void loading_test(void) {
    const char *const layers[] = {"02_904_NowLoading3", "02_903_NowLoading2",
                                  "02_NowLoading_Sortie"};
    for (unsigned lead = 0; lead < 2; lead++)
        for (unsigned i = 0; i < 3; i++) {
            flight(7920);
            unsigned slow = !lead;
            load_layer(slow, layers[i]);
            for (unsigned t = 0; t < 315; t++) {
                if (t == 298)
                    load_layer(slow, "01_MainMenu"); /* fade before second cue */
                assert(preplay(lead, 200012));
                spin(1);
                if (t == 150) {
                    select_rig(slow);
                    assert(story.cinema.load_owner == i + 1
                           && story.me.duo.activity == DUO_LOAD_VIEW);
                    StoryFrame invalid = story.me;
                    invalid.film = 1;
                    assert(!frame_valid(&invalid));
                    invalid = story.me;
                    invalid.live = 0;
                    assert(!frame_valid(&invalid));
                }
            }
            assert(rigs[lead].controls.cue_loading && !rigs[lead].controls.cue_passed);
            for (unsigned t = 0; t < 10; t++) {
                preplay(lead, 200012);
                preplay(slow, 200012);
                spin(1);
            }
            for (unsigned k = 0; k < 2; k++) {
                assert(rigs[k].cache.me.cue.phase == CINE_PLAY);
                assert(rigs[k].controls.cue_passed && !rigs[k].skips);
            }
        }
    for (unsigned test = 0; test < 5; test++) {
        flight(7920);
        load_layer(1, test == 0 ? "02_NowLoading_SortieX" : layers[2]);
        for (unsigned i = 0; i < 300; i++) {
            if (test == 1 && i == 205)
                load_layer(1, "01_MainMenu");
            preplay(0, 200012);
            cycle(0, 0);
        }
        bool held = preplay(0, 200012);
        assert(held == (test >= 2));
        if (test == 2) {
            for (unsigned j = 0; j < 460; j++) {
                preplay(0, 200012);
                spin(1);
            }
        } else if (test == 3) {
            select_rig(0);
            rigs[0].c.wait_ticket = story_wait_ticket();
            assert(rigs[0].c.wait_ticket);
            cycle(CAMPAIGN_END_WAIT, 0);
        } else if (test == 4) {
            rigs[0].c.linked = false;
            step(0, 0);
        }
        assert(!preplay(0, 200012) && !rigs[0].skips && !rigs[1].skips);
    }
    puts("Load-aware cinema: 6 delayed starts at 37.8 s, three positive surfaces, five "
         "expiry/mismatch/manual controls.");
}
