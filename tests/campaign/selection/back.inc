/* A native user Back must actually dismiss the other child's list;
   canceling the team ticket is necessary but not sufficient. */
static void make_child(Fixture *f, unsigned replay) {
    put64(f->view, 0, IMAGE + PREPARE_TABLE);
    put32(f->view, 0x3bfc, 2020);
    put32(f->view, 0x5c4, 2);
    put8(f->view, 0x3bfa, (uint8_t)replay);
    ptr(f->view, 0xda0, f->rows + 4);
    put64(f->lambda[0], 0, IMAGE + 0x39c2560);
    put32(f->lambda[0], 8, 2020);
    put64(f->list_owner, 0, IMAGE + STORY_LIST);
    ptr(f->list_owner, 0x1da0, f->ctx);
    ptr(f->view, 0x4e8, f->list_owner + 16);
}

static void list_again(Fixture *f) {
    put64(f->view, 0, IMAGE + STORY_LIST);
    put32(f->view, 0x5c4, 1);
    put8(f->view, 0x258, 0);
    ptr(f->view, 0xda0, f->rows + 2);
    put64(f->lambda[0], 0, IMAGE + STORY_ROW_CLICK);
    put32(f->lambda[0], 8, (uint32_t)f->ids[0]);
    f->c.mission_view = (uintptr_t)f->view;
}

static void test_back_closes_both_preparation_screens(void) {
    unsigned positives = 0, guards = 0;
    for (unsigned first = 0; first < 2; first++)
        for (unsigned replay = 0; replay < 2; replay++)
            for (unsigned requested = 0; requested < 2; requested++) {
                menus(1, 0);
                for (unsigned i = 0; i < 2; i++)
                    put8(rigs[i].ctx, 0x48, (uint8_t)replay);
                spin(4);
                cycle(CAMPAIGN_CONFIRM, 0);
                spin(4);
                cycle(0, CAMPAIGN_CONFIRM);
                spin(4);
                Fixture *a = &rigs[first], *b = &rigs[!first];
                uint64_t token = a->cache.post;
                assert(token && b->cache.post == token && ((token >> 16) & 255) == 1 + replay);
                for (unsigned i = 0; i < 2; i++) {
                    Fixture *f = &rigs[i];
                    f->c.mission_view = 0;
                    make_child(f, replay);
                    select_rig(i);
                    follow_preparation((uintptr_t)f->view, (uintptr_t)f->misc);
                    save_rig();
                }
                if (requested)
                    cycle(first ? 0 : CAMPAIGN_DECLINE, first ? CAMPAIGN_DECLINE : 0);
                else
                    list_again(a);
                spin(14);
                assert(!a->cache.post && !b->cache.post && a->cache.me.order.stage == ORDER_WITHDRAW
                       && b->cache.me.order.stage == ORDER_WITHDRAW);
                assert(b->mail.back_task == token);
                for (unsigned k = 0; k < 2; k++) {
                    Fixture *f = &rigs[k];
                    select_rig(k);
                    callback_clock = f->c.now;
                    uintptr_t v = (uintptr_t)f->view, p = (uintptr_t)f->misc;
                    if (f == a && !requested) {
                        assert(!bridge.back_task);
                        follow_preparation(v, p);
                        assert(!f->backed);
                        save_rig();
                        continue;
                    }
                    assert(back_pending(token, callback_clock));
                    assert(back_owner(memory, IMAGE, v, token));
                    /* Exercise a mismatched id/mode, training, custom handler,
                       non-idle parent and a busy child editor/prompt. */
                    unsigned bad[] = {0,    0x3bfa, 0x3bfc, 0x3c00, 0x258, 0x18f8,
                                      0x68, 0x98,   0x4e8,  0x1870, 0x5c4};
                    for (unsigned j = 0; j < sizeof bad / sizeof *bad; j++) {
                        unsigned n = bad[j];
                        f->view[n] ^= 16;
                        follow_preparation(v, p);
                        f->view[n] ^= 16;
                        assert(!f->backed);
                        guards++;
                    }
                    f->ctx[0x48] ^= 1;
                    follow_preparation(v, p);
                    f->ctx[0x48] ^= 1;
                    guards++;
                    follow_preparation(v, 0);
                    guards++;
                    bridge.issued = token;
                    follow_preparation(v, p);
                    bridge.issued = 0;
                    guards++;
                    bridge.order = token + 1;
                    follow_preparation(v, p);
                    bridge.order = token;
                    guards++;
                    uint64_t saved = callback_clock;
                    callback_clock = bridge.back_until + 1;
                    follow_preparation(v, p);
                    callback_clock = saved;
                    guards++;
                    assert(!f->backed && !bridge.back_issued);
                    follow_preparation(v, p);
                    assert(f->backed == 1 && bridge.back_outcome == token);
                    put8(f->view, 0x258, 0);
                    follow_preparation(v, p);
                    assert(f->backed == 1);
                    save_rig();
                    positives++;
                }
                list_again(a);
                list_again(b);
                spin(6);
                assert(a->cache.returned && b->cache.returned);
                assert(!a->mail.back_task && !b->mail.back_task);
                assert(a->launches == 1 && b->launches == 1);
            }
    printf("Back: %u native dismiss requests, %u ownership/transition refusals; story and replay, "
           "both roles, no reissue.\n",
           positives, guards);
}
