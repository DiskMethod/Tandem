/* Populate synthetic *already observed* body closures in directory order
   opposite to the catalog. No geometry, character sampling or game effects. */
static void counted_group(int mission_id, unsigned subject, unsigned length) {
    const WSubject *spec = w_subject(w_route(mission_id), subject);
    CHECK(spec && !spec->named && spec->count == length && length > 32);
    for (unsigned side = 0; side < 2; side++) {
        count = 0;
        wl_clear();
        initialize(side != 0);
        ctx.peer_scene = ctx.scene = ws.peer_scene = ws.scene = 8;
        ctx.mission = ws.mission = ctx.peer_mission = w_run.mission = game.mission = self.mission =
            mission_id;
        ws.now = ctx.now;
        wl_begin(&ctx);
        CHECK(w_session(&ctx) && wl_same(&ctx) && ws.scan);
        unsigned rev = atomic_load(&w_revision);
        for (unsigned j = length; j--;) {
            unsigned i = w_members[spec->first + j];
            WTrack *s = w_track(i);
            WLEntity *e = wl_at(i);
            CHECK(e);
            uint32_t life = 41 + j;
            *s = (WTrack){.life = side ? life : 2 * life,
                          .bound_to = life,
                          .proof_revision = rev,
                          .terminal = true,
                          .bar_defeat = life};
            e->truth = (WLFact){.life = life, .frame = 333 + j, .state = WORLD_ENDED};
            e->retired = e->witness.life = life;
            e->known = e->truth.frame;
            e->witness.end_frame = e->known;
            e->witness.body = s->life;
            e->witness.revision = rev;
            e->witness.active = 1;
            e->witness.concluded = 90;
        }
        WorldCohort b;
        CHECK(world_cohort(&ctx, subject, &b) && b.count == length);
        for (unsigned j = 0; j < length; j++) {
            uint32_t mask = UINT32_C(1) << (j % 32);
            CHECK(b.life[j] == 41 + j && b.frame[j] == 333 + j
                  && (b.ended[j / 32] & b.confirmed[j / 32] & mask) && !(b.live[j / 32] & mask));
        }
        WLEntity *last = wl_at(w_members[spec->first + length - 1]);
        last->witness.concluded = 0;
        CHECK(world_cohort(&ctx, subject, &b) && b.confirmed[0] == UINT32_MAX
              && !(b.confirmed[(length - 1) / 32] & (UINT32_C(1) << ((length - 1) % 32))));
        ++last->witness.body;
        CHECK(!world_cohort(&ctx, subject, &b) && !b.count);
    }
    printf("Group %u: %u ordered lives, late missing proof and replaced body; both roles.\n",
           subject, length);
}
