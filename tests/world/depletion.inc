static struct {
    unsigned zero, move, flag;
    uint64_t began, changed, ended;
} drop;

static void trace_drop(const char *name, int64_t slot, int64_t life, int64_t value) {
    if (strncmp(name, "npc.end-", 8))
        return;
    CHECK(slot == ws.active[0]
          && life
                 == (ctx.host ? w_track((unsigned)slot)->life : w_track((unsigned)slot)->bound_to));
    if (!strcmp(name, "npc.end-zero")) {
        ++drop.zero;
        drop.began = ctx.now;
    }
    if (!strcmp(name, "npc.end-graph")) {
        ++drop.move;
        drop.changed = ctx.now;
        CHECK(value == 8);
    }
    if (!strcmp(name, "npc.end-flag")) {
        ++drop.flag;
        drop.ended = ctx.now;
        CHECK(value == 1);
    }
}

static void depletion_clock(void) {
    const unsigned dt[] = {15, 16, 17, 20, 33, 66};
    for (unsigned m = 0; m < W_COUNT(dt); m++) {
        count = 0;
        initialize(true);
        unsigned low = count;
        i32(DATA + 0x278, 18);
        step(160);
        memset(&drop, 0, sizeof drop);
        ctx.report = trace_drop;
        unsigned first = count;
        i32(DATA + 0x278, 0);
        step(177);
        CHECK(count == first + 1 && emitted[first].row[0].flags == W_DRAINED);
        unsigned second = count;
        step(177);
        step(191);
        CHECK(count == second); /* no duplicate frame */
        graph(true, 7);
        step(177 + dt[m]);
        CHECK(count == second + 1 && kind[second] == W_EDGE
              && emitted[second].row[0].flags == W_DRAINED
              && emitted[first].header.serial < emitted[second].header.serial);
        u8(NPC + 0x366, 1);
        step(178 + dt[m]);
        step(179 + dt[m]);
        CHECK(drop.zero == 1 && drop.move == 1 && drop.flag == 1 && drop.began == 177
              && drop.changed == 177 + dt[m] && drop.ended == 178 + dt[m]);
        initialize(false);
        CHECK(recv_at(low));
        step(170);
        memset(&drop, 0, sizeof drop);
        ctx.report = trace_drop;
        unsigned deaths = death_calls;
        CHECK(recv_at(first));
        step(184);
        CHECK(hp() == 18 && !drop.zero);
        CHECK(recv_at(first));
        step(185);
        CHECK(hp() == 18 && !drop.zero);
        CHECK(recv_at(second));
        step(184 + dt[m]);
        CHECK(!hp() && drop.zero == 1 && !drop.flag && !drop.move && death_calls == deaths
              && !ws.verified_dead);
        graph(true, 7);
        if (m == 4)
            u64(NPC + 8, HA + 1);
        step(201 + dt[m]);
        CHECK(drop.move == (m != 4) && drop.zero == 1 && !drop.flag);
        if (m == 4)
            u64(NPC + 8, HA);
        CHECK(!ws.verified_dead && death_calls == deaths);
    }
    puts("Depletion clock: two real host pulses 15-66 ms apart, no same-tick confirmation, "
         "separate local graph/end flags and stale binding.");
}

/* AP-zero, dying and finished are deliberately distinct. Replay a long
   interval with no end bit, then either a local completion or a host
   terminal. None of the early rows may grant death/credit on its own. */
static void depletion_edges(void) {
    count = 0;
    initialize(true);
    i32(DATA + 0x278, 18);
    step(160);
    unsigned low = 2, first = count;
    CHECK(emitted[low].row[0].health == 18);
    i32(DATA + 0x278, 0);
    step(206);
    unsigned second = count;
    step(241);
    unsigned repeat = count;
    step(438);
    CHECK(first < second && second < repeat && count > repeat && kind[first] == W_EDGE
          && kind[second] == W_EDGE && kind[repeat] == W_MOTION);
    CHECK(!w_track(ws.active[0])->terminal && !ws.verified_dead);
    for (unsigned k = first; k <= repeat; k++)
        CHECK(!emitted[k].row[0].health && emitted[k].row[0].flags == W_DRAINED);
    unsigned end = count;
    u8(NPC + 0x366, 1);
    step(12618);
    CHECK(count > end && kind[end] == W_EDGE && (emitted[end].row[0].flags & W_DEFEAT));
    for (unsigned m = 0; m < 5; m++) {
        initialize(false);
        CHECK(recv_at(low));
        step(175);
        CHECK(hp() == 18);
        unsigned dying = death_calls, ap = heal_calls;
        if (m == 2) {
            CHECK(recv_at(second));
            step(258);
            CHECK(recv_at(first));
        } else if (m == 3) {
            CHECK(recv_at(second));
            step(258);
        } else if (m != 4) {
            CHECK(recv_at(first));
            step(222);
            CHECK(recv_at(first));
        }
        if (m != 4)
            step(m >= 2 ? 287 : 239);
        CHECK(hp() == 18 && death_calls == dying && !ws.verified_dead);
        if (m == 4)
            CHECK(recv_at(first)); /* independent edges in one receive tick */
        CHECK(recv_at(m == 2 || m == 3 ? repeat : second));
        step(m == 2 || m == 3 ? 442 : 274);
        CHECK(hp() == 0 && heal_calls == ap + 1 && death_calls == dying && !ws.kill
              && !ws.verified_dead);
        CHECK(!w_track(ws.active[0])->dead_handled && !w_track(ws.active[0])->bar_defeat);
        CHECK(recv_at(repeat) && recv_at(low));
        step(479);
        CHECK(hp() == 0 && heal_calls == ap + 1 && death_calls == dying);
        step(12570);
        if (m & 1)
            u8(NPC + 0x366, 1);
        CHECK(recv_at(end));
        step(12635);
        CHECK(!hp() && death_calls == dying + !(m & 1) && ws.verified_dead == 1);
        CHECK(recv_at(repeat) && recv_at(end));
        step(12690);
        CHECK(heal_calls == ap + 1 && death_calls == dying + !(m & 1) && ws.verified_dead == 1);
    }
    for (unsigned m = 0; m < 13; m++) {
        initialize(false);
        if (m != 0)
            CHECK(recv_at(low));
        step(175);
        int expected = hp();
        unsigned deaths = death_calls;
        CHECK(recv_at(first));
        step(221);
        WPacket p = emitted[second];
        WFrame *f = p.row;
        switch (m) {
            case 1:
                u8(DATA + 0x384, 1);
                break;
            case 2:
                u8(DATA + 0x384, 4);
                i32(DATA + 0x2c4, 1);
                break;
            case 3:
                u8(DATA + 0x384, 8);
                f32(DATA + 0x2c8, .4f);
                break;
            case 4:
                u8(NPC + 0x365, 0x20);
                break;
            case 5:
                u8(POLICY + 0x28, 1);
                break;
            case 6:
                allied = true;
                break;
            case 7:
                f->placement ^= 2;
                break;
            case 8:
                f->maximum++;
                break;
            case 9:
                f->base++;
                break;
            case 10:
                f->lifetime++;
                break;
            case 11:
                step(1100);
                break;
            case 12:
                f->flags = 0;
                break;
        }
        CHECK(world_receive(&ctx, W_EDGE, &p, length[second]));
        step(m == 11 ? 1140 : 280);
        allied = false;
        CHECK(hp() == expected && death_calls == deaths && !ws.verified_dead);
    }
    for (unsigned m = 0; m < 7; m++) {
        WFrame f = emitted[second].row[0];
        if (m < 5)
            f.flags |= 1u << m;
        if (m == 5)
            f.health = 1;
        if (m == 6)
            f.arms[0] = emitted[low].row[0].arms[0];
        CHECK(!w_frame_ok(&f));
    }
    puts("Depletion: 12.4s AP-to-terminal interval, duplicate, reordering, lost first edge, either "
         "completion and 20 controls.");
}
