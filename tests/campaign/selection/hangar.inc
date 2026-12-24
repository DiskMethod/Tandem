/* A named garage behind a dialog is not interactive. These shapes match
   the XML owner observed on 1.9. Neither manager[0x70] nor [0x7c] is set. */
static void hangar_fixture(Fixture *f, unsigned k) {
    f->c.mission_view = 0;
    f->c.mission = f->state.mission = 9001;
    ptr(f->manager, 0xa0, f->active_menu[0]);
    f->active_menu[0][0x19] = 1;
    ptr(f->active_menu[0], 8, f->active_menu[1]);
    ptr(f->active_menu[1], 0, f->active_menu[0]);
    ptr(f->active_menu[1], 16, f->active_menu[0]);
    ptr(f->active_menu[1], 0x28, f->panel_name[1]);
    const char *name = k ? "01_GarageSubMenu" : "01_GarageTopMenu";
    for (unsigned j = 0; name[j]; j++)
        f->panel_name[1][j] = (uint8_t)name[j];
    f->manager[0x11] = 1;
    put64(f->view, 0, IMAGE + STORY_GARAGE_XML);
    put64(f->view, 0x60, 1);
    put16(f->view, 0x180, 0xffff);
    put32(f->view, 0x5c0, 5);
    put32(f->view, 0x5c4, 0);
    ptr(f->view, 0xce0, f->panel_name[1]);
    const uint32_t top[] = {102002, 100002, 101001, 0, 100004};
    const uint32_t sub[] = {104001, 104003, 104010, 102004, 0};
    for (unsigned i = 0; i < 5; i++)
        put32(f->rows[i], 0x10, (k ? sub : top)[i]);
}

static void hangar_render(Fixture *f) {
    xml_observe((uintptr_t)f->view, (uintptr_t)f->misc);
}

static void hangar_test(void) {
    PointBook book;
    for (unsigned k = 0; k < 2; k++) {
        menus(0, 0);
        for (unsigned i = 0; i < 2; i++)
            hangar_fixture(rigs + i, k ^ i);
        spin(8);
        for (unsigned frame = 0; frame < 6; frame++) {
            for (unsigned i = 0; i < 2; i++) {
                select_rig(i);
                hangar_render(active);
                hangar_sample(memory, IMAGE, (uintptr_t)active->manager, (uintptr_t)active->root,
                              clock_ms);
                assert(hangar_ready() == (frame >= 3));
                assert(!story_lobby());
                assert((activity_now(&story.me) == DUO_GARAGE) == (frame >= 3));
                unsigned f = story_point_facts(&active->c, &book);
                assert(f == (frame >= 3 ? (PR_REST | PR_GARAGE | PR_BOOKS) : PR_REST));
                assert(atomic_load(&control.hangar.source) & HANGAR_INPUT);
                assert(!(atomic_load(&control.hangar.source) & (HANGAR_MAIN | HANGAR_LOADED)));
                assert(!active->launches && !active->moves && !active->pauses);
                save_rig();
            }
            spin(1);
        }
        select_rig(k);
        uintptr_t manager = (uintptr_t)active->manager, root = (uintptr_t)active->root;
        assert(hangar_ready());
        for (unsigned fail = 0; fail < 15; fail++) {
            ControlBridge saved = control;
            hangar_render(active);
            if (fail < 9) {
                unsigned bit = (unsigned[]){0, 5, 14, 0x46, 0x48, 0x49, 0x53, 0x56, 0x61}[fail];
                active->manager[0x30 + bit] = 1;
                hangar_sample(memory, IMAGE, manager, root, clock_ms);
                active->manager[0x30 + bit] = 0;
            } else {
                if (fail == 9)
                    active->manager[0x11] = 0;
                if (fail == 10)
                    active->manager[0xd0] = 7;
                if (fail == 11)
                    active->panel_name[1][0] = 'a';
                if (fail == 12)
                    active->manager[0x70] = 1;
                if (fail == 13)
                    active->root[0x140] = 1;
                hangar_sample(memory, IMAGE, manager, root + (fail == 14), clock_ms);
                active->manager[0x11] = 1;
                active->manager[0xd0] = active->root[0x140] = 0;
                active->panel_name[1][0] = '0';
                active->manager[0x70] = 0;
            }
            assert(!hangar_ready() && story_point_facts(&active->c, &book) == PR_REST);
            memcpy(&control, &saved, sizeof control);
        }
        assert(hangar_ready());
        /* Idle AC6 can stop presenting while the launcher/worker
           continue to run. No stale observation can grant PR_BOOKS.
           With a renewed worker lease only the prior *cadence* may
           survive a gap. A real negative revokes even that. */
        uint64_t at = atomic_load(&control.hangar.opened);
        for (unsigned dt = 239; dt <= 850; dt++) {
            callback_clock = at + dt;
            atomic_store(&control.hangar.lease, callback_clock + 480);
            bool hold = true;
            unsigned flags = story_read_point(&active->c, &book, &hold);
            assert(!!(flags & PR_BOOKS) == (dt < 240));
            assert(hold == (dt >= 240 && dt < 850));
            assert(hangar_ready() == (dt < 240));
            if (dt >= 240) {
                assert(story_point_facts(&active->c, &book) == PR_REST && !book.cycle);
            }
        }
        callback_clock = at + 580;
        bool hold;
        story.writer = WRITER_BUSY;
        assert(story_read_point(&active->c, &book, &hold) == PR_REST && !hold);
        story.writer = WRITER_IDLE;
        story.peer.cleared ^= 2;
        assert(story_read_point(&active->c, &book, &hold) == PR_REST && !hold);
        story.peer.cleared ^= 2;
        hangar_render(active);
        hangar_sample(memory, IMAGE, manager, root, callback_clock);
        assert(hangar_ready());
        hangar_sample(memory, IMAGE, manager, root, callback_clock + 1);
        assert(!hangar_ready() && hangar_phase() == HANGAR_ABSENT);
        callback_clock = clock_ms;
        hangar_clear();
        assert(!hangar_ready());
    }
    /* Control: missing input revokes immediately even before the next
       85ms layer sample. Neither an active layer nor a view alone suffices. */
    for (unsigned child = 0; child <= 1; child++) {
        menus(0, 0);
        for (unsigned i = 0; i < 2; i++)
            hangar_fixture(rigs + i, child);
        spin(7);
        select_rig(0);
        Fixture *f = active;
        uintptr_t v = (uintptr_t)f->view;
        ControlBridge good = control;
        for (unsigned reason = 0; reason < 16; reason++) {
            memcpy(&control, &good, sizeof control);
            if (reason == 1)
                put64(f->view, 0, IMAGE + STORY_GARAGE);
            if (reason == 2)
                put64(f->view, 0x60, 2);
            if (reason == 3)
                put64(f->view, 0x68, 1);
            if (reason == 4)
                put64(f->view, 0x98, 1);
            if (reason == 5)
                put8(f->view, 0x258, 1);
            if (reason == 6)
                put32(f->view, 0x5c0, 4);
            if (reason == 7)
                put32(f->view, 0x5c4, 5);
            if (reason == 8)
                put32(f->rows[0], 0x10, 102001);
            if (reason == 9)
                put32(f->rows[0], 0x10, 103001);
            if (reason == 10)
                put32(f->rows[2], 0x10, 102003);
            if (reason == 11)
                put32(f->rows[2], 0x10, child ? 104001 : 100004);
            if (reason == 12)
                put64(f->rows[2], 0, IMAGE + STORY_ITEM + 8);
            if (reason == 13)
                put64(f->session, 8, 1);
            if (reason == 14)
                atomic_store(&control.hangar.lease, 0);
            if (reason == 15)
                put8(f->view, 0x1870, 1);
            xml_observe(v, reason ? (uintptr_t)f->misc : 0);
            assert(!atomic_load(&control.hangar.controller));
            put64(f->session, 8, 0);
            put8(f->view, 0x1870, 0);
            put64(f->view, 0x68, 0);
            put64(f->view, 0x98, 0);
            put8(f->view, 0x258, 0);
            put64(f->rows[2], 0, IMAGE + STORY_ITEM);
            hangar_fixture(f, child);
        }
        memcpy(&control, &good, sizeof control);
        for (unsigned t = 0; t < 4; t++) {
            uint64_t now = clock_ms + t * 100;
            callback_clock = now;
            hangar_render(f);
            hangar_sample(memory, IMAGE, (uintptr_t)f->manager, (uintptr_t)f->root, now);
            assert(hangar_ready() == (t == 3));
        }
        hangar_sample(memory, IMAGE, (uintptr_t)f->manager, (uintptr_t)f->root, callback_clock + 1);
        assert(!hangar_ready());
        callback_clock = clock_ms;
        hangar_clear();
    }
    puts("Recovery hangar: passive top/submenu in both roles, 30 refusals, no navigation and short "
         "evidence lifetime");
    puts("XML owner: 32 negative controls, two immediate revocations and no menu-slot surrogate.");
    puts("Garage cadence: 1224 freshness boundaries, no inference on a missing frame, busy writer "
         "or changed book.");
}
