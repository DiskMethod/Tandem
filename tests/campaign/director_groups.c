/* Counted endings use the real condition callbacks. Some nominal memberships
   here deliberately differ from the shipped maps, including the 256-row edge. */
#include "tests/campaign/fixture.h"
#include "tests/campaign/fixture/moments.h"

static EdPart slices[3];
static size_t lengths[3];
static unsigned team, part_count, posts, challenge_kind;
static bool resolving;

static bool big_team(const Campaign *c, uint16_t entity, WorldCohort *out) {
    assert(entity == 5200 || entity == 5800);
    *out = (WorldCohort){.count = team};
    for (unsigned j = 0; j < team; j++) {
        unsigned word = j / 32;
        uint32_t bit = UINT32_C(1) << (j % 32);
        out->life[j] = 9 + j;
        out->frame[j] = 500 + 17 * j;
        out->confirmed[word] |= bit;
        if (resolving)
            out->ended[word] |= bit;
        else
            out->live[word] |= bit;
    }
    unsigned last = team - 1;
    if (!c->host) {
        if (challenge_kind == 1)
            out->life[last]++;
        if (challenge_kind == 2)
            out->frame[last]--;
        if (challenge_kind == 3)
            out->confirmed[last / 32] &= ~(UINT32_C(1) << (last % 32));
        if (challenge_kind == 4)
            out->ended[last / 32] = 0;
        if (challenge_kind == 5)
            out->count--;
    } else if (challenge_kind == 8)
        out->confirmed[last / 32] = 0;
    return true;
}

static bool transport_group(uint16_t type, const void *buf, size_t n, bool reliable) {
    if (type != ED_PART)
        return send_frame(type, buf, n, reliable);
    assert(n <= 1000 && n <= sizeof(EdPart) && !reliable && active == rigs && part_count < 3);
    lengths[part_count] = n;
    memcpy(slices + part_count, buf, n);
    assert(slices[part_count].members == team && slices[part_count].first == part_count * 3);
    ++part_count;
    return true;
}

static void turn(void) {
    clock_ms += 65;
    part_count = 0;
    step(0, 0);
    if (part_count) {
        ++posts;
        select_rig(1);
        Campaign *c = &active->c;
        c->now = c->pose_data = clock_ms;
        c->pose_sender = slices[0].packet.stamp;
        assert(part_count == (team + 95) / 96);
        for (unsigned k = part_count; k--;) {
            EdPart v = slices[k];
            size_t n = lengths[k];
            if (challenge_kind == 6 && k == posts % part_count)
                continue; /* complementary losses */
            if (challenge_kind == 7 && k == 0)
                ++v.packet.ticket;
            if (challenge_kind == 9 && k == 0)
                ++v.packet.stamp;
            if (challenge_kind == 10 && k == 0 && (posts & 1))
                v.packet.row[0].frame[0]++;
            assert(story_receive(c, ED_PART, &v, n));
            assert(story_receive(c, ED_PART, &v, n)); /* replay never creates a pair */
            if (challenge_kind == 11 && k == 1)
                ed_suspend(&story.input.moments);
        }
        save_rig();
    }
    step(1, 0);
}

static void resolved(unsigned count, unsigned fail) {
    team = count;
    posts = 0;
    challenge_kind = fail;
    resolving = true;
    moment_live(7930);
    unsigned i = moment_site(7930, MOMENT_POINTS, 2920, 0);
    for (unsigned j = 0; j < 2; j++) {
        rigs[j].c.cohort = big_team;
        rigs[j].c.send = transport_group;
        assert(!check_moment(j, i, true, !j));
    }
    bool closed = false;
    for (unsigned frame = 0; frame < 12; frame++) {
        turn();
        check_moment(0, i, false, true);
        if (check_moment(1, i, false, false)) {
            closed = true;
            break;
        }
    }
    assert(closed == !fail && (fail == 8 ? !posts : posts >= 2));
    if (closed)
        assert((rigs[1].mail.moments.sites[i].consumed & 255) == (1 | MOMENT_REPAIR));
}

static void live(void) {
    team = 41;
    posts = 0;
    challenge_kind = 0;
    resolving = false;
    moment_live(3320);
    unsigned i = moment_site(3320, MOMENT_DEAD, 3020, 0);
    for (unsigned j = 0; j < 2; j++) {
        rigs[j].c.cohort = big_team;
        rigs[j].c.send = transport_group;
        assert(!check_moment(j, i, true, j));
    }
    for (unsigned k = 0; k < 36; k++) {
        turn();
        check_moment(0, i, false, false);
        assert(!check_moment(1, i, false, true));
    }
    assert(posts >= 2);
    /* A real contradiction may hold the early local result for only a
       bounded time. It cannot decide an ending or permanently freeze. */
    bool free = false;
    for (unsigned k = 0; k < 35; k++) {
        turn();
        check_moment(0, i, false, false);
        if (check_moment(1, i, false, true)) {
            free = true;
            break;
        }
    }
    assert(free);
}

static void bad_shapes(void) {
    team = 256;
    resolving = true;
    challenge_kind = 0;
    const Area *a = story_map(7930);
    unsigned i = moment_site(7930, MOMENT_POINTS, 2920, 0);
    EdPart good = {.members = 256, .packet = {.count = 3}};
    WorldCohort value;
    EdRow all[WORLD_GROUP_WORDS];
    assert(big_team(&rigs[0].c, 5800, &value));
    assert(ed_collect(a, i, ED_CONCLUDED, &value, all));
    memcpy(good.packet.row, all, sizeof good.packet.row);
    assert(ed_fragment_valid(a, &good));
    EdPart bad = good;
    bad.first = 1;
    assert(!ed_fragment_valid(a, &bad));
    bad = good;
    bad.reserved[4] = 1;
    assert(!ed_fragment_valid(a, &bad));
    bad = good;
    bad.members = 257;
    assert(!ed_fragment_valid(a, &bad));
    bad = good;
    bad.packet.row[2].site++;
    assert(!ed_fragment_valid(a, &bad));
    bad = good;
    bad.packet.row[2].life[31] = 0;
    assert(!ed_fragment_valid(a, &bad));
    bad = good;
    bad.packet.row[2].count = 0;
    assert(!ed_fragment_valid(a, &bad));
    all[7].ended ^= UINT32_C(1) << 31;
    assert(!ed_complete(a, all, 256)); /* no all-dead conclusion */
    value.count = 257;
    assert(!ed_collect(a, i, ED_CONCLUDED, &value, all));
}

int main(void) {
    install_test();
    bad_shapes();
    live();
    const unsigned sizes[] = {33, 41, 56, 64, 96, 97, 158, 192, 193, 255, 256};
    for (unsigned j = 0; j < sizeof(sizes) / sizeof(*sizes); j++)
        resolved(sizes[j], 0);
    for (unsigned j = 1; j <= 11; j++)
        resolved(256, j);
    puts("Groups: 41-member opposition expires; 33..256 exact endings; no receipt from lost pages, "
         "stale attempts, pauses or missing members.");
    return 0;
}
