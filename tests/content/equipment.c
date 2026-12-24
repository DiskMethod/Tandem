#include "tests/assembly/assembly_fixture.h"

int main(void) {

    Build b = {0};
    b.part[15] = 75010000;
    assert(pulse_capacity(&b) == 3300u);
    b.part[10] = 35310000;
    assert(barrier(&b, 10000) && !barrier(&b, 10000.25f) && !barrier(&b, 7000));
    assert(weapon(30210000)->mounts == 8);
    assert(!matches(30210000, 130210000));
    assert(matches(30210000, 132100000));
    /* The physical part in a training design is restricted even when
       its underlying action changes. It must follow its actual reference. */
    assert(part_reference(95006200) == 30210000 && !weapon(95006200)->mounts);
    assert(!matches(95006200, 130210000));
    assert(matches(95006200, 132100000));
    assert(matches(10010100, 110110000) && matches(30020100, 130210000));
    assert(!matches(30210000, 110110000) && !matches(123, 130210000));
    puts("Equipment: effective variation, independent mounts, unrelated weapons and denied "
         "unknown.");
    return 0;
}
