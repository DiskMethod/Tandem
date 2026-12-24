static void every_contract(void) {
    unsigned sorties = 0, snapshots = 0;
    for (unsigned i = 0; i < CONTRACTS; i++)
        for (unsigned replay = 0; replay < 2; replay++) {
            reset();
            const Contract *x = &contracts[i];
            const Area *a = &areas[x->area];
            unsigned next = (i + 1) % CONTRACTS;
            if (x->group) {
                for (unsigned j = 0; j < CONTRACTS; j++)
                    if (i != j && contracts[j].group == x->group)
                        next = j;
            }
            for (unsigned j = 0; j < 2; j++) {
                Fixture *f = &rigs[j];
                f->ids[0] = x->id;
                f->ids[1] = contracts[next].id;
                /* The replayed contract is already cleared and NOT offered
                   in Missions. STRIDER's successor here matches the garage
                   seen after the paired clear; no save fixture is imported. */
                if (replay) {
                    put8(f->entries[0], 0, 3);
                    if (x->id == 2080)
                        f->ids[1] = 2030;
                }
                f->c.mission_view = (uintptr_t)f->view;
                put8(f->ctx, 0x48, (uint8_t)replay);
                put32(f->view, 0x5c4, j);
                ptr(f->ctx, 0x28, f->ids + 2);
                ptr(f->view, 0xda0, f->rows + 2);
                put32(f->journal, 8, 2);
                for (unsigned n = 0; n < 2; n++) {
                    put32(f->entries[n], 4, f->ids[n]);
                    put32(f->rows[n], 0x98, f->ids[n]);
                    put32(f->lambda[n], 8, f->ids[n]);
                }
            }
            spin(4);
            if (replay)
                for (unsigned k = 0; k < 2; k++) {
                    const StoryFrame *m = &rigs[k].cache.me;
                    assert((m->cleared & bit_for(x->id)) && !(m->available & bit_for(x->id)));
                    assert(m->menu_mode == MODE_REPLAY && (m->menu_mask & bit_for(x->id)));
                }
            cycle(CAMPAIGN_CONFIRM, 0);
            spin(4);
            assert(!rigs[0].launches && !rigs[1].launches);
            cycle(0, CAMPAIGN_CONFIRM);
            spin(5);
            for (unsigned j = 0; j < 2; j++) {
                Fixture *f = &rigs[j];
                assert(f->launches == 1);
                f->c.mission_view = 0;
                put64(f->query, 0, IMAGE + 0x3871aa8);
                ptr(f->query, 0x40, f->command);
                put64(f->query, 0x48, 2);
                put64(f->command, 0, IMAGE + 0x390c0d0);
                put32(f->command, 8, x->id);
                put8(f->command, 13, (uint8_t)replay);
            }
            spin(18);
            for (unsigned n = 0; n < 15; n++) {
                for (unsigned j = 0; j < 2; j++)
                    if (!rigs[j].mail.issued)
                        assert(dispatch_order(j) <= 1);
                spin(1);
            }
            for (unsigned j = 0; j < 2; j++) {
                assert(rigs[j].cache.me.order.stage == ORDER_ISSUED);
                enter(&rigs[j], x->id, j);
                rigs[j].state.replay = (int8_t)replay;
            }
            spin(4);
            assert(admitted(0) && admitted(1));
            sorties++;
            for (unsigned j = 0; j < 2; j++) {
                Fixture *f = &rigs[j];
                assert(!f->cache.post && !f->cache.offer.stage && !f->cache.me.credit);
                if (replay) {
                    assert(f->cache.me.mode == MODE_REPLAY && !f->cache.await_credit
                           && !f->cache.me.due && (f->cache.me.cleared & bit_for(x->id)));
                    if (x->id == 2080)
                        assert(f->cache.me.available == bit_for(2030));
                }
                for (unsigned k = 0; k < a->n_input; k++)
                    assert(!f->cache.me.hit[k] && !f->mail.permit[k]);
            }
            for (unsigned k = 0; k < a->n_marker; k++) {
                unsigned id = markers[a->marker + k].id;
                for (unsigned j = 0; j < 2; j++) {
                    set_checkpoint(&rigs[j], (uint16_t)id);
                    rigs[j].c.scene = 0x32000000u + i;
                    put32(rigs[j].flow, 0xeb0, rigs[j].c.scene);
                }
                spin(3);
                assert(rigs[0].cache.input.agreed_cp == id && rigs[1].cache.input.agreed_cp == id);
                snapshots++;
            }
        }
    printf("all contracts: %u synthetic story/replay sorties and %u matched checkpoint cases\n",
           sorties, snapshots);
}
