#include "tests/world/fixture/directory.h"

static bool wr_unstable(uintptr_t p, void *dst, size_t size) {
    bool ok = get(p, dst, size);
    if (p == wr_fixture_row(12))
        u64(WR_BUCKET + 0x50, 0);
    return ok;
}

static void registration_test(void) {
    WSubject odd = {.entity = 4501, .count = 6};
    CHECK(!wr_order_address(&odd, WO_AI));
    odd.entity = 5501;
    CHECK(wr_order_address(&odd, WO_AI) && !wr_order_address(&odd, WO_PATROL));
    odd.count = 1;
    odd.named = 1;
    CHECK(!wr_order_address(&odd, WO_AI) && wr_order_address(&odd, WO_PATROL));
    uintptr_t root = wr_tree(0, 256, WR_NIL);
    wr_fixture_root(root, 256);
    for (unsigned j = 0; j < 256; j++)
        CHECK(wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * ((17 * j) & 255))
              == wr_fixture_row(j));
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER - 1, SEAT));
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER + 1, SEAT));
    /* Comparison includes the signed qualifier and owner, not padding. */
    u16(wr_fixture_row(0) + 0x28, 0xfffe);
    u16(wr_fixture_row(255) + 0x28, 0);
    i32(wr_fixture_row(255) + 0x24, 1);
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER, SEAT));
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * ((255 * 17) & 255)));
    CHECK(wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17) == wr_fixture_row(1));
    u16(wr_fixture_row(1) + 0x2a, 0x3412);
    CHECK(wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17) == wr_fixture_row(1));
    u64(wr_fixture_row(2) + 0x30, SEAT + 16u * 17);
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17)); /* duplicate dispatch */
    u64(wr_fixture_row(2) + 0x30, SEAT + 16u * 34);
    CHECK(!wr_member(wr_unstable, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17));
    wr_fixture_root(root, 256);
    u64(root, root);
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17));
    wr_fixture_root(root, 2049);
    CHECK(!wr_member(get, WR_BUCKET, WR_NUMBER, SEAT + 16u * 17));
    puts("Registration: 256 nonmonotone slots; selector, duplicate, key, namespace, torn and "
         "cyclic controls.");
}
