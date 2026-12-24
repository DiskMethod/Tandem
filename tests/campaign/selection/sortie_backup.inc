/* Paired selection with real menu dispatch, synthetic clock and a
   delayed recovery worker. Separate relay tests exercise the full
   book and receipt checks; no AC6 profile is opened by these tests. */
static PointPanel garage_panel[2];
static bool now_saved;

static bool can_fly(const Campaign *c, const PointBook *book, bool listed) {
    assert(c->host && c->room && book->cycle && book->available);
    assert(listed == (story.me.plan.mode == MODE_STORY));
    return now_saved;
}

static void saving_pair(unsigned row) {
    garage_choice(0, row);
    now_saved = false;
    for (unsigned i = 0; i < 2; i++) {
        garage_panel[i] = (PointPanel){.code = P_SETTLE};
        rigs[i].c.points = &garage_panel[i];
        rigs[i].c.point_ready = can_fly;
        select_rig(i);
        PointBook b;
        assert((story_point_facts(&active->c, &b) & (PR_BOOKS | PR_LIST)) == (PR_BOOKS | PR_LIST));
    }
    list_confirm(1, 0);
    spin(5);
    if (row == 2)
        for (unsigned k = 0; k < 2; k++)
            assert(!rigs[k].cache.offer.prompt && rigs[k].cache.offer.route);
    spin(4);
    for (unsigned i = 0; i < 2; i++) {
        select_rig(i);
        PointBook target;
        assert((story_point_facts(&active->c, &target) & PR_LIST) && !active->launches);
        assert(story.me.plan.stage == PLAN_READY && story.me.plan.vote == VOTE_YES
               && story.offer.save == CARD_SAVING && !story.offer.prompt);
    }
}

static void test_holding_a_choice_during_backup(void) {
    for (unsigned branch_row = 0; branch_row < 2; branch_row++) {
        for (unsigned t = 0; t < 13; t++) {
            saving_pair(branch_row ? 2 : 0);
            uint32_t original = rigs[0].cache.me.plan.ticket;
            garage_panel[0].code = garage_panel[1].code = P_SAVE;
            spin(1 + t * 3);
            assert(!rigs[0].launches && !rigs[1].launches);
            assert(rigs[0].cache.me.plan.ticket == original
                   && rigs[1].cache.me.plan.ticket == original);
            now_saved = true;
            spin(8);
            assert(rigs[0].launches == 1 && rigs[1].launches == 1);
            for (unsigned i = 0; i < 2; i++) {
                select_rig(i);
                PointBook b;
                assert(!(story_point_facts(&active->c, &b) & PR_BOOKS));
            }
        }
    }
    for (unsigned first = 0; first < 2; first++) {
        saving_pair(0);
        spin(124);
        uint64_t a = rigs[first].cache.offer.prompt, b = rigs[!first].cache.offer.prompt;
        assert(a && b && a != b && rigs[first].cache.offer.save == CARD_NO_BACKUP);
        cycle(CAMPAIGN_CONFIRM, CAMPAIGN_CONFIRM);
        spin(3);
        StoryDecision wrong = current_choice(first);
        assert(wrong.option == CARD_NO_BACKUP && wrong.ticket == a);
        wrong.ticket = b;
        vote_as_seen(first, wrong, CAMPAIGN_CONFIRM);
        list_confirm(first, 0);
        list_confirm(!first, a);
        spin(8);
        assert(!rigs[0].launches && !rigs[1].launches);
        assert(rigs[first].cache.offer.save == CARD_NO_BACKUP
               && rigs[!first].cache.offer.save == CARD_NO_BACKUP);
        list_confirm(first, a);
        spin(8);
        assert(rigs[first].cache.offer.save == CARD_SKIP_SENT && !rigs[0].launches
               && !rigs[1].launches);
        list_confirm(!first, b);
        spin(9);
        assert(rigs[0].launches == 1 && rigs[1].launches == 1);

        saving_pair(0);
        spin(125);
        list_confirm(first, rigs[first].cache.offer.prompt);
        spin(4);
        now_saved = true;
        spin(8);
        assert(rigs[0].launches == 1 && rigs[1].launches == 1);
        assert(!rigs[0].cache.me.plan.protection && !rigs[1].cache.me.plan.protection);
        saving_pair(0);
        spin(125);
        list_confirm(first, rigs[first].cache.offer.prompt);
        spin(4);
        cycle(first ? 0 : CAMPAIGN_DECLINE, first ? CAMPAIGN_DECLINE : 0);
        spin(5);
        now_saved = true;
        spin(6);
        assert(!rigs[0].launches && !rigs[1].launches);

        saving_pair(0);
        spin(125);
        vote_as_seen(first, current_choice(first), CAMPAIGN_CONFIRM);
        spin(5);
        assert(!rigs[0].launches && !rigs[1].launches);
        vote_as_seen(!first, current_choice(!first), CAMPAIGN_CONFIRM);
        spin(9);
        assert(rigs[0].launches == 1 && rigs[1].launches == 1);

        saving_pair(0);
        put32(rigs[first].view, 0x5c4, 1);
        spin(1);
        list_confirm(first, 0);
        spin(3); /* even an extra click after agreement is not a switch */
        now_saved = true;
        spin(10);
        for (unsigned i = 0; i < 2; i++)
            assert(rigs[i].launches == 1 && rigs[i].cache.post
                   && (uint16_t)rigs[i].cache.post == 2010);
    }
    for (unsigned i = 0; i < 8; i++) {
        saving_pair(0);
        unsigned side = i % 2;
        switch (i) {
            case 0:
            case 1:
                garage_panel[side].code = P_DAMAGED;
                break;
            case 2:
            case 3:
                garage_panel[side].code = P_RETRACTED;
                break;
            case 4:
            case 5:
                put32(rigs[side].entries[1], 0, 2);
                break;
            case 6:
            case 7:
                garage_panel[side].code = P_REVIEW_INTERRUPTED;
                break;
        }
        spin(13);
        now_saved = true;
        spin(12);
        assert(!rigs[0].launches && !rigs[1].launches);
    }
    puts("Shared backup: lobby stays eligible, 26 fast launches incl branches, visible double "
         "opt-out, late success, cancel and vetoes.");
}
