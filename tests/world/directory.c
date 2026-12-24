/* Shared campaign model smoke test. Production capture, dispatch,
   timestamps and admission, simulated local actor and in-memory mail. */
#include "tests/world/fixture.h"
#include "tests/world/fixture/directory.h"

static unsigned site;

static void side(bool host) {
    count = 0;
    wl_clear();
    initialize(host);
    site = ws.active[0];
    ctx.peer_scene = ctx.scene = ws.peer_scene = ws.scene = 8;
    wl.peer_scene = wl.scene = 8;
    CHECK(al_ordinary(wl.map, site));
}

static void receive_host(WPacket *p, uint64_t when) {
    ctx.now = w_test_time = when;
    CHECK(world_receive_aged(&ctx, W_MOTION, p, sizeof(WHeader) + sizeof(WFrame), 0, when + 800));
    step(when + 1);
}

/* A registered but invisible body is not active. The seat and name can
   remain registered without an active projection. The range, owner,
   ending and damage systems still need their own evidence. */
static void test_registered_but_unprojected_actor(void) {
    for (unsigned role = 0; role < 2; role++) {
        side(role != 0);
        const WRoute *d = w_route(ctx.mission);
        const WSubject *v = w_subject(d, 301);
        CHECK(v && v->named && v->count == 1);
        unsigned i = w_members[v->first];
        const WArea *a = ws.areas;
        CHECK(wr_labels[i] == 301 && a->area.map == OPENER_MAP);
        uintptr_t slot = a->slots + 16u * (i - w_maps[a->map].first);
        WLEntity *e = wl_at(i);
        CHECK(e && e->truth.state == WORLD_UNKNOWN);
        e->truth = (WLFact){
            .life = 8, .frame = 93, .state = WORLD_ACTIVE, .ap = 5, .maximum = 102, .base = 102};
        e->known = 93;
        e->observed = ctx.now;
        wr_fixture_root(WR_NODES, 1);
        u64(WR_BUCKET + 0x30, WR_NIL);
        u64(WR_BUCKET + 0x38, 1);
        Ac6Node row = {.left = WR_NIL,
                       .right = WR_NIL,
                       .parent = WR_NIL,
                       .number = (210000u + d->mst) * 10000u + 301,
                       .qualifier = -1,
                       .slot = slot};
        put(WR_NODES, &row, sizeof row);
        CHECK(wr_inspect(&ctx, d, a, i, NULL) == WR_EMPTY);
        u64(slot, EXTRA);
        u64(EXTRA + 8, HA + 17);
        u64(EXTRA + 16, slot);
        CHECK(wr_inspect(&ctx, d, a, i, NULL) == WR_HERE);

        /* The named slot can also have an independently evidenced PARTS
           source. Nonzero offset, different ordinal and disjoint generation. */
        enum { CELL_MAP = EXTRA + 0x2000, PARTS_LIST = EXTRA + 0x3000, SOURCE = EXTRA + 0x4000 };

        u64(BLOCK + 8, CELL_MAP);
        i32(CELL_MAP + 0x6b8, 12);
        i32(CELL_MAP + 0x6bc, 130);
        u64(CELL_MAP + 0x6c0, PARTS_LIST);
        u64(EXTRA + 0x320, EXTRA + 0x500);
        u64(EXTRA + 0x500, EXTRA + 0x700);
        u64(EXTRA + 0x708, EXTRA);
        u64(EXTRA + 0x728, SOURCE);
        u64(PARTS_LIST + 3 * 8, SOURCE);
        uint64_t source = 0;
        CHECK(wr_inspect(&ctx, d, a, i, &source) == WR_HERE && (source >> 16) == 134
              && ((source >> 8) & 255) == 3 && (source & 255) == i - w_maps[a->map].first);
        u64(PARTS_LIST + 4 * 8, SOURCE);
        CHECK(wr_inspect(&ctx, d, a, i, &source) == WR_HERE && !source);
        u64(PARTS_LIST + 4 * 8, 0);
        /* Catalog, physical slot, and actor are three separate tests. */
        u64(WR_NODES + 0x30, slot + 16);
        CHECK(wr_inspect(&ctx, d, a, i, NULL) == WR_OTHER);
        u64(WR_NODES + 0x30, slot);
        u16(WR_NODES + 0x28, 0);
        CHECK(wr_inspect(&ctx, d, a, i, NULL) == WR_UNLISTED);
        u16(WR_NODES + 0x28, 65535);
        unsigned before = ws.used;
        WorldEntity snap;
        WorldPopulation total;
        for (unsigned n = 0; n < 3; n++) {
            ctx.now += 200;
            u8(slot + 8, n == 0 ? 0 : n == 1 ? 2 : 5);
            u8(slot + 9, n == 1 ? 2 : 0);
            CHECK(w_census(&ctx));
            CHECK(wr_gap_status(&ctx, e) == WR_HERE);
            CHECK(world_entity(&ctx, i, &snap) && !snap.matched && snap.ap == 5
                  && snap.local
                         == (n == 0   ? BODY_DORMANT
                             : n == 1 ? BODY_PRELOADED
                                      : BODY_LEAVING));
            CHECK(world_population(&ctx, 301, &total) && !total.ended && !total.projected
                  && total.live == 1 && total.unresolved == 1);
            CHECK(ws.used == before && !e->retired && !e->witness.concluded);
        }
        ++e->truth.life;
        CHECK(wr_gap_status(&ctx, e) == WR_NOT_SAMPLED);
        --e->truth.life;
        ctx.now += 2 * W_SCAN + 1;
        CHECK(wr_gap_status(&ctx, e) == WR_NOT_SAMPLED);
    }
    puts("Registration gap: opening 301, active 5/102 AP vs dormant, preloaded or leaving. Both "
         "roles.");
}

static void replacement(void) {
    side(true);
    WPacket p = emitted[0];
    uint32_t life = p.row->lifetime;
    side(false);
    receive_host(&p, 124);
    WTrack *s = w_track(site);
    WorldEntity v;
    CHECK(world_entity(&ctx, site, &v) && v.matched && hp() == 90 && v.lifetime == life);
    /* A completed census loses the active body, not the registered dormant seat. */
    u8(SEAT + 8, 0);
    u8(SEAT + 9, 0);
    step(301);
    CHECK(!ws.units && world_entity(&ctx, site, &v) && v.local == BODY_DORMANT && v.ap == 90
          && !v.matched);
    u8(SEAT + 8, 4);
    u8(SEAT + 9, 4);
    u64(NPC + 8, HA + 8);
    i32(DATA + 0x278, 102);
    step(485);
    CHECK(ws.units && s->life != v.incarnation && !s->bound_to && s->blocked_life == life);
    CHECK(wl.entry[0].request.why == WL_REBIND && wl.entry[0].request.token == s->life);
    p.row->health = 5;
    p.header.serial = 32;
    receive_host(&p, 508);
    CHECK(hp() == 102 && !s->bound_to);
    WLList answer = {.header = p.header};
    answer.header.serial = 33;
    answer.row[0] = wl.entry[0].truth;
    answer.row[0].echo = s->life;
    answer.row[0].proof = 32;
    size_t z = sizeof(WHeader) + sizeof(WLFact);
    /* Whole-packet validation; no partial install, no engine mutation. */
    answer.header.count = 2;
    answer.row[1] = answer.row[0];
    CHECK(!world_receive_aged(&ctx, TC_DIRECTORY, &answer, z + sizeof(WLFact), 0, 1308));
    CHECK(!wl.entry[0].request.floor);
    answer.header.count = 1;
    CHECK(world_receive_aged(&ctx, TC_DIRECTORY, &answer, z, 0, 1308));
    step(516);
    CHECK(!s->bound_to && hp() == 102);
    unsigned old = part_calls;
    p.header.serial = 34;
    receive_host(&p, 536);
    CHECK(hp() == 5 && s->bound_to == life && s->resume_floor == 34 && part_calls == old);
    CHECK(world_entity(&ctx, site, &v) && v.matched && v.ap == 5 && v.incarnation == s->life);
    ProjectionFence fence = world_projection_fence(&ctx, world_key(&ctx, HA + 8));
    CHECK(fence.local == 537 && fence.sender == 1336);
    /* A directory retirement fences the previous pose. No directory
       record can spend AP, conclude a death or start a new lifetime. */
    answer.header.serial = 36;
    answer.row[0] = wl.entry[0].truth;
    answer.row->frame = 35;
    answer.row->ap = 0;
    answer.row->state = WORLD_ENDED;
    CHECK(world_receive_aged(&ctx, TC_DIRECTORY, &answer, z, 0, 1360));
    CHECK(!world_key(&ctx, HA + 8) && hp() == 5);
    p.header.serial = 37;
    p.row->health = 70;
    receive_host(&p, 558);
    CHECK(hp() == 5 && wl.entry[0].truth.state == WORLD_ENDED);
    ctx.epoch++;
    step(581);
    CHECK(world_entity(&ctx, site, &v) && !v.lifetime && !v.recent && !v.matched);
    CHECK(!world_receive_aged(&ctx, TC_DIRECTORY, &answer, z, 0, 1360));
}

static void source(void) {
    side(true);
    WLQuestions q = {.header = {.count = 1,
                                .serial = 7,
                                .scene = 8,
                                .version = W_VERSION,
                                .source = ctx.peer_epoch,
                                .destination = ctx.epoch}};
    WLEntity *e = &wl.entry[0];
    CHECK(e->truth.life && e->local.positive);
    q.row[0] = (WLNeed){
        .life = e->truth.life, .token = 44, .why = WL_REBIND, .placement = e->truth.placement};
    CHECK(world_receive_aged(&ctx, TC_RECOVER, &q, sizeof(WHeader) + sizeof(WLNeed), 0, 400));
    CHECK(!e->request.floor);
    step(121);
    CHECK(e->request.floor > 2 && e->request.floor == e->truth.frame);
    bool ack = false;
    for (unsigned j = 0; j < count; j++)
        if (kind[j] == TC_DIRECTORY) {
            WLList a = {0};
            memcpy(&a, &emitted[j], length[j]);
            CHECK(a.header.count == 1 && a.row->proof == e->request.floor && a.row->echo == 44);
            ack = true;
        }
    CHECK(ack);
}

static void archived_does_not_move(void) {
    side(true);
    i32(DATA + 0x278, 0);
    u8(NPC + 0x366, 1);
    step(130);
    WLEntity *e = wl_at(site);
    CHECK(e->truth.state == WORLD_ENDED && e->witness.concluded && e->end_life);
    ctx.now = w_test_time = 6000;
    e->end_requested = ctx.now;
    unsigned before = count;
    wl_closure(&ctx);
    CHECK(count == before + 1 && kind[before] == W_EDGE && e->end_replies == 1);
    const WFrame *v = &emitted[before].row[0];
    CHECK(v->flags == W_DEFEAT && !v->health && !v->focus && !v->body_epoch && e->observed == 130);
    /* Same slot, changed occupant. */
    u64(NPC + 8, HA + 9);
    ctx.now = w_test_time = 6500;
    e->end_requested = ctx.now;
    wl_closure(&ctx);
    CHECK(count == before + 1);
}

static void fronts(void) {
    OrFronts pool = {.split = true};
    for (unsigned n = 0; n < 20; n++)
        or_offer(pool.side, (ORChoice){n, 3 * 4096 + (int)n});
    for (unsigned n = 20; n < 28; n++)
        or_offer(pool.side + 1, (ORChoice){n, 3 * 4096 + 300 + (int)n});
    or_offer(pool.side, (ORChoice){30, 1});
    ORSelection a = or_merge(&pool, 12);
    unsigned second = 0;
    for (unsigned n = 0; n < a.count; n++)
        second += a.pick[n].seat >= 20 && a.pick[n].seat < 28;
    CHECK(a.pick[0].seat == 30 && a.count == 12 && a.candidates == 29 && second == 5);
}

#include "tests/world/group_evidence.inc"

int main(void) {
    CHECK(w_build_index() && w_install(IMAGE, &mock, get));
    w_ready = true;
    source();
    test_registered_but_unprojected_actor();
    replacement();
    archived_does_not_move();
    fronts();
    counted_group(3320, 5200, 41);
    counted_group(7930, 5800, 56);
    world_stop();
    puts("Directory: active, absent, replacement, fresh owner acknowledgement, no replay, "
         "retirement and retry.");
}
