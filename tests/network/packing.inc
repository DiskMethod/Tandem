#include "network/packed.h"

static void packing(void) {
    uint32_t seed = 154745;
    unsigned ntests = 0, checks = 0;
    /* All input lengths, unaligned source and destination and a range
       from empty masks to dense byte streams. No previous frame needed. */
    for (unsigned n = 1; n <= TC_SMALL; n++) {
        for (unsigned d = 0; d <= 8; d++) {
            TcPacket packet;
            uint8_t src[TC_SMALL + 1], dst[TC_SMALL + 2];
            for (unsigned j = 0; j < n; j++) {
                seed = seed * 1664525 + 1013904223;
                src[j + 1] = (seed >> 29) < d ? (uint8_t)((seed >> 15) | 1) : 0;
            }
            packet.h = (TcHead){
                .bytes = (uint16_t)n, .version = TC_VERSION, .kind = 64, .reliable = (n & 1)};
            TcHead before = packet.h;
            tc_encode(&packet, src + 1);
            ntests++;
            if (!packet.h.flags) {
                CHECK(!memcmp(&before, &packet.h, sizeof before)
                      && !memcmp(src + 1, packet.data, n));
                continue;
            }
            CHECK(packet.h.bytes + TC_SAVING <= n);
            memset(dst, 0xcc, sizeof dst);
            if (n % 61 == 0 || n == TC_SMALL) {
                for (unsigned j = 0; j < packet.h.bytes; j++) {
                    TcHead bad = packet.h;
                    bad.bytes = (uint16_t)j;
                    CHECK(!tc_decode(&bad, packet.data, j, dst + 1));
                    checks++;
                }
                TcHead more = packet.h;
                packet.data[more.bytes++] = 0;
                CHECK(!tc_decode(&more, packet.data, more.bytes, dst + 1));
            }
            CHECK(tc_decode(&packet.h, packet.data, packet.h.bytes, dst + 1));
            CHECK(!memcmp(src + 1, dst + 1, n) && !memcmp(&before, &packet.h, sizeof before));
            CHECK(dst[0] == 0xcc && dst[n + 1] == 0xcc && !packet.h.flags);
        }
    }
    uint8_t out[TC_SMALL];
    uint8_t bad_group[] = {0, 0x20, 1, 1}, bad_lane[] = {0, 16, 2, 1}, empty[] = {0, 16, 0},
            zero[] = {0, 16, 1, 0};
    CHECK(!tc_restore(out, 97, bad_group, sizeof bad_group));
    CHECK(!tc_restore(out, 97, bad_lane, sizeof bad_lane));
    CHECK(!tc_restore(out, 97, empty, sizeof empty));
    CHECK(!tc_restore(out, 97, zero, sizeof zero));
    uint8_t src[TC_SMALL] = {0};
    for (unsigned k = 0; k < TC_COMMANDS; k++) {
        TcHead h = {
            .version = TC_VERSION, .kind = (uint16_t)k, .flags = TC_PACKED | 1000, .bytes = 16};
        CHECK(tc_decode(&h, src, 16, out) == tc_packable((uint16_t)k, 1000));
    }
    for (unsigned n = 0; n <= UINT16_MAX; n++) {
        TcHead h = {.version = TC_VERSION, .kind = 64, .flags = (uint16_t)n, .bytes = 16};
        CHECK(tc_decode(&h, src, 16, out) == (n > TC_PACKED + 960 && n <= TC_PACKED + 1000));
    }
    for (unsigned d = 0; d < 4; d++) {
        TcHead h = {.version = TC_VERSION, .kind = 64, .flags = TC_PACKED | 1000, .bytes = 16};
        if (d == 0)
            h.term = 1;
        if (d == 1)
            h.reliable = 2;
        if (d == 2)
            h.bytes++;
        if (d == 3)
            h.version--;
        CHECK(!tc_decode(&h, src, 16, out));
    }
    printf("PASS snapshot packing: %u exact frames, %u truncations, all 65536 size tags and 128 "
           "classes.\n",
           ntests, checks);
}
