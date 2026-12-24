#ifndef TEST_CAMPAIGN_FIXTURE_UNSEAT_H
#define TEST_CAMPAIGN_FIXTURE_UNSEAT_H

static void unseat(unsigned side) {
    Fixture *r = &rigs[side];
    r->c.world = false;
    r->state.positioned = false;
    r->c.down = false;
    r->c.mission = r->state.mission = -1;
    r->c.scene = 0;
}

#endif
