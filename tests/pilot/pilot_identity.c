/* Only the simulated game thread updates actors. Concurrent readers test a value copy of the pilot
 * lease without dereferencing game data. */
#include "tests/pilot/damage_fixture.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef HANDLE Thread;
#define JOB DWORD WINAPI

static void handoff(void) {
    SwitchToThread();
}
#else
#include <pthread.h>
#include <sched.h>
typedef pthread_t Thread;
#define JOB void *

static void handoff(void) {
    sched_yield();
}
#endif

enum { FANOUT = 6, N = 12000, ROUNDS = 60000 };

typedef struct {
    unsigned hits, gaps, corrupt;
} Count;

static atomic_uint ready;
static atomic_bool running, finish;
static Thread tasks[FANOUT];
static Count counters[FANOUT];
static bool alternating;
static CRPair sample;

static bool coherent(const CRPair *q) {
    if (!alternating)
        return q->stamp == sample.stamp && q->ac[0].handle == 101 && q->ac[1].handle == 102
               && q->read == rd && q->campaign && q->ac[1].actor == WING && q->ac[0].actor == HOME
               && q->partner_down == sample.partner_down;
    uint64_t a = q->stamp;
    return a && q->world == a + 3 && q->session == a + 7 && q->ac[0].actor == a * 5
           && q->ac[1].actor == a * 9 && q->ac[0].modules == a * 17 && q->manager == a * 11
           && q->ac[0].handle == ~a && q->ac[1].handle == a * a && q->ac[1].vital.current == (int)a
           && q->ac[1].vital.maximum == (int)(a + 100) && q->campaign
           && q->partner_down == !!(a & 2) && q->down == !!(a & 4) && q->read == rd;
}

static JOB inspect_copy(void *data) {
    Count mine = {0};
    atomic_fetch_add(&ready, 1);
    while (!atomic_load(&running))
        handoff();
    do {
        CRPair q;
        if (!take(&q))
            mine.gaps++;
        else {
            mine.hits++;
            if (!coherent(&q))
                mine.corrupt++;
        }
        if (!((mine.hits + mine.gaps) & 4095))
            handoff();
    } while (!atomic_load(&finish));
    *(Count *)data = mine;
    return 0;
}

static void begin(void) {
    atomic_store(&running, false);
    atomic_store(&ready, 0);
    atomic_store(&finish, false);
    for (unsigned k = 0; k < FANOUT; k++) {
#ifdef _WIN32
        tasks[k] = CreateThread(NULL, 0, inspect_copy, counters + k, 0, NULL);
        CHECK(tasks[k]);
#else
        CHECK(!pthread_create(tasks + k, NULL, inspect_copy, counters + k));
#endif
    }
    while (atomic_load(&ready) != FANOUT)
        handoff();
    atomic_store(&running, true);
}

static Count done(void) {
    atomic_store(&finish, true);
    Count all = {0};
    for (unsigned k = 0; k < FANOUT; k++) {
#ifdef _WIN32
        CHECK(WaitForSingleObject(tasks[k], 30000) == WAIT_OBJECT_0);
        CHECK(CloseHandle(tasks[k]));
#else
        CHECK(!pthread_join(tasks[k], NULL));
#endif
        all.hits += counters[k].hits;
        all.gaps += counters[k].gaps;
        all.corrupt += counters[k].corrupt;
    }
    CHECK(!all.corrupt && all.hits);
    return all;
}

static void change(unsigned n) {
    uint64_t a = n;
    CRPair v = {.read = rd,
                .stamp = a,
                .world = a + 3,
                .session = a + 7,
                .manager = a * 11,
                .until = ms + 380,
                .campaign = true,
                .partner_down = !!(a & 2),
                .down = !!(a & 4)};
    v.ac[0].actor = a * 5;
    v.ac[1].actor = a * 9;
    v.ac[0].modules = a * 17;
    v.ac[0].handle = ~a;
    v.ac[1].handle = a * a;
    v.ac[1].vital.current = (int)a;
    v.ac[1].vital.maximum = (int)(a + 100);
    publish(&v);
}

static void fresh_hit(void) {
    atomic_store(&knocked, stamp << 4);
}

static bool pending_hit(void) {
    return knockout_id() == stamp;
}

int main(void) {
    loaded = true;
    api = (CRActions){.available = stock_target,
                      .hit = test_hit,
                      .direct = test_direct,
                      .floor = test_floor,
                      .ap = test_ap,
                      .normal = test_normal,
                      .idle = test_idle,
                      .clear = test_clear};
    debit.check = debit_stock;
    debit.change = debit_native;
    init(HOME, false);
    init(WING, true);
    put(CHARS + 0xa5a0, 8, HOME);
    frame(1);
    frame(16);
    CHECK(take(&sample) && sample.campaign && sample.stamp == stamp);
    unsigned bypass[3] = {0};
    begin();
    for (unsigned i = 0; i < N; i++) {
        if (!(i % 128))
            handoff();
        fresh_hit();
        put(HOME + DATA + 0x278, 4, 9000);
        put(CONTACT + 0x248, 4, 10000);
        bool ok = recovery_contact(HOME + DAMAGE, ENEMY, CONTACT);
        if (!ok)
            bypass[0]++;
        CHECK(!floors && word(HOME + DATA + 0x278) == (ok ? 1 : 9000));
        CHECK(pending_hit() == ok);
        fresh_hit();
        put(HOME + DATA + 0x278, 4, 9000);
        put(TARGET, 8, BASE + CR_CONSUMER);
        put(TARGET + 0x30, 8, BASE + 0x86b51a);
        ok = !!debit_check(HOME, 0, -9999, TARGET);
        if (!ok)
            bypass[1]++;
        CHECK(word(HOME + DATA + 0x278) == (ok ? 1 : 9000));
        CHECK(pending_hit() == ok);
    }
    Count a = done();
    sample.partner_down = true;
    publish(&sample);
    begin();
    for (unsigned i = 0; i < N; i++) {
        if (!(i % 128))
            handoff();
        if (target(102))
            bypass[2]++;
        CHECK(target(101));
    }
    Count b = done();
    alternating = true;
    change(1);
    begin();
    for (unsigned i = 2; i <= ROUNDS; i++) {
        if (!(i % 256))
            handoff();
        if (!(i % 17)) {
            CRPair q;
            unbind();
            CHECK(!take(&q));
        }
        change(i);
    }
    Count d = done();
    CRPair stale;
    unbind();
    CHECK(!take(&stale));
    change(3);
    CHECK(take(&stale));
    ms += 380;
    CHECK(!take(&stale));
    printf(
        "Fixed publication: %u per route, bypassed primary %u debit %u target %u; %u read gaps.\n",
        N, bypass[0], bypass[1], bypass[2], a.gaps + b.gaps);
    printf("Pilot concurrency: %u replacement attempts, %u gap(s), %u coherent, %u torn.\n", ROUNDS,
           d.gaps, d.hits, d.corrupt);
    CHECK(!a.gaps && !b.gaps && !bypass[0] && !bypass[1] && !bypass[2]);
    return 0;
}
