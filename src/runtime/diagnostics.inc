/* Bounded in-memory metrics. Only the worker drains posts to disk. */
static void report(const char *label, int64_t a, int64_t b, int64_t c) {
    const Campaign *q = &flight.c;
    if (!label || flight.written - flight.logged >= FLIGHT_POSTS) {
        ++flight.overrun;
        return;
    }
    Post *p = &flight.posts[flight.written++ % FLIGHT_POSTS];
    *p = (Post){label, q->now - flight.start, q->room, a, b, c, q->host ? 1u : 0u};
}

/* Separate game-update spacing, time spent in Tandem's engine callback
   and transport latency. These are not GPU frame times. Collect in the
   existing lock, publish aggregates only, never log a pose or frame. */
typedef struct {
    uint64_t last, total_us;
    unsigned frames, longest, slow, samples, max_us, buckets[81];
} FramePace;

static FramePace pace;

static void pace_update(uint64_t start, uint64_t current) {
    uint64_t t = flight.last_engine;
    if (!flight.c.world || !flight.c.linked || !story_activity(flight.c.mission)) {
        pace.last = 0;
        flight.c.cost = (PlayCost){0};
        return;
    }
    if (pace.last && t >= pace.last) {
        unsigned span = (unsigned)(t - pace.last);
        if (span > pace.longest)
            pace.longest = span;
        if (span > 34)
            ++pace.slow;
        ++pace.frames;
    }
    pace.last = t;
    if (!start || !timebase.frequency || current < start
        || current - start > 60 * timebase.frequency)
        return;
    unsigned us = (unsigned)((current - start) * 1000000 / timebase.frequency);
    PlayCost *load = &flight.c.cost;
    load->last_us = us;
    load->mean_us = load->mean_us ? (load->mean_us * 7 + us + 4) / 8 : us;
    ++pace.samples;
    pace.total_us += us;
    if (us > pace.max_us)
        pace.max_us = us;
    ++pace.buckets[us >= 20000 ? 80 : us / 250];
}

static void pace_report(void) {
    DisplayPace shown = display_pace();
    if (pace.frames && shown.intervals)
        report("runtime.present", shown.intervals, shown.peak_us, shown.over_25_ms);
    if (pace.frames)
        report("runtime.frame", pace.frames, pace.longest, pace.slow);
    if (pace.samples) {
        unsigned n = 0, bucket = 0;
        for (; bucket < 80; bucket++) {
            n += pace.buckets[bucket];
            if (100 * n >= 95 * pace.samples)
                break;
        }
        report("runtime.cost", pace.total_us / pace.samples,
               bucket < 80 ? (bucket + 1) * 250 : pace.max_us, pace.max_us);
    }
    pace = (FramePace){.last = pace.last};
}

static void drain(HANDLE file) {
    Post copy[48];
    char batch[12288];
    unsigned count = 0, total = 0;
    AcquireSRWLockExclusive(&guard);
    while (count < 48 && flight.logged != flight.written)
        copy[count++] = flight.posts[flight.logged++ % FLIGHT_POSTS];
    ReleaseSRWLockExclusive(&guard);
    for (unsigned i = 0; i < count; i++) {
        const Post *p = &copy[i];
        char label[45];
        unsigned j = 0;
        for (; j < sizeof(label) - 1 && p->name[j]; j++) {
            unsigned char x = (unsigned char)p->name[j];
            label[j] = x >= 33 && x < 127 && x != '"' && x != '\\' ? (char)x : '_';
        }
        label[j] = 0;
        int n = snprintf(
            batch + total, sizeof(batch) - total,
            "{\"schema\":12,\"ms\":%llu,\"flight\":\"%016llx\",\"host\":%u,\"event\":\"%s\","
            "\"a\":%lld,\"b\":%lld,\"c\":%lld}\n",
            (unsigned long long)p->ms, (unsigned long long)p->room, p->role, label, (long long)p->x,
            (long long)p->y, (long long)p->z);
        if (n <= 0 || (unsigned)n >= sizeof(batch) - total)
            break;
        total += (unsigned)n;
    }
    DWORD wrote;
    if (total)
        WriteFile(file, batch, total, &wrote, NULL);
}
