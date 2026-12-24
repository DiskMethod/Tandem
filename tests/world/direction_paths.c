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

static void command_path(void) {
    unsigned i = ws.active[0];
    ORMap map = or_map(ctx.mission);
    ODDrive src = {
        .key = w_slots[i],
        .life = 15,
        .body = 4,
        .held = W_PLAYER,
        .lane = {{W_PARTNER, 0, {1, 2, 3}}, {W_PLAYER, 0, {0}}},
        .aim = {.trigger = W_PLAYER, .flags = OD_LOCK | OD_LOOK_CLEAR | OD_PREDICT_CLEAR},
        .order = {.row = {1234, 17, 3}, .parameter = -.25f}};
    ODRecord msg = od_pack(&src);
    ODDrive got;
    CHECK(od_unpack(map, &msg, &got) && od_valid(&got, i) && got.order.row.stamp == 1234
          && got.order.parameter == -.25f && got.lane[0].offset[2] == 3
          && got.aim.trigger == W_PLAYER);
    got.aim.flags |= OD_LOOK;
    CHECK(!od_valid(&got, i));
    ODDock *d = od.slot + or_seat(map, i);
    unsigned rev = atomic_load(&w_revision);
    ODLease q = {.expires = w_test_time + 80,
                 .revision = rev,
                 .serial = 5,
                 .incarnation = 15,
                 .ref = w_track(i)->ref},
            copy;
    WTrack *s = w_track(i);
    ODInbox data = {.sequence = 5, .last_sample = 95, .seen = ctx.now, .data = src};
    WRemote p = {.latest = {.lifetime = 15,
                            .flags = W_ACTIVE,
                            .body = src.order.row,
                            .body_epoch = 3,
                            .key = src.key},
                 .previous = {.lifetime = 15, .flags = W_ACTIVE},
                 .frame = 3,
                 .series = 2,
                 .when = ctx.now,
                 .before = ctx.now - 16};
    CHECK(!od_qualified(d, s, &p, &data, &q, ctx.now));
    CHECK(!od_qualified(d, s, &p, &data, &q, ctx.now + 90));
    p.frame++;
    data.sequence = 7;
    data.last_sample += 16;
    q.serial = 7;
    CHECK(od_qualified(d, s, &p, &data, &q, ctx.now + 16));
    atomic_store(&od.ready, true);
    CHECK(od_try(d) && od_post(d, &q) && od_load(d, &copy) && copy.serial == 7);
    unsigned first = od_page_for(atomic_load(&d->serial));
    atomic_fetch_add(&d->pins[first], 1);
    for (unsigned j = 8; j <= 11; j++) {
        q.serial = j;
        CHECK(od_post(d, &q) && od_load(d, &copy) && copy.serial == j && od_number(d) == j);
        CHECK(od_page(d, first)->serial == 7);
    }
    atomic_fetch_sub(&d->pins[first], 1);
    od_drop(d);
    atomic_store(&d->serial, 0);
    CHECK(!od_load(d, &copy));
    atomic_store(&od.ready, false);
}

#include "tests/world/settlement.inc"

static void service_evidence(void) {
    unsigned i = ws.active[0];
    int n = or_seat(od.map, i);
    CHECK(n >= 0);
    WTrack *t = w_track(i);
    OrMessage sent = {.h = {.serial = 81}, .list = {.count = 1, .cap = OR_NORMAL}};
    sent.list.life[0] = t->life;
    sent.list.seat[0] = (uint8_t)n;
    seats.offered = sent.list;
    or_remember(&ctx, &sent);
    Campaign host = ctx;
    host.host = true;
    host.now += 24;
    WHeader h = {.serial = 8, .count = 1};
    OrDelivery ack = {.plan = 81, .local = 1, .drive = 1};
    t->sent = true;
    t->phase = W_ACTIVE;
    CHECK(or_accept_delivery(&host, &h, (const uint8_t *)&ack, sizeof ack, 4, host.now));
    CHECK(or_requested(&host, n, true) && !or_requested(&host, n, false));
    ack.local = 3;
    ++h.serial;
    CHECK(!or_accept_delivery(&host, &h, (const uint8_t *)&ack, sizeof ack, 4, host.now));
    ++t->life;
    CHECK(!or_requested(&host, n, true));
    --t->life;
    host.now += 200;
    CHECK(!or_requested(&host, n, true));
}

static void collision(void) {
    w_path.barrier_write = shield_write;
    w_path.barrier_read = shield_read;
    w_path.ratio = ratio;
    w_path.entity = event_lookup;
    w_path.resist = resistant;
    w_path.invulnerable = invulnerable;
    w_path.bestow = grant;
    w_path.clear = remove_effect;
    encounter(true, true);
    encounter(false, true);
    CHECK(recv_at(0) && recv_at(2));
    step(142);
    WTrack *t = w_track(ws.active[0]);
    WContact p = {
        .ref = t->ref, .read = get, .revision = atomic_load(&w_revision), .pilot_contact = true};
    CHECK(w_live(&ctx, &p.ref, &p.before));
    ChargePrediction a = charge_pre(&p);
    CHECK(a.module == SHIELD && a.before == 1200.f);
    f32(SHIELD + 0x84, 1000.f);
    charge_post(&p, &a);
    float value;
    CHECK(get(SHIELD + 0x84, &value, 4) && value == 1200.f);
    a = charge_pre(&p);
    CHECK(a.module == SHIELD);
    charge_forget(ws.active[0]);
    f32(SHIELD + 0x84, 950.f);
    charge_post(&p, &a);
    CHECK(get(SHIELD + 0x84, &value, 4) && value == 950.f);
}

int main(void) {
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    collision();
    command_path();
    settlement_cases();
    service_evidence();
    settlement_handoff();
    world_stop();
    puts("Owner: same-life contact, explicit aim withdrawal, ordered handoff, readers during "
         "movement.");
    return 0;
}
