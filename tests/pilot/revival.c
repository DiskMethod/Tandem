/* Run the actual wing-side arrival policy without a game, transport or save. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdlib.h>
#define TERRAIN_TEST
#include "pilot/combat/revival.c"
#include <stdio.h>

enum { PILOT = 0x12000, PILOT_BODY = 0x14000, LEADER = 0x16000, OTHER_BODY = 0x18000 };

static TandemState state = {.gate = GATE_INACTIVE, .positioned = true};
static TandemIdentity pilot = {.actor = PILOT, .physics = PILOT_BODY};
static CandidateIdentity leader = {.actor = LEADER, .physics = OTHER_BODY, .handle = 512};
static GuestSeat pin = {.actor = PILOT, .physics = PILOT_BODY};
static unsigned moved;
static uint16_t passage;

uint16_t story_ascent(const Campaign *q) {
    return q && !q->down ? passage : 0;
}

static bool ground, blocked, paused, movie, changed_cell;
static uint32_t watching;
static bool paired_view, waiting;
static bool defer, block_recent;
static unsigned scans;
static int32_t delayed[3];
#include "tests/pilot/terrain.inc"

static bool read_field(uintptr_t p, void *out, size_t n) {
    if (cast_read(p, out, n))
        return true;
    uint64_t v;
    if (p == PILOT_BODY + 8)
        v = PILOT;
    else if (p == LEADER + 8)
        v = leader.handle;
    else if (p == PILOT_BODY + 0x6c)
        v = 0x3f800000;
    else if (p == PILOT_BODY + 0x564 || p == PILOT_BODY + 0x570 || p == OTHER_BODY + 0x564
             || p == OTHER_BODY + 0x570)
        v = 0x40800000;
    else
        return false;
    assert(n <= 8);
    memcpy(out, &v, n);
    return true;
}

static void notice(const char *v, unsigned ms) {
    assert(*v && ms);
}

static void log_event(const char *name, int64_t id, int64_t b, int64_t d) {
    (void)b;
    (void)d;
    assert(id == 2010 && *name);
}

static Campaign c = {.engine = true,
                     .world = true,
                     .linked = true,
                     .synced = true,
                     .now = 20000,
                     .mission = 2010,
                     .peer_mission = 2010,
                     .room = 7,
                     .epoch = 4,
                     .peer_epoch = 5,
                     .scene = 2,
                     .peer_scene = 2,
                     .state = &state,
                     .pin = &pin,
                     .self = &pilot,
                     .guest = &leader,
                     .read = read_field,
                     .notice = notice,
                     .report = log_event};

bool story_approved(const Campaign *q) {
    return q == &c;
}

enum StoryActivity story_activity(int32_t id) {
    return id == 2010 ? STORY_CAMPAIGN : STORY_NONE;
}

bool player_linked(void) {
    return true;
}

uint16_t story_recovery(const Campaign *q) {
    return q == &c && !movie ? 910 : 0;
}

bool story_paused(void) {
    return paused;
}

uint32_t recovery_watching(const Campaign *q) {
    return q == &c ? watching : 0;
}

bool story_watch_live(const Campaign *q) {
    return q == &c && paired_view && !movie;
}

bool story_waiting_for_passenger(const Campaign *q) {
    return q == &c && waiting;
}

bool world_open_space(const Campaign *q, const int32_t point[3]) {
    assert(q == &c);
    ++scans;
    return !blocked && (!block_recent || point[0] < 213000);
}

bool ground_read(uintptr_t img, TandemRead rd, uintptr_t actor, GroundState *out) {
    (void)img;
    (void)rd;
    out->actor = actor;
    return ground;
}

bool ground_rest(const GroundState *f) {
    return f->actor == PILOT;
}

bool ground_moving(const GroundState *f) {
    return f->actor == LEADER;
}

bool actor_position(uintptr_t img, TandemRead rd, uintptr_t actor, uintptr_t *body,
                    int32_t xyz[3]) {
    (void)img;
    (void)rd;
    *body = actor == PILOT ? PILOT_BODY : OTHER_BODY;
    memcpy(xyz, actor == PILOT ? state.xyz1000 : state.candidate_xyz, 12);
    return true;
}

bool campaign_cell(uintptr_t img, TandemRead rd, const TandemIdentity *self, uint32_t *scene,
                   float *center) {
    (void)img;
    (void)rd;
    assert(self == &pilot);
    *scene = c.scene + changed_cell;
    memcpy(center, c.center, 12);
    return true;
}

bool guest_pair_valid(uintptr_t img, TandemRead rd, const TandemIdentity *self,
                      const GuestSeat *proof) {
    (void)img;
    (void)rd;
    return self == &pilot && proof == &pin;
}

bool guest_movie_active(uintptr_t img, TandemRead rd, const GuestSeat *proof) {
    (void)img;
    (void)rd;
    (void)proof;
    return movie;
}

static void place(uintptr_t actor, const float *p) {
    assert(actor == PILOT && p[3] == 1 && (scenario || (p[0] >= 199 && p[0] <= 204)) && !blocked
           && !movie && !changed_cell);
    assert((c.down || (passage && p[1] >= 65.0)) && c.linked && !paused);
    for (unsigned i = 0; i < 3; i++)
        delayed[i] = (int32_t)lroundf(p[i] * 1000);
    if (!defer)
        memcpy(state.xyz1000, delayed, sizeof(delayed));
    ++moved;
}

bool guest_bind(uintptr_t img, TandemRead rd, GuestABI *api) {
    (void)img;
    (void)rd;
    api->position_guest = place;
    return true;
}

static bool step(unsigned marker, unsigned attempt, int x, uint64_t since) {
    c.now += 100;
    state.candidate_xyz[0] = c.peer_xyz[0] = x;
    return recovery_landing(&c, attempt, marker, since);
}

static void walk(unsigned attempt) {
    for (int i = 0; i < 11; i++)
        assert(!step(0, attempt, 200000 + i * 300, 0));
}

static void ascent_run(unsigned frames, int height) {
    for (unsigned j = 0; j < frames; j++) {
        c.now += 100;
        state.candidate_xyz[0] = c.peer_xyz[0] = j % 32 < 25 ? 200000 : 232000;
        state.candidate_xyz[1] = c.peer_xyz[1] = height;
        player_ascent(&c);
    }
}

static void ascent_test(void) {
    for (unsigned role = 0; role < 2; role++)
        for (unsigned f = 0; f < 12; f++) {
            unsigned n = moved;
            c.host = role;
            c.down = false;
            c.peer_down = f == 1;
            c.epoch++;
            state.xyz1000[0] = state.xyz1000[1] = 0;
            passage = f == 2 ? 0 : 530;
            ground = f != 3;
            blocked = f == 4;
            paused = f == 5;
            movie = f == 6;
            changed_cell = f == 7;
            defer = f == 8;
            c.synced = f != 9;
            block_recent = false;
            if (f == 10)
                c.peer_scene++;
            ascent_run(23, 76000);
            assert(n == moved);
            ascent_run(64, f == 11 ? 59000 : 76000);
            assert(moved == n + (!f || f == 8));
            if (!f || f == 8) {
                state.xyz1000[0] = state.xyz1000[1] = 0;
                ++leader.handle;
                passage = 520;
                ascent_run(64, 80000);
                assert(moved == n + 1); /* no re-arm by an actor or marker change */
            }
            if (f == 10)
                c.peer_scene--;
        }
    puts("PASS ascent: either pilot, high ground only, 24 cases, no second pull on a stale landing "
         "or a changed seat");
}

#include "tests/pilot/landing.inc"
#include "tests/pilot/spectator_ground.inc"

int main(void) {
    ground = true;
    for (unsigned i = 0; i < 2; i++) {
        c.host = i == 1;
        c.down = false;
        ++c.epoch;
        walk(1);
        assert(!step(910, 1, 232000, c.now - 500));
        c.down = true;
        walk(1);
        assert(!step(911, 1, 232000, c.now - 500));
        blocked = true;
        assert(!step(910, 1, 232000, c.now - 500));
        blocked = false;
        movie = true;
        assert(!step(910, 1, 232000, c.now - 500));
        movie = false;
        changed_cell = true;
        assert(!step(910, 1, 232000, c.now - 500));
        changed_cell = false;
        assert(step(910, 1, 232000, c.now - 500));
        assert(moved == i + 1);
        state.xyz1000[0] = 0;
        walk(1);
        assert(step(910, 1, 232000, c.now - 500));
        assert(moved == i + 1);
        ground = false;
        walk(2);
        assert(!step(910, 2, 232000, c.now - 500));
        assert(step(910, 2, 232000, c.now - 4100));
        assert(moved == i + 1);
        ground = true;
        walk(3);
        paused = true;
        assert(!step(910, 3, 232000, c.now - 500));
        paused = false;
        c.center[2] += 4096;
        assert(!step(910, 3, 232000, c.now - 500));
        c.peer_down = true;
        assert(!step(910, 3, 232000, c.now - 4500));
        c.peer_down = false;
    }
    /* Also exercise a delayed or unsuccessful placement, idle scans at
       high frame rate and a fresh body reusing the same actor address. */
    for (unsigned role = 0; role < 2; role++) {
        unsigned start = moved;
        c.host = !!role;
        c.down = true;
        ++c.epoch;
        ground = true;
        defer = true;
        memset(state.xyz1000, 0, sizeof(state.xyz1000));
        walk(11);
        for (unsigned j = 0; j < 3; j++)
            assert(!step(0, 11, 215000, 0));
        block_recent = true;
        uint64_t since = c.now - 550;
        unsigned reads = scans;
        assert(!step(910, 11, 248000, since)); /* most recent section is occupied */
        for (unsigned n = 0; n < 48; n++) {
            c.now += 1;
            assert(!recovery_landing(&c, 11, 910, since));
        }
        assert(scans == reads + 1 && moved == start);
        assert(!step(910, 11, 248000, since)); /* older contact, status still pending */
        assert(moved == start + 1 && scans == reads + 2);
        assert(!step(910, 11, 248000, since));
        memcpy(state.xyz1000, delayed, sizeof(delayed));
        assert(step(910, 11, 248000, since) && moved == start + 1);
        block_recent = false;
        memset(state.xyz1000, 0, sizeof(state.xyz1000));
        walk(12);
        assert(!step(910, 12, 232000, c.now - 400));
        assert(moved == start + 2);
        paused = true;
        assert(!step(910, 12, 232000, c.now - 500));
        paused = false;
        ++leader.handle;
        walk(12);
        assert(!step(910, 12, 232000, c.now - 500));
        assert(moved == start + 2); /* no second move after a lost receipt */
        assert(step(910, 12, 232000, c.now - 4500) && moved == start + 2);
        walk(13);
        ++leader.handle;
        defer = false;
        assert(!step(910, 13, 232000, c.now - 500) && moved == start + 2);
        ground = false;
        state.candidate_xyz[1] = c.peer_xyz[1] = 45000;
        assert(!step(910, 14, 1000, c.now - 500)); /* close, but a different floor */
        assert(step(910, 14, 1000, c.now - 4500));
        state.candidate_xyz[1] = c.peer_xyz[1] = 0;
    }
    ascent_test();
    terrain_cases();
    spectator_ground_cases();
    puts("PASS local arrival: delayed/refused placement, bounded occupancy, alternative ground "
         "contact, replaced seat and high ledge");
    puts("PASS checkpoint landing: either role, occupied, clip, changed cell, once only, fallback "
         "in place, team wipe");
}
