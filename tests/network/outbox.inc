#include "network/outbox.h"

static void outbox_suite(void) {
    static TcOutbox q;
    Campaign c = {
        .now = 2000, .linked = true, .room = 13, .epoch = 2, .mission = 2050, .scene = 77};
    uint8_t bytes[TC_LIMIT];
    q.in = q.out = UINT_MAX - 11;
    q.allocated = q.freed = UINT_MAX - 1;
    for (unsigned step = 0; step < 12; step++) {
        for (unsigned i = 0; i < TQ_DEPTH; i++) {
            bool large = i % 8 == 1;
            unsigned n = large ? TC_LIMIT : sizeof(CSalvo);
            memset(bytes, i, n);
            CHECK(tc_push(&q, &c, large ? 16 : CP_LAUNCH, bytes, n, true));
            if (i >= TQ_DEPTH - TQ_RESERVE)
                CHECK(!tc_push(&q, &c, 34, bytes, 128, false));
        }
        CHECK(q.load.wide == TQ_BULK && q.load.peak == TQ_DEPTH);
        CHECK(!tc_push(&q, &c, 16, bytes, TC_LIMIT, true));
        CHECK(!tc_push(&q, &c, 16, bytes, TC_LIMIT + 1, true));
        CHECK(!tc_push(&q, &c, CP_POSE, bytes, TC_SMALL + 1, false));
        /* Coalesce pending unreliable poses, never overwrite a worker copy. */
        for (unsigned i = 0; i < 20; i++) {
            bytes[0] = (uint8_t)i;
            CHECK(tc_push(&q, &c, CP_POSE, bytes, sizeof(CPose), false));
        }
        bytes[0] = 90;
        CHECK(tc_push(&q, &c, CP_CAMERA, bytes, 40, false));
        TcLatest pair[2];
        CHECK(tc_newest(&q, 0, c.now, pair) == 1 && pair[0].data[0] == 19
              && !tc_newest(&q, 0, c.now, pair));
        TcLatest last = pair[0];
        CHECK(last.scope.kind == CP_POSE && !last.scope.reliable);
        CHECK(tc_usable(&c, &last.scope, 2125) && !tc_usable(&c, &last.scope, 2126));
        CHECK(!tc_usable(&c, &last.scope, 1999));
        ++c.epoch;
        CHECK(!tc_usable(&c, &last.scope, 2001));
        --c.epoch;
        ++c.room;
        CHECK(!tc_usable(&c, &last.scope, 2001));
        --c.room;
        ++c.scene;
        CHECK(!tc_usable(&c, &last.scope, 2001));
        --c.scene;
        ++c.mission;
        CHECK(!tc_usable(&c, &last.scope, 2001));
        --c.mission;
        CHECK(tc_push(&q, &c, CP_POSE, bytes, sizeof(CPose), false));
        CHECK(last.data[0] == 19 && tc_newest(&q, 0, c.now, pair) == 1 && pair[0].data[0] == 90);
        CHECK(tc_newest(&q, 1, c.now, pair) == 1 && pair[0].data[0] == 90
              && pair[0].scope.kind == CP_CAMERA);
        const uint8_t *data;
        for (unsigned i = 0; i < TQ_DEPTH; i++) {
            const TcScope *s = tc_front(&q, &data);
            CHECK(s && s->reliable && s->len == (i % 8 == 1 ? TC_LIMIT : sizeof(CSalvo)));
            CHECK(!((uintptr_t)data % 16));
            for (unsigned j = 0; j < s->len; j++)
                CHECK(data[j] == i);
            CHECK(!tc_finish(&q, s, c.now + 209, true, false));
            CHECK(tc_usable(&c, s, c.now + 1600) && !tc_usable(&c, s, c.now + 1601));
            CHECK(tc_finish(&q, s, c.now + 210, true, false));
            if (i == 0)
                CHECK(!tc_push(&q, &c, 16, bytes, TC_LIMIT, true));
        }
        CHECK(!tc_front(&q, &data) && q.allocated == q.freed);
    }
    CHECK(q.load.coalesced == 12 * 19 && q.load.stalled == 12 * TQ_DEPTH);
    TcLatest pair[2];
    for (unsigned i = 0; i < 2; i++) {
        CHECK(tc_push(&q, &c, CP_POSE, bytes, 56, false));
        c.now += 11;
        CHECK(tc_push(&q, &c, CP_POSE, bytes, 56, false));
        CHECK(tc_newest(&q, 0, c.now + (i ? 15 : 8), pair) == (i ? 1 : 2));
        CHECK(pair[0].scope.at == c.now - (i ? 0 : 11));
    }
    CHECK(tc_push(&q, &c, CP_POSE, bytes, sizeof(CPose), true)); /* reliable cannot bypass FIFO */
    const uint8_t *data;
    const TcScope *held = tc_front(&q, &data);
    CHECK(held && held->kind == CP_POSE && held->reliable);
    CHECK(tc_finish(&q, held, c.now, false, false));
    printf("PASS queue: %zu bytes, 3072 ordered items through wrap, split bulk/short, retry, "
           "expiry, coalescing and changed scope.\n",
           sizeof q);
}
