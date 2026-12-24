/* A correct span is not a proof of order. One mismatching actor is not
   enough to blame a content pack. Exercise positive disagreement, loss
   of evidence, and recovery on the same placement without a death. */
static unsigned placement_notes, placement_marks;

static void placement_report(const char *topic, int64_t a, int64_t b, int64_t c) {
    if (!strcmp(topic, "content.placement")) {
        CHECK(a == 71 && b >= 0 && b < W_MAX && c > 0 && c <= W_MAX);
        ++placement_marks;
    } else if (!strcmp(topic, "content.mismatch")) {
        CHECK((a == TD_LAYOUT || a == TD_BINDING) && b == 2010 && c >= 0 && c < W_MAX);
        ++placement_notes;
    }
}

static void placement_test(void) {
    unsigned map = (unsigned)w_map(OPENER_MAP);
    CHECK(map < W_MAPS);
    unsigned i = w_maps[map].first;
    CHECK(w_alternate(w_maps + map, 30000000, 30001022) == UINT16_MAX - 1);
    CHECK(w_alternate(w_maps + map, 30009006, 30001021) == 0);
    for (unsigned side = 0; side < 2; side++) {
        initialize(side != 0);
        TDWatch watch = {0};
        ctx.content = &watch;
        placement_marks = placement_notes = 0;
        ctx.report = placement_report;
        wl_begin(&ctx);
        CHECK(w_census(&ctx) && w_discover(&ctx) && ws.units == 1);
        WLEntity *e = wl_at(i);
        WTrack *s = w_track(i);
        CHECK(e && s->verified && s->life);
        uint32_t life = s->life;
        s->authority = ctx.now;
        wc_offer(i, s->ref.handle);
        /* Missing modules alone and a positively changed incarnation
           have different meanings. Neither can authorize the new body.
           Even a reused address can already have a new handle. */
        WLive retry;
        missing = NPC + 0x320;
        CHECK(!w_current(&ctx, i, &retry) && !s->verified && s->authority
              && ws.protection[i] == HA);
        u64(NPC + 8, HA + 9);
        CHECK(!w_current(&ctx, i, &retry) && !s->authority && !ws.protection[i]);
        CHECK(s->life == life && !s->terminal && !placement_notes);
        missing = 0;
        u64(NPC + 8, HA);
        CHECK(w_current(&ctx, i, &retry) && !s->authority && s->verified);
        s->authority = ctx.now;
        wc_offer(i, s->ref.handle);
        /* The slot points to a different allocation before its header
           can be read. Drop the prior lease, never adopt the spare actor. */
        uintptr_t origin = s->ref.actor;
        u64(s->ref.slot, EXTRA);
        missing = EXTRA;
        CHECK(!w_current(&ctx, i, &retry) && !s->authority && !ws.protection[i] && !s->verified
              && s->ref.actor == origin && s->life == life);
        missing = 0;
        u64(s->ref.slot, origin);
        CHECK(w_current(&ctx, i, &retry) && !s->authority && s->verified);
        s->authority = ctx.now;
        wc_offer(i, s->ref.handle);
        /* Same pointer and handle. A real direct re-check sees that the
           label is no longer our actor. It never borrows a second seat. */
        label("c3000_0001");
        i32(NPC + 0x4720, 30001017);
        WLive live;
        CHECK(!w_current(&ctx, i, &live) && !s->verified && !s->authority && !ws.protection[i]);
        const WBindReport other = {.step = WB_KEY, .number = 30000000, .kind = 30001021};
        for (unsigned pass = 0; pass < 3; pass++) {
            ctx.now += 200;
            CHECK(w_census(&ctx) && w_discover(&ctx) && !ws.units);
            CHECK(!ws.protection[i] && !s->authority && s->life == life && !s->terminal);
            CHECK(!world_key(&ctx, HA));
            CHECK(td_current(&watch, ctx.room, ctx.epoch, ctx.mission, ctx.now) == TD_NONE);
            if (pass < 2)
                CHECK(wl_body(&ctx, i, e) == BODY_UNBOUND);
            else {
                CHECK(placement_notes == 1 && wl_body(&ctx, i, e) == BODY_MISMATCH);
                CHECK(wl_deficit(&ctx, i, e) == WL_NONE && s->mismatch.alternate == i + 2);
            }
            /* A neighboring actor's repeated failure must not reset this actor's counter. */
            for (unsigned j = 0; j < 2; j++)
                CHECK(w_placement_evidence(&ctx, i + 1, map, &other) == (pass == 2));
        }
        CHECK(td_current(&watch, ctx.room, ctx.epoch, ctx.mission, ctx.now) == TD_LAYOUT);
        CHECK(placement_notes == 2);
        w_placement_mark(&ctx, 71);
        CHECK(placement_marks == 2);
        label("c3000_0000");
        i32(NPC + 0x4720, 30001021);
        ctx.now += 200;
        CHECK(w_census(&ctx) && w_discover(&ctx) && ws.units == 1);
        CHECK(s->life == life && !s->terminal && !s->mismatch.count && s->verified);
        CHECK(td_current(&watch, ctx.room, ctx.epoch, ctx.mission, ctx.now) == TD_NONE);
        w_placement_mark(&ctx, 71);
        CHECK(placement_marks == 2);
        /* Unreadable, unclassified and intermittent bindings do not
           accuse a map. No stale evidence in the next attempt. */
        for (unsigned j = 0; j < 6; j++) {
            ++ws.sweep;
            ctx.now += 200;
            WBindReport changed = other;
            changed.kind += j + 1;
            CHECK(!w_placement_evidence(&ctx, i, map, &changed));
        }
        CHECK(!w_placement_evidence(&ctx, i, map, NULL));
        CHECK(!s->mismatch.at && placement_notes == 2);
        ++ctx.epoch;
        w_placement_mark(&ctx, 71);
        CHECK(placement_marks == 2);
        ctx.report = NULL;
        ctx.content = NULL;
    }
    puts("Placement: positive reciprocal disagreement, two roles, no inferred death, rebound or "
         "extra mark reads.");
}
