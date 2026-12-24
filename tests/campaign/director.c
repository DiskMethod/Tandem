/* A live guest-positive mismatch and a proven late close through the
   production callback and story tick. Nothing outside the two fixtures. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/moments.h"
static EdPacket pending;
static size_t bytes;
static unsigned sent;
static bool settled;
static unsigned fault;

static bool observe_team(const Campaign *c, uint16_t actor, WorldCohort *out) {
    assert(actor == 800);
    *out = (WorldCohort){.count = 1,
                         .life = {13},
                         .frame = {128},
                         .live = {!settled},
                         .ended = {settled},
                         .confirmed = {1}};
    if (!c->host) {
        if (fault == 1)
            out->life[0]++;
        if (fault == 2)
            out->confirmed[0] = 0;
        if (fault == 3)
            out->ended[0] = out->live[0] = 0;
        if (fault == 5)
            out->frame[0]--; /* correct life but earlier state */
    }
    return true;
}

static bool route_note(uint16_t type, const void *buf, size_t n, bool reliable) {
    if (type != ED_PACKET)
        return send_frame(type, buf, n, reliable);
    assert(n <= sizeof pending && !reliable && active == rigs);
    memcpy(&pending, buf, n);
    bytes = n;
    sent++;
    return true;
}

static void shared_turn(void) {
    clock_ms += 65;
    step(0, 0);
    if (bytes) {
        select_rig(1);
        active->c.now = clock_ms;
        active->c.pose_data = clock_ms;
        active->c.pose_sender = pending.stamp;
        if (fault == 4)
            pending.ticket++;
        assert(story_receive(&active->c, ED_PACKET, &pending, bytes));
        save_rig();
        bytes = 0;
    }
    step(1, 0);
}

static void challenge(unsigned fail) {
    fault = fail;
    sent = 0;
    bytes = 0;
    settled = true;
    moment_live(2010);
    unsigned i = moment_site(2010, MOMENT_HEALTH, 2241, 0);
    for (unsigned j = 0; j < 2; j++) {
        rigs[j].c.cohort = observe_team;
        rigs[j].c.send = route_note;
        assert(!check_moment(j, i, true, !j));
    }
    bool closed = false;
    for (unsigned j = 0; j < 12; j++) {
        shared_turn();
        check_moment(0, i, false, true);
        if (check_moment(1, i, false, false)) {
            closed = true;
            break;
        }
    }
    assert(sent >= 2 && closed == !fail);
    if (closed)
        assert((rigs[1].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_REPAIR));
}

static void opposition(void) {
    fault = 0;
    sent = 0;
    bytes = 0;
    settled = false;
    moment_live(2010);
    unsigned i = moment_site(2010, MOMENT_HEALTH, 2241, 0);
    for (unsigned j = 0; j < 2; j++) {
        rigs[j].c.cohort = observe_team;
        rigs[j].c.send = route_note;
        assert(!check_moment(j, i, true, j));
    }
    for (unsigned j = 0; j < 36; j++) {
        shared_turn();
        assert(!check_moment(0, i, false, false));
        assert(!check_moment(1, i, false, true));
    }
    assert(sent >= 2); /* genuine host opposition beyond the 2200 ms local window */
    settled = true;
    bool closed = false;
    for (unsigned j = 0; j < 10; j++) {
        shared_turn();
        check_moment(0, i, false, true);
        if (check_moment(1, i, false, true)) {
            closed = true;
            break;
        }
    }
    assert(closed);
}

int main(void) {
    install_test();
    for (unsigned j = 0; j < 6; j++)
        challenge(j);
    opposition();
    unsigned direct = 0, area = 0;
    for (unsigned j = 0; j < AREAS; j++) {
        const MomentSpan *s = moment_span(areas + j);
        unsigned before = direct;
        for (unsigned i = 0; i < s->count; i++)
            direct += ed_site(areas + j, s, i);
        area += direct != before;
    }
    printf("Encounter: %u candidate checks on %u maps; opposition, matching close, changed life, "
           "absent proof, unknown and wrong attempt.\n",
           direct, area);
}
