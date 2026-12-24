#include "tests/assembly/assembly_fixture.h"

int main(void) {
    unsigned shadow = 0;
    for (unsigned j = 0; j < LENGTH(pilots); j++)
        for (unsigned i = 0; i < LENGTH(signatures); i++)
            shadow += in(IMG + signatures[i].rva, 16, &pilots[j].mem, sizeof(Memory));
    uintptr_t objects = HERE(pilots), end = objects + sizeof(pilots);
    if (IMG < end && objects < IMG + 0x7000000u)
        simulated_image += UINT64_C(0x100000000);
    assert(IMG >= end || objects >= IMG + 0x7000000u);
    if (shadow)
        fprintf(stderr, "Separated %u simulated game anchors from fixture objects.\n", shadow);
    simulated =
        (Native){make,         release,         equip,       current,     tune,        open_reader,
                 close_reader, load_placements, load_book,   load_emblem, init_text,   set_text,
                 copy_text,    free_text,       select_slot, next_slot,   change_slot, test_pa,
                 test_wall,    test_core,       test_bank};
    functional();
    reseat_test();
    guards();
    wire_errors();
    bay_test();
    attack_status();
    combat_test();
    puts("PASS assembly: two peers, retries/receipts, editor art, fixed builds, carry, ownership, "
         "readback, malformed records, weapon bay, armor, guard, strike, protections");
    return 0;
}
