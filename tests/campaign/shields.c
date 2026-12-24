#include "tests/world/fixture.h"
#include "tests/world/fixture/encounter.h"
#include "tests/world/fixture/roster.h"

bool od_pose_sample(uintptr_t image, TandemRead read, uintptr_t actor, PoseSample *out) {
    (void)image;
    (void)read;
    (void)actor;
    (void)out;
    return false;
}

bool pose_sample(uintptr_t image, TandemRead read, uintptr_t actor, PoseSample *out) {
    return od_pose_sample(image, read, actor, out);
}

/* The two roles run consecutively using the copied packet, not a
   hand-written receiver result. All actors and engine calls are fake. */
static unsigned ag_attempts, ag_commits, ag_pulse;
static bool ag_refuse, ag_unclear;

static uint8_t ag_input(uintptr_t mod, const void *p, uint64_t n) {
    ++ag_commits;
    uint8_t ret = shield_read(mod, p, n);
    return ag_unclear ? 0 : ret;
}

static uint8_t ag_bestow(uintptr_t who, int32_t id) {
    if (id == 62502009) {
        CHECK(who == NPC);
        ++ag_pulse;
        return 1;
    }
    return grant(who, id);
}

static bool ag_send(uint16_t k, const void *p, size_t n, bool reliable) {
    if (k == W_PHASE) {
        ++ag_attempts;
        CHECK(reliable);
        if (ag_refuse)
            return false;
    }
    return produce(k, p, n, reliable);
}

static void ag_bind(void) {
    w_path.barrier_write = shield_write;
    w_path.barrier_read = ag_input;
    w_path.ratio = ratio;
    w_path.entity = event_lookup;
    w_path.resist = resistant;
    w_path.invulnerable = invulnerable;
    w_path.bestow = ag_bestow;
    w_path.clear = remove_effect;
    ag_attempts = ag_commits = ag_pulse = 0;
    ag_refuse = ag_unclear = false;
}

static void schedule(void) {
    ag_bind();
    encounter(true, true);
    ctx.send = ag_send;
    WTrack *s = w_track(ws.active[0]);
    step(174);
    CHECK(kind[count - 1] == W_PHASE && !s->follow_phase);
    ag_attempts = 0;
    unsigned serial = ws.serial;
    const float v[] = {1000.f, 0.f, -.0001f, 0.f, 30.f, 1500.f, 1501.f, 2654.f, 3000.f};
    for (unsigned j = 0; j < W_COUNT(v); j++) {
        const bool edge = j == 1 || j == 4 || j == 6 || j == 8;
        f32(SHIELD + 0x84, v[j]);
        s->rush = true;
        unsigned k = count;
        step(230 + 34 * j);
        CHECK(count > k && kind[count - 1] == (edge ? W_PHASE : W_ARMOR));
        CHECK(!s->follow_phase && s->armor.barrier == v[j] && ws.serial > serial);
        serial = ws.serial;
    }
    CHECK(ag_attempts == 4 && ws.shield_edges == 5);
    f32(SHIELD + 0x84, 0.f);
    s->rush = true;
    ag_refuse = true;
    step(571);
    CHECK(s->armor.barrier == 3000.f && ws.shield_declined == 1 && s->rush);
    ag_refuse = false;
    step(590);
    CHECK(s->armor.barrier == 0 && !s->rush && !s->charge_rush && ag_attempts == 6);
    /* Every ordinary refresh is lost. A discrete phase carries a
       reliable full predecessor, even if the phase arrives first. */
    unsigned last = count - 1;
    CHECK(kind[last] == W_PHASE);
    encounter(false, true);
    CHECK(recv_at(0) && recv_at(last));
    step(141);
    CHECK(!ag_commits && !ws.shields);
    CHECK(recv_source(last));
    step(161);
    CHECK(ag_commits == 1 && ws.shields == 1 && !integer(SHIELD + 0x84));
    for (unsigned j = last; j >= 2; j--)
        if (kind[j] == W_PHASE || kind[j] == W_ARMOR)
            CHECK(recv_at(j));
    step(189);
    CHECK(ag_commits == 1 && !integer(SHIELD + 0x84));
}

static void late(unsigned which) {
    ag_bind();
    encounter(true, true);
    CHECK(count == 3 && kind[2] == W_PHASE);
    WArmors msg = {0};
    memcpy(&msg, emitted + 2, length[2]);
    msg.row->effects |= UINT64_C(1) << 13;
    msg.row->barrier = 0.f;
    encounter(false, true);
    CHECK(recv_at(0) && world_receive(&ctx, W_PHASE, &msg, length[2]));
    if (which == 0)
        u64(MOD + 0x148, 0);
    else if (which == 1)
        missing = SHIELD + 0x84;
    else if (which == 2)
        ag_unclear = true;
    else
        f32(SHIELD + 0x60, 3500.f);
    step(144);
    WTrack *s = w_track(ws.active[0]);
    CHECK(ag_pulse == 1 && s->last_armor == msg.header.serial);
    CHECK(ag_commits == (which == 2) && ws.shield_held == (which != 2));
    CHECK(s->shield.serial == (which == 2 ? 0 : msg.header.serial));
    missing = 0;
    u64(MOD + 0x148, SHIELD);
    f32(SHIELD + 0x60, 3000.f);
    switch (which) {
        case 4:
            atomic_fetch_add(&w_revision, 1);
            break;
        case 5:
            msg.row->barrier = 2700;
            msg.header.serial++;
            CHECK(world_receive(&ctx, W_ARMOR, &msg, length[2]));
            break;
        case 6:
            f32(SHIELD + 0x60, 3500.f);
            break;
        case 7:
            u64(SHIELD + 8, PILOT);
            break;
        case 8:
            step(310);
            break;
        case 9:
            u64(MOD + 0x148, SHIELD + 0x200);
            module(SHIELD + 0x200, W_BARRIER, NPC);
            f32(SHIELD + 0x260, 3000.f);
            f32(SHIELD + 0x284, 3000.f);
            break;
    }
    uint64_t when = ctx.now;
    for (int j = 1; j < 6; j++)
        step(when + 18 * j);
    CHECK(!s->shield.serial && ag_pulse == 1);
    CHECK(ag_commits == ((which < 4 || which == 5) ? 1 : 0));
    CHECK(ws.shield_recovered == ((which < 4 && which != 2) ? 1 : 0));
    float actual;
    CHECK(get(SHIELD + 0x84, &actual, 4));
    CHECK(actual == (which == 5 ? 2700.f : which < 4 ? 0.f : 3000.f));
    CHECK(ws.thresholds == 1 && ws.immunity == 1);
}

int main(void) {
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    schedule();
    for (unsigned j = 0; j < 10; j++)
        late(j);
    world_stop();
    puts("charge boundary delivery, rejected send, old samples, missing module, native refusal, "
         "newer authority; no repeated pulse or post-commit retry.");
    return 0;
}
