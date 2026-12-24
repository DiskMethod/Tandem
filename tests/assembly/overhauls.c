#include "tests/assembly/assembly_fixture.h"

int main(void) {
    for (unsigned i = 0; i < LENGTH(frame); ++i) {
        assert(frame[i].group < 7 && frame_part(frame[i].id, frame[i].group));
        assert(!frame_part(frame[i].id, 7));
    }
    for (unsigned i = 0; i < LENGTH(forced); ++i)
        assert(selection(forced[i].mission, forced[i].part));
    unsigned linked = 0;
    for (unsigned i = 0; i < LENGTH(weapons); ++i) {
        const Weapon *item = &weapons[i];
        assert(weapon(item->id) == item);
        for (unsigned j = 0; j < LENGTH(behaviors); ++j)
            if (item->variation > 0 && item->variation == behaviors[j].variation) {
                assert(matches(item->id, behaviors[j].id));
                ++linked;
                break;
            }
    }
    assert(linked > 100 && !matches(-1, 0));
    printf("%s: %zu typed parts, %u weapon behaviors, %zu mission builds.\n",
           td_gameplay_name(TD_GAMEPLAY), LENGTH(frame), linked, LENGTH(forced));
    return 0;
}
