/* Replay a completed attempt followed by radio/dialogue and a covered
   garage. No visits to an input owner, no menu actions. */
#ifdef TANDEM_RETURN_HANDOVER
extern void exercise_storage(const StoryCapture seen[2]);
#else
static void exercise_storage(const StoryCapture seen[2]) {
    assert(story_same_capture(seen, seen + 1));
}
#endif
static unsigned background_sample(void) {
    PointBook book = {0};
    bool gap = true;
    unsigned flags = story_read_point(&active->c, &book, &gap);
    assert(!gap && !(flags & PR_LIST));
    if (flags & PR_AFTER_CLEAR)
        assert(book.cleared == story.me.cleared && (flags & PR_BOOKS));
    return flags;
}

static void return_sequence(void) {
    /* Two observed shapes: 23 s between returns after a retry, and
       nearly simultaneous returns but a long delay before either list.
       Time is virtual. Keep the unload interval; a garage isn't inferred
       from the first negative mission ID. */
    for (unsigned lead = 0; lead < 2; lead++)
        for (unsigned skew = 0; skew < 2; skew++) {
            unsigned id = skew ? 4010 : 4020;
            reset();
            for (unsigned k = 0; k < 2; k++) {
                put32(rigs[k].entries[0], 4, id);
                put32(rigs[k].journal, 12, 3);
            }
            spin(6);
            for (unsigned k = 0; k < 2; k++)
                enter(rigs + k, id, k);
            spin(11);
            assert(admitted(0) && admitted(1));
            for (unsigned k = 0; k < 2; k++)
                result_clear(k);
            spin(skew ? 50 : 4);
            for (unsigned k = 0; k < 2; k++)
                put32(rigs[k].entries[0], 0, 3);
            spin(146);
            for (unsigned i = 0; i < 2; i++) {
                unsigned side = i ^ lead;
                Fixture *f = rigs + side;
                unmap_sortie(f);
                spin(6);
                select_rig(side);
                assert(!(background_sample() & PR_AFTER_CLEAR));
                hangar_fixture(f, side);
                f->c.world = true;
                f->c.epoch++;
                f->state.replay = 0;
                f->pilot.mission = 9001;
                if (!i || !skew)
                    f->panel_name[1][0] = 'x';
                if (!i && skew) {
                    spin(190);
                    select_rig(side);
                    callback_clock = clock_ms;
                    hangar_sample(memory, IMAGE, (uintptr_t)f->manager, (uintptr_t)f->root,
                                  clock_ms);
                    assert(!(background_sample() & PR_AFTER_CLEAR));
                    save_rig();
                }
            }
            spin(20);
            StoryCapture examples[2] = {0};
            for (unsigned n = 0; n < 6; n++) {
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    callback_clock = clock_ms;
                    hangar_sample(memory, IMAGE, (uintptr_t)active->manager,
                                  (uintptr_t)active->root, clock_ms);
                    assert(story.me.credit == id && story.peer.credit == id && !hangar_ready()
                           && (background_sample() & PR_AFTER_CLEAR));
                    assert(story_read_capture(&active->c, examples + k));
                    save_rig();
                }
                spin(1);
            }
            exercise_storage(examples);
        }
    puts("Return timing: either role first; independent unload and 23 s lead; no Missions or "
         "input-owner proof.");
}

static void return_passage(void) {
    const uint64_t path = bit_for(4030) | bit_for(4200);
    for (unsigned lead = 0; lead < 2; lead++) {
        reset();
        for (unsigned k = 0; k < 2; k++) {
            put32(rigs[k].entries[0], 4, 4030);
            put32(rigs[k].entries[1], 4, 4200);
        }
        spin(6);
        for (unsigned k = 0; k < 2; k++)
            enter(rigs + k, 4030, k);
        spin(10);
        for (unsigned k = 0; k < 2; k++) {
            assert(admitted(k));
            result_clear(k);
            result_follow(k);
            put32(rigs[k].entries[0], 0, 3);
        }
        spin(7);
        enter(rigs + lead, 4200, 10);
        spin(5);
        enter(rigs + !lead, 4200, 11);
        spin(12);
        for (unsigned k = 0; k < 2; k++) {
            assert(admitted(k) && story_point_leg() == 4200 && !story_point_passage());
            /* The exact same path survives a retry admission only.
               Fresh launches, replays and changed cycles don't inherit it. */
            for (unsigned kind = DUO_INITIAL; kind <= DUO_NATIVE; kind++) {
                StoryFrame frame = story.me;
                frame.duo.ticket = kind;
                OutcomeWork copy = story.outcome;
                claim_chain_admit(&copy, &frame);
                assert(!!copy.chain_claims
                       == (kind == DUO_NATIVE || kind == DUO_CHECKPOINT || kind == DUO_RESTART));
            }
            result_clear(k);
            put32(rigs[k].entries[1], 0, 3);
        }
        spin(16);
        for (unsigned k = 0; k < 2; k++) {
            Fixture *f = rigs + k;
            hangar_fixture(f, k);
            f->panel_name[1][0] = 'x';
            f->c.epoch++;
            f->pilot.mission = 9001;
        }
        spin(20);
        StoryCapture examples[2] = {0};
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            callback_clock = clock_ms;
            hangar_sample(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root,
                          clock_ms);
            assert(!story_point_leg() && story_point_passage() == path);
            assert(background_sample()
                   == (PR_REST | PR_GARAGE | PR_BOOKS | PR_AFTER_CLEAR | PR_CHAIN));
            assert(story_read_capture(&active->c, examples + k) && examples[k].passage == path);
            story.outcome.fresh_claims &= ~bit_for(4030);
            assert(!story_point_passage() && !(background_sample() & PR_CHAIN));
        }
        exercise_storage(examples);
    }
    puts(
        "Passage: direct two-mission return on either role, retry continuity, no fabricated list.");
}

static void turn_capture(void) {
    unsigned count = 0;
    for (unsigned j = 0; j < CONTRACTS; j++) {
        const Contract *x = contracts + j;
        if (!sequence_area(&areas[x->area])->ending)
            continue;
        for (unsigned lead = 0; lead < 2; lead++) {
            reset();
            for (unsigned k = 0; k < 2; k++) {
                put32(rigs[k].entries[0], 4, x->id);
                put32(rigs[k].journal, 12, 5);
            }
            spin(6);
            for (unsigned k = 0; k < 2; k++)
                enter(rigs + k, x->id, k);
            spin(12);
            for (unsigned k = 0; k < 2; k++) {
                assert(admitted(k));
                result_clear(k);
                put32(rigs[k].entries[0], 0, 3);
            }
            spin(8);
            for (unsigned k = 0; k < 2; k++) {
                select_rig(k);
                assert(story.outcome.verified_turn);
                result_cycle(k);
            }
            spin(4);
            for (unsigned k = 0; k < 2; k++) {
                Fixture *f = rigs + k;
                hangar_fixture(f, k);
                f->panel_name[1][0] = 'x';
                f->c.world = true;
                f->c.epoch++;
                f->pilot.mission = 9001;
            }
            spin(10);
            StoryCapture seen[2];
            for (unsigned s = 0; s <= 2; s++) {
                if (s) {
                    unsigned i = (s - 1) ^ lead;
                    put32(rigs[i].profiles, 0x170, 1);
                    put32(rigs[i].journal, 12, 1);
                }
                spin(10);
                for (unsigned k = 0; k < 2; k++) {
                    select_rig(k);
                    callback_clock = clock_ms;
                    hangar_sample(memory, IMAGE, (uintptr_t)active->manager,
                                  (uintptr_t)active->root, clock_ms);
                    assert(!hangar_ready() && !story_lobby()
                           && !(background_sample() & PR_AFTER_CLEAR));
                    bool can = story_read_capture(&active->c, &seen[k]);
                    assert(can == (s == 2));
                    if (s == 2) {
                        assert(seen[k].rollover && seen[k].book.cycle == 2
                               && seen[k].from_cycle == 1 && !seen[k].passage
                               && seen[k].mission == x->id && seen[k].receipt);
                        StoryCapture unused;
                        unsigned before = story.writer;
                        story.writer = WRITER_BUSY;
                        assert(!story_read_capture(&active->c, &unused));
                        story.writer = before;
                        story.peer.pause = 1;
                        assert(!story_read_capture(&active->c, &unused));
                        story.peer.pause = 0;
                        story.peer.outcome.stamp ^= 1;
                        assert(!story_read_capture(&active->c, &unused));
                        story.peer.outcome.stamp ^= 1;
                        story.peer.cleared ^= 1;
                        assert(!story_read_capture(&active->c, &unused));
                        story.peer.cleared ^= 1;
                        story.outcome.verified_turn = 0;
                        assert(!story_read_capture(&active->c, &unused));
                        story.outcome.verified_turn = seen[k].receipt;
                    }
                    save_rig();
                }
            }
            assert(seen[0].receipt == seen[1].receipt && seen[0].wing_epoch == seen[1].wing_epoch
                   && seen[0].host_epoch == seen[1].host_epoch);
            exercise_storage(seen);
            count++;
        }
    }
    assert(count == 6);
    puts("New-cycle capture: 3 routes x either first, no menu; old/split journal, writer, pause, "
         "unearned or stale receipt refused.");
}

static void return_capture(void) {
    turn_capture();
    return_passage();
    return_sequence();
    for (unsigned layer = 0; layer < 2; layer++) {
        flight(2010);
        result_clear(0);
        result_clear(1);
        spin(3);
        for (unsigned k = 0; k < 2; k++) {
            Fixture *f = rigs + k;
            put32(f->entries[0], 0, 3);
            hangar_fixture(f, k);
            if (!layer)
                f->panel_name[1][0] = 'x'; /* 48: no named command yet */
            f->c.world = true;
            f->c.epoch++;
        }
        spin(12);
        for (unsigned k = 0; k < 2; k++) {
            select_rig(k);
            assert(!hangar_ready() && !story_lobby() && story.me.credit == 2010);
            assert(background_sample() == PR_REST); /* no root sample */
            uintptr_t mgr = (uintptr_t)active->manager, root = (uintptr_t)active->root;
            hangar_sample(memory, IMAGE, mgr, root, clock_ms);
            assert(!hangar_ready() && !active->moves && !active->launches);
            assert(background_sample() == (PR_REST | PR_GARAGE | PR_BOOKS | PR_AFTER_CLEAR));
            PointBook ignored = {0};
            assert(story_point_facts(&active->c, &ignored) == PR_REST && !ignored.cycle);
            Story saved = story;
            for (unsigned bad = 0; bad < 12; bad++) {
                switch (bad) {
                    case 0:
                        story.peer.credit = 0;
                        break;
                    case 1:
                        story.writer = WRITER_BUSY;
                        break;
                    case 2:
                        story.writer = WRITER_UNKNOWN;
                        break;
                    case 3:
                        story.outcome.entered_uncleared = false;
                        break;
                    case 4:
                        story.peer.outcome.stamp++;
                        break;
                    case 5:
                        story.peer.outcome.edges = ESD_OFFER;
                        break;
                    case 6:
                        story.me.handoff = NEXT_CHAIN;
                        break;
                    case 7:
                        story.peer.locked ^= 1;
                        break;
                    case 8:
                        story.me.film = 1;
                        break;
                    case 9:
                        story.outcome.fresh_claims = 0;
                        break;
                    case 10:
                        story.peer.retry = 1;
                        break;
                    case 11:
                        story.outcome.epoch++;
                        break;
                }
                assert(!(background_sample() & (PR_BOOKS | PR_AFTER_CLEAR)));
                story = saved;
            }
            callback_clock += HANGAR_FRESH_MS;
            assert(background_sample() == PR_REST);
            active->manager[0x30 + 0x46] = 1;
            hangar_sample(memory, IMAGE, mgr, root, callback_clock);
            assert(!hangar_uncovered() && background_sample() == PR_REST);
            callback_clock = clock_ms;
            save_rig();
        }
    }
    puts("Return capture: dual clear, no command owner or Missions; modal, busy, stale and "
         "mismatched vetoes.");
}
