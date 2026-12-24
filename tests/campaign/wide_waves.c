/* Synthetic campaign data. Real two-sided callback, heartbeat, extra
   receipt channel, order confirmation and phase receipts. No game launch. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/moments.h"

typedef struct {
    WaveExtension ext;
    ScorePacket score;
    size_t bytes, detail;
    unsigned sends, cuts;
} Link;

static Link pending[2];
static unsigned clocked;
static bool drop_tail;

static bool send_case(uint16_t type, const void *data, size_t n, bool reliable) {
    unsigned side = active == rigs ? 0 : 1;
    Link *q = &pending[side];
    assert(n <= 1000);
    if (type == WAVE_PACKET) {
        assert(!reliable && n <= sizeof(q->ext));
        q->sends++;
        if (!drop_tail) {
            memcpy(&q->ext, data, n);
            q->bytes = n;
        }
        return true;
    }
    if (type == SC_PACKET) {
        assert(!reliable && n <= sizeof(q->score));
        memcpy(&q->score, data, n);
        q->detail = n;
        for (unsigned i = 0; i < q->score.count; i++)
            if (q->score.row[i].kind == SC_ORDER && q->score.row[i].site > 255)
                ++q->cuts;
        return true;
    }
    return send_frame(type, data, n, reliable);
}

static bool empty_team(const Campaign *c, uint16_t name, WorldCohort *v) {
    (void)c;
    (void)name;
    (void)v;
    return false;
}

static bool local_cut(const Campaign *c, uint16_t subject, uint16_t at, WorldStep *v) {
    if (at == UINT16_MAX || subject != 5540)
        return false;
    *v = (WorldStep){.incarnation = c->host ? 17 : 45,
                     .life = 17,
                     .frame = 100 + clocked,
                     .placement = at,
                     .ap = 60,
                     .maximum = 100,
                     .observed_ms = clock_ms};
    return true;
}

static void exchange(unsigned iterations, unsigned dt) {
    for (unsigned stepno = 0; stepno < iterations; stepno++) {
        clock_ms += dt;
        clocked++;
        for (unsigned side = 0; side < 2; side++) {
            Link *q = pending + 1 - side;
            select_rig(side);
            Campaign *c = &active->c;
            c->now = c->pose_sender = c->pose_data = clock_ms;
            if (q->bytes) {
                assert(story_receive(c, WAVE_PACKET, &q->ext, q->bytes));
                q->bytes = 0;
            }
            if (q->detail) {
                assert(story_receive(c, SC_PACKET, &q->score, q->detail));
                q->detail = 0;
            }
            save_rig();
            step(side, 0);
        }
    }
}

static void begin(uint16_t id) {
    memset(pending, 0, sizeof pending);
    drop_tail = false;
    moment_live(id);
    for (unsigned side = 0; side < 2; side++) {
        rigs[side].c.cohort = empty_team;
        rigs[side].c.send = send_case;
        rigs[side].c.step = local_cut;
    }
    exchange(12, 17);
}
#if TD_COUNT_WAVE_PEAK > 192
/* Only expanded fixtures have backing storage for these pages. */
static void pages(void) {
    begin(3320);
    const Area *a = story_map(3320);
    const WaveSpan *s = wave_span(a);
    const unsigned pages = wave_tail(s);
    assert((s->length == 796 || s->length == 2688) && s->targets == 184 && pages == WAVE_EXT);
    assert(!pending[0].sends && !pending[1].sends); /* wide area, idle */
    select_rig(0);
    for (unsigned j = 0; j < pages; j++)
        story.input.waves.extra.local[j].called[0] = 1;
    wave_extend(&active->c, &story.me);
    select_rig(1);
    Campaign *c = &active->c;
    c->pose_sender = c->pose_data = c->now = clock_ms;
    WaveExtension good = pending[0].ext;
    assert(ed_live(c) && pending[0].sends && good.count == pages && good.mission == 3320);
    size_t n = offsetof(WaveExtension, pages) + good.count * sizeof(WaveWire);
    assert(n == (pages == 4 ? 352 : 1000) && n <= 1000);
    assert(wave_receive(c, &good, n) && story.input.waves.extra.received);
    assert(!wave_receive(c, &good, n - 1));
    assert(!wave_receive(c, &good, n + 1));
    WaveExtension wrong = good;
    wrong.count--;
    assert(!wave_receive(c, &wrong, n));
    wrong = good;
    wrong.mask |= UINT64_C(1) << pages;
    assert(!wave_receive(c, &wrong, n));
    wrong = good;
    wrong.pages[0] = (WaveWire){0};
    assert(!wave_receive(c, &wrong, n));
    if (s->length % WAVE_PAGE) {
        wrong = good;
        wrong.pages[pages - 1].called[0] |= UINT64_C(1) << 28;
        assert(!wave_receive(c, &wrong, n));
    } else {
        /* The last use of the last page must be a real independent bit. */
        wrong = good;
        wrong.pages[pages - 1].called[2] = UINT64_C(1) << 63;
        assert(wave_page_valid(&wrong.pages[pages - 1], WAVE_PAGE));
        assert(!wave_page_valid(&wrong.pages[pages - 1], WAVE_PAGE - 1));
    }
    wrong = good;
    wrong.pages[pages - 2].echo[0] = 2; /* no corresponding observation */
    assert(!wave_receive(c, &wrong, n));
    wrong = good;
    wrong.pages[0].observed[0] = 2; /* no call */
    assert(!wave_receive(c, &wrong, n));
    WaveOverflow *bank = &story.input.waves.extra;
    WaveOverflow saved = *bank;
    wrong = good;
    wrong.stamp = ++c->now;
    wrong.sequence++;
    wrong.ticket++;
    assert(wave_receive(c, &wrong, n) && !memcmp(bank, &saved, sizeof saved));
    wrong = good;
    wrong.stamp = c->now;
    wrong.sequence++;
    wrong.scene++;
    assert(wave_receive(c, &wrong, n) && !memcmp(bank, &saved, sizeof saved));
    wrong = good;
    wrong.stamp = c->now;
    wrong.sequence++;
    wrong.host++;
    assert(wave_receive(c, &wrong, n) && !memcmp(bank, &saved, sizeof saved));
    assert(wave_receive(c, &good, n) && !memcmp(bank, &saved, sizeof saved));
    unsigned keep = pages - 2;
    wrong = good;
    wrong.stamp = c->now;
    wrong.sequence++;
    wrong.mask = UINT64_C(1) << keep;
    wrong.count = 1;
    assert(wave_receive(c, &wrong, offsetof(WaveExtension, pages) + sizeof(WaveWire)));
    for (unsigned i = 0; i < pages; i++)
        assert(wave_any(bank->remote + i) == (i == keep));
    wave_suspend();
    assert(!bank->received && wave_receive(c, &good, n) && !bank->received);
    printf("Wide receipt: %u pages in %zu bytes. Truncation, bad masks, stale, duplicate, wrong "
           "attempt/scene refused.\n",
           pages, n);
}

static void cohort_repair(unsigned late, unsigned dt) {
    begin(3320);
    const Area *a = story_map(3320);
    const WaveSpan *s = wave_span(a);
    const WaveRule *last = NULL;
    for (unsigned q = s->first; q < s->first + s->count; q++)
        if (wave_rules[q].subject == 5540 && wave_rules[q].begin != WAVE_VETO)
            last = wave_rules + q;
    assert(last && last->count == 158 && last->begin > 255);
    unsigned id = last->begin + last->count - 1;
    const WaveArm *arm = wave_arms + s->base + id;
    assert(id > 512 && arm->placement > 4095);
    unsigned who = arm->placement;
    rigs[late].wave_state[who] = WO_DIFFERENT;
    wave_local(1 - late, last, WT_NORMAL);
    exchange(460 / dt, dt); /* the matching peer cannot grant an absent local call */
    assert(!rigs[late].wave_calls[who]);
    drop_tail = true;
    wave_local(late, last, WT_NORMAL);
    exchange(900 / dt, dt);
    assert(!rigs[late].wave_calls[who]);
    drop_tail = false;
    exchange(3300 / dt, dt);
    unsigned calls = 0;
    for (unsigned j = 0; j < TD_COUNT_W_SLOTS; j++)
        calls += rigs[late].wave_calls[j] + rigs[1 - late].wave_calls[j];
    printf("area 720, delayed %u, dt %u: seat %u / receipt %u, %u calls, %u confirmations, "
           "%u+%u extra snapshots, %u score rows above 255.\n",
           late, dt, who, id, calls, rigs[late].cache.input.waves.confirmed, pending[0].sends,
           pending[1].sends, pending[1 - late].cuts);
    fflush(stdout);
    assert(calls == 1 && rigs[late].wave_calls[who] == 1 && !rigs[1 - late].wave_calls[who]);
    assert(rigs[late].cache.input.waves.confirmed == 1 && pending[1 - late].cuts);
    wave_local(late, last,
               WT_NORMAL); /* repeated native dispatch revokes every member of this site */
    select_rig(late);
    for (unsigned j = 0; j < last->count; j++)
        assert(!bridge.waves.newest[wave_targets[last->members + j]][wave_field(last->verb)]);
}
#endif
int main(void) {
    install_test();
    assert(sizeof(StoryFrame) == 1000 && sizeof(WaveWire) == 72);
    begin(2010);
    assert(!pending[0].sends && !pending[1].sends);
#if TD_COUNT_WAVE_PEAK > 192
    pages();
    for (unsigned k = 0; k < 2; k++)
        for (unsigned dt = 8; dt <= 32; dt *= 2)
            cohort_repair(k, dt);
#else
    assert(!WAVE_EXT);
    for (unsigned m = 0; m < AREAS; m++)
        assert(!wave_tail(wave_spans + m));
    WaveExtension extra = {.mission = 2010};
    assert(!wave_receive(&rigs[0].c, &extra, sizeof extra));
    puts("Stock: all activation receipts fit the original heartbeat; no extension accepted.");
#endif
    return 0;
}
