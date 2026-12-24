#ifndef TANDEM_TEST_OVERLAP
#define TANDEM_TEST_OVERLAP

/* An accepted menu request and AC6's map-stop vote are separate edges.
   Deliberately let the latter arrive late and retire first. A vote on top
   of a dialog can also occlude its layer, without dismissing it. */
static void read_covered(unsigned seat) {
    select_rig(seat);
    Fixture *f = active;
    f->manager[0x83] = f->manager[0x84] = 0;
    ptr(f->active_menu[0], 8, f->active_menu[0]);
    f->step[0x161] = 1;
    unsigned before = read_steps[seat];
    reading_frame((uintptr_t)f->step, (uintptr_t)f->misc, read_mock);
    assert(read_steps[seat] == before + 1 && f->step[0x161] == 1);
    save_rig();
}

static void read_menus(const unsigned page[2], unsigned covered, bool time, unsigned dt) {
    clock_ms += dt;
    for (unsigned i = 0; i < 2; i++) {
        if (covered & (1u << i))
            read_covered(i);
        else
            read_local(i, (int)page[i]);
    }
    for (unsigned i = 0; i < 2; i++) {
        rigs[i].c.showtime = (TcMoment){.at = time ? clock_ms : 0, .rtt = 22};
        step(i, 0);
    }
}

typedef struct {
    unsigned count, slips, extra, advanced, retagged, stuck, borrowed;
} PageTrials;

static PageTrials overlap_rounds(void) {
    PageTrials t = {0};
    for (unsigned first = 0; first < 2; first++)
        for (unsigned closer = 0; closer < 2; closer++)
            for (unsigned kind = 1; kind < 3; kind++)
                for (unsigned single = 0; single < 2; single++)
                    for (unsigned time = 0; time < 2; time++)
                        for (unsigned lag = 0; lag < 3; lag++)
                            for (unsigned mask = 0; mask < 3; mask++) {
                                read_setup();
                                unsigned page[2] = {kind, kind}, late = 1 - first;
                                if (single)
                                    page[first] = 0;
                                for (unsigned j = 0; j < 26; j++)
                                    read_menus(page, 0, time, 16);
                                page[first] = 0;
                                for (unsigned j = 0; j < 22; j++)
                                    read_menus(page, 0, time, 16);
                                unsigned start[2] = {read_run[0], read_run[1]};
                                uint8_t tag = rigs[late].cache.input.reader.tag;
                                assert(tag && rigs[first].cache.input.reader.waiting
                                       && rigs[late].cache.input.reader.waiting);
                                unsigned changed = 0;
                                for (unsigned attempt = 0; attempt < 2; attempt++) {
                                    assert(!rigs[first].owner.ticket.action
                                           && !rigs[late].owner.ticket.action);
                                    rigs[first].drops = lag;
                                    native_start_button(first, 7, 1);
                                    for (unsigned j = 0; j < 48; j++) {
                                        unsigned opaque = j < lag     ? 0
                                                          : mask == 0 ? (1u << first)
                                                                      : 3;
                                        read_menus(page, opaque, time, 16);
                                        if (rigs[late].cache.input.reader.tag != tag)
                                            changed = 1;
                                    }
                                    assert(rigs[first].cache.me.pause && rigs[first].cache.me.opened
                                           && rigs[late].cache.me.pause
                                           && rigs[late].cache.me.opened);
                                    rigs[closer].drops = lag;
                                    put64(rigs[closer].root, 0x68, 0);
                                    for (unsigned j = 0; j < 38; j++) {
                                        read_menus(page, mask == 2 && !j ? 3 : 0, time, 16);
                                        if (rigs[late].cache.input.reader.tag != tag)
                                            changed = 1;
                                    }
                                    assert(!rigs[0].cache.me.pause && !rigs[1].cache.me.pause);
                                }
                                t.count++;
                                t.retagged += changed;
                                unsigned escaped = read_run[first] - start[first];
                                t.slips += !!escaped;
                                t.extra += escaped;
                                t.advanced += read_run[late] - start[late];
                                t.borrowed += rigs[0].controls.pages.bypassed
                                              + rigs[1].controls.pages.bypassed;
                                page[late] = 0;
                                for (unsigned j = 0; j < 135; j++)
                                    read_menus(page, 0, time, 16);
                                for (unsigned i = 0; i < 2; i++)
                                    t.stuck += !!(rigs[i].cache.input.reader.waiting
                                                  || rigs[i].out.reading.page
                                                  || read_run[i] - start[i] < 32
                                                  || rigs[i].controls.pages.hold);
                            }
    return t;
}

static void overlap_test(void) {
    PageTrials t = overlap_rounds();
    printf("Nested pause: %u cases, %u advanced (%u steps), %u late steps, %u changed visits, %u "
           "stuck, %u failed votes.\n",
           t.count, t.slips, t.extra, t.advanced, t.retagged, t.stuck, t.borrowed);
    fflush(stdout);
    assert(t.count == 288 && !t.slips && !t.extra && !t.advanced && !t.retagged && !t.stuck
           && !t.borrowed);
    /* A supply/interaction UI can own the remote root for seconds.
       Don't depend on the second player pressing Esc for a map stop. */
    for (unsigned first = 0; first < 2; first++)
        for (unsigned blocked = 0; blocked < 2; blocked++) {
            read_setup();
            const unsigned empty[2] = {0};
            Fixture *peer = &rigs[!first];
            if (blocked)
                put64(peer->root, 0x78, 128000);
            else
                peer->forbidden = true;
            native_start_button(first, 7, 1);
            for (unsigned j = 0; j < 5; j++)
                read_menus(empty, 1u << first, true, 16);
            unsigned before = read_run[!first];
            for (unsigned j = 0; j < 395; j++)
                read_menus(empty, 1u << first, true, 16);
            assert(!peer->pauses && !peer->resumes && peer->cache.me.opened
                   && peer->cache.me.pause);
            assert(peer->controls.pages.pause_ack && before == read_run[!first]);
            if (blocked) {
                put64(peer->root, 0x78, 0);
                for (unsigned j = 0; j < 5; j++)
                    read_menus(empty, 1u << first, true, 16);
                assert(peer->pauses == 1 && read_run[!first] == before);
            }
            put64(rigs[first].root, 0x68, 0);
            for (unsigned j = 0; j < 20; j++)
                read_menus(empty, 0, true, 16);
            assert(!peer->cache.me.pause && !rigs[first].cache.me.pause
                   && read_run[!first] > before);
            assert(peer->resumes == blocked && !peer->controls.pages.hold);
        }
    puts("Pause overlap: both directions with blocked and refused menus, no live frames during "
         "hold; ordinary resume.");
}
#endif
