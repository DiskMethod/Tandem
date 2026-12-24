#ifndef TEST_WORLD_FIXTURE_DIRECTORY_H
#define TEST_WORLD_FIXTURE_DIRECTORY_H

/* Invented trees, no retail files needed. Cope with non-monotone seat
   assignment, sparse registration, adjacent keys and a volatile directory. */
enum {
    WR_BUCKET = BLOCK + 0x78,
    WR_NIL = GRAPH + 0x1000,
    WR_NODES = WR_NIL + 0x100,
    WR_NUMBER = 2102505777
};

static void wr_fixture_root(uintptr_t first, unsigned count_) {
    u64(WR_BUCKET + 0x48, WR_NIL);
    u64(WR_BUCKET + 0x50, count_);
    u64(WR_NIL + 8, first);
    u8(WR_NIL + 0x19, 1);
}

static uintptr_t wr_fixture_row(unsigned i) {
    return WR_NODES + 64u * i;
}

static inline uintptr_t wr_tree(unsigned start, unsigned end, uintptr_t parent) {
    if (start >= end)
        return WR_NIL;
    unsigned middle = start + (end - start) / 2;
    uintptr_t root = wr_fixture_row(middle);
    Ac6Node row = {.left = wr_tree(start, middle, root),
                   .parent = parent,
                   .right = wr_tree(middle + 1, end, root),
                   .number = WR_NUMBER,
                   .qualifier = -1,
                   .slot = SEAT + 16u * ((middle * 17) & 255)};
    put(root, &row, sizeof row);
    return root;
}

#endif
