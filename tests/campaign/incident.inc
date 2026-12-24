static struct {
    uint32_t marker;
    unsigned rows, waits, orders, gates, called, candidates, confirmed, held;
} incident_summary;

static void incident_check(const char *name, int64_t a, int64_t b, int64_t c) {
    assert(a == incident_summary.marker && c >= 0 && (uint64_t)c < (UINT64_C(1) << 53));
    assert(++incident_summary.rows <= STORY_MARK_LIMIT);
    if (!strcmp(name, "mark.story")) {
        assert(incident_summary.rows == 1 && b == 2140
               && ((uint64_t)c >> 16) == story.me.outcome.stamp);
        assert((c & 3) == 3 && ((c >> 8) & 255) == PATH_AP);
    } else if (!strcmp(name, "mark.wait")) {
        unsigned i = b & 255;
        const MomentSpan *span = moment_span(story_map(2140));
        assert(i < span->count && (c & 15) == 1);
        const MomentRule *r = moments + span->first + i;
        assert((b >> 16) == r->event && ((b >> 8) & 255) == r->slot && ((c >> 4) & 15) == r->kind);
        if (c & 256)
            ++incident_summary.held;
        incident_summary.waits++;
    } else if (!strcmp(name, "mark.order")) {
        assert((b >> 16) > 0 && ((c >> 8) & 0xffffff) < 3225 && ((c >> 32) & 2047) > 0
               && (c & 15) <= 8);
        incident_summary.orders++;
    } else if (!strcmp(name, "mark.gate")) {
        assert((b & 255) == 1 && !(c & 65535) && ((c >> 32) & 65535) == 65535);
        if (!incident_summary.gates)
            assert((b >> 16) == 5350 && !((c >> 16) & 65535));
        incident_summary.gates++;
    } else {
        assert(!strcmp(name, "mark.coverage"));
        incident_summary.called++;
        incident_summary.candidates = (unsigned)b;
        assert((c >> 8) == 16);
        incident_summary.confirmed = (unsigned)c & 255;
    }
}

static void incident_tests(void) {
    for (unsigned k = 0; k < 2; k++) {
        moment_live(2140);
        const Area *a = story_map(2140);
        const WaveSpan *span = wave_span(a);
        for (unsigned j = 0; j < span->count; j++) {
            const WaveRule *r = wave_rules + span->first + j;
            if (r->begin != WAVE_VETO)
                wave_local(k, r, WT_NORMAL);
        }
        for (unsigned j = 0; j < 25; j++)
            assert(!check_moment(k, j, true, false));
        assert(!check_moment(k, 24, false, true));
        for (unsigned j = 0; j < 16; j++) {
            enqueue_milestone(k, j);
            if (j == 15)
                assert(!poll_milestone(k, j, false));
        }
        select_rig(k);
        path_record(story.outcome.token, PATH_AP);
        Campaign c = active->c;
        c.report = incident_check;
        c.read = NULL; /* a report must not require any game read */
        memset(&incident_summary, 0, sizeof incident_summary);
        uint32_t id = 0x8000000a;
        incident_summary.marker = id;
        Campaign bad = c;
        bad.epoch++;
        story_mark(&bad, id);
        story_mark(&c, 0);
        story_mark(&c, 0x80000000u);
        assert(!incident_summary.rows);
        uint64_t before = atomic_load(&bridge.waves.newest[0][0]);
        StoryFrame frame = story.me;
        story_mark(&c, id);
        assert(incident_summary.rows == STORY_MARK_LIMIT && incident_summary.called == 1);
        assert(incident_summary.candidates == 25 && incident_summary.confirmed >= DETAIL_ORDERS);
        assert(incident_summary.gates == DETAIL_GATES && incident_summary.held == 1
               && incident_summary.waits == DETAIL_WAITS
               && incident_summary.orders == DETAIL_ORDERS);
        assert(atomic_load(&bridge.waves.newest[0][0]) == before);
        assert(!memcmp(&story.me, &frame, sizeof frame));
    }
    puts("F9: both roles, positive first, exact truncation counts, bounded scalar snapshot; no "
         "game reads.");
}
