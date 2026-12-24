/* Friends can move between rows or share a display name. Focus follows
   the same identity, falling back to Back if that friend leaves the page. */
static void follow_friend(AcPage *page, const AcPage *prior, const MenuChoice *old,
                          const CoMenu *menu, bool directory_ready) {
    if (!prior->layout || prior->owner != page->owner)
        return;
    if (prior->layout == page->layout) {
        page->prior_layout = prior->prior_layout;
        memcpy(page->follow, prior->follow, sizeof page->follow);
        return;
    }
    for (unsigned i = 0; i < prior->count; i++) {
        unsigned key = prior->items[i].key;
        /* Once the initial search is over, an arriving campaign must
           never turn the player's Refresh or Back press into a request. */
        if (directory_ready && menu->page == WING_DIRECTORY && old[0].op
            && (key == KEY_BACK
                || (key && key <= CO_ROWS && old[key - 1].op == CHOICE_SESSION
                    && old[key - 1].arg == TS_BROWSE))) {
            page->prior_layout = prior->layout;
            for (unsigned j = 0; j < page->count; j++) {
                unsigned k = page->items[j].key;
                if (key == KEY_BACK ? k == KEY_BACK
                                    : k && k <= CO_ROWS && menu->choice[k - 1].op == CHOICE_SESSION
                                          && menu->choice[k - 1].arg == TS_BROWSE) {
                    page->follow[i] = (uint8_t)(j + 1);
                    break;
                }
            }
            continue;
        }
        if (!key || key > CO_ROWS
            || (old[key - 1].op != CHOICE_PICK && old[key - 1].op != CHOICE_OPENING))
            continue;
        page->prior_layout = prior->layout;
        for (unsigned j = 0; j < page->count; j++) {
            unsigned dst = page->items[j].key;
            if (dst == KEY_BACK)
                page->follow[i] = (uint8_t)(j + 1);
            if (dst && dst <= CO_ROWS && menu->choice[dst - 1].op == old[key - 1].op
                && old[key - 1].token == menu->choice[dst - 1].token
                && old[key - 1].identity == menu->choice[dst - 1].identity) {
                page->follow[i] = (uint8_t)(j + 1);
                break;
            }
        }
    }
}

static void redraw(SquadUi *ui, const WingLink *link, const Campaign *campaign, const char *story,
                   const char *status, const char *note) {
    CoMenu *menu = &ui->menu;
    if (!menu->page || !ui->owner) {
        close_page(ui);
        return;
    }
    MenuChoice old[CO_ROWS];
    memcpy(old, menu->choice, sizeof old);
    bool directory_ready = menu->directory_ready;
    WingPanel panel;
    menu_draw(menu, link, campaign, story, status, note, false, &panel);
    const AcPage *last = &ui->frame.page;
    AcPage page = {.owner = ui->owner, .revision = last->revision, .layout = last->layout};
    compose(&page, ui, &panel, link, panel.connected ? campaign->points : NULL,
            pilot_advice(campaign));
    if (!page.count || !page.items[page.focus].key) {
        close_page(ui);
        return;
    }
    bool layout = !page.revision || decision_changed(&ui->shown, &panel)
                  || memcmp(menu->choice, old, sizeof old) || last->owner != page.owner
                  || last->count != page.count || last->focus != page.focus;
    for (unsigned i = 0; !layout && i < page.count; i++)
        layout = last->items[i].key != page.items[i].key
                 || last->items[i].expandable != page.items[i].expandable
                 || memcmp(last->items[i].label, page.items[i].label, sizeof page.items[i].label);
    if (layout || memcmp(last->items, page.items, sizeof page.items))
        page.revision = advance(&ui->serial);
    if (layout)
        page.layout = page.revision;
    if (menu_friends(menu) || menu->page == WING_DIRECTORY)
        follow_friend(&page, last, old, menu, directory_ready);
    if (menu->page == WING_POINTS && ui->shown.page == WING_POINTS && last->owner == page.owner
        && last->layout) {
        if (last->layout == page.layout) {
            page.prior_layout = last->prior_layout;
            memcpy(page.follow, last->follow, sizeof page.follow);
        } else {
            page.prior_layout = last->layout;
            for (unsigned i = 0; i < last->count; i++) {
                unsigned key = last->items[i].key;
                if (!key || key > CO_ROWS || old[key - 1].op != CHOICE_REVIEW)
                    continue;
                for (unsigned j = 0; j < page.count; j++) {
                    unsigned k = page.items[j].key;
                    if (k == KEY_BACK
                        || (k && k <= CO_ROWS && menu->choice[k - 1].op == CHOICE_OPEN
                            && menu->choice[k - 1].arg == WING_ACTIVE))
                        page.follow[i] = (uint8_t)(j + 1);
                    if (k && k <= CO_ROWS && menu->choice[k - 1].op == CHOICE_REVIEW
                        && point_equal(ui->shown.points[key - 1], panel.points[k - 1])) {
                        page.follow[i] = (uint8_t)(j + 1);
                        break;
                    }
                }
            }
        }
    }
    ui->shown = panel;
    ui->frame.page = page;
}

static unsigned choose(SquadUi *ui, CoMenu *dev, WingLink *link, const Campaign *campaign,
                       const AcRequest *q) {
    CoMenu *menu = &ui->menu;
    if (q->gesture == AC_OPEN || q->gesture == AC_SAVE_REVIEW) {
        bool offer = q->gesture == AC_SAVE_REVIEW;
        if (offer
            && (q->screen != AC_GARAGE || !q->revision || q->revision != ui->frame.save_review
                || ui->owner)) {
            ui->rejected++;
            return 0;
        }
        close_page(ui);
        ui->owner = q->owner;
        ui->screen = q->screen;
        *menu = (CoMenu){.native = true,
                         .peer = link->peer.id,
                         .room = campaign->room,
                         .tag = dev->tag,
                         .was_linked = live(link, campaign)};
        if (offer) {
            ui->frame.save_review = 0;
            ui->save_reviewed = ui->automatic_review = true;
            menu_page(menu, WING_CONFIRM_POINT);
            menu->point = ui->offered_save;
        } else
            menu_page(menu, home_page(link, campaign));
        return 0;
    }
    if (q->owner != ui->owner || q->screen != ui->screen
        || q->revision != ui->frame.page.revision) {
        ui->rejected++;
        return 0;
    }
    if (q->gesture == AC_BACK || q->key == KEY_BACK) {
        backpage(ui, link, campaign);
        return 0;
    }
    if (q->gesture != AC_SELECT)
        return 0;
    if (q->key == KEY_NEXT || q->key == KEY_PREV)
        return menu_input(menu, link, campaign, &ui->shown,
                          q->key == KEY_NEXT ? NAV_NEXT : NAV_PREV);
    if (!q->key || q->key > ui->shown.rows)
        return 0;
    MenuChoice item = menu->choice[q->key - 1];
    if (item.op == CHOICE_OPEN
        && ((item.arg == WING_ACTIVE && menu->page != WING_ACTIVE)
            || (item.arg == WING_POINTS && menu->page == WING_CONFIRM_POINT))) {
        backpage(ui, link, campaign);
        return 0;
    }
    ui->from_page = 0;
    unsigned result = menu_input(menu, link, campaign, &ui->shown, NAV_FIRST << (q->key - 1));
    if (menu->page != WING_CONFIRM_POINT)
        ui->automatic_review = false;
    else if (point_equal(menu->point, ui->offered_save))
        ui->save_reviewed = true;
    if (item.op == CHOICE_MARKER && menu->tag != item.arg) {
        menu->cursor = q->key - 1;
        dev->tag = menu->tag;
        dev->edge_since = 0;
    }
    return result;
}

static void received_notice(SquadUi *ui, const Campaign *campaign, uint64_t now) {
    /* A receipt belongs to the generation that was submitted, even if
       the menu was covered before the worker saw the acknowledgement. */
    if (ui->advice && !ui->accepted && ui->notice_key
        && ui->feedback.accepted_notice == ui->notice_key) {
        ui->accepted = now;
        if (!point_empty(ui->offering))
            ui->announced = ui->offering;
        if (ui->advice == ADVICE_CONNECTED)
            ui->arrival_until = 0;
        bool brief = ui->advice == ADVICE_CONNECTED || ui->advice == ADVICE_POINT + P_SAFE;
        ui->until = now + (ui->review ? 6500 : brief ? 2600 : 3500);
        ui->remind = now + 12500;
        if (campaign->report)
            campaign->report("ui.advice", ui->advice, 2,
                             now >= ui->requested ? now - ui->requested : 0);
    }
}

/* A timestamp on the toast *view* is not a receipt. For a live issue
   wait for its own callback before starting the readability interval.
   A replacement condition invalidates the key. There is no backlog. */
static void present(SquadUi *ui, const Campaign *campaign, uint64_t now, const char *line,
                    unsigned key, bool reminder, uint64_t review) {
    AcFrame *frame = &ui->frame;
    PointID point = {0};
    if (key == ADVICE_POINT + P_SAFE) {
        point = campaign->points->ui.rows[0].id;
        if (point_equal(point, ui->announced)
            && (ui->advice != key || !point_equal(point, ui->offering))) {
            line = NULL;
            key = 0;
            point = (PointID){0};
        }
    }
    uint16_t next[AC_LINE];
    ac_text(next, AC_LINE, line);
    bool change = ui->advice != key || ui->review != review || !point_equal(point, ui->offering)
                  || memcmp(ui->previous, next, sizeof next);
    if (change) {
        if (ui->advice && campaign->report)
            campaign->report("ui.advice", ui->advice, 0, !!ui->accepted);
        memcpy(ui->previous, next, sizeof next);
        ui->offering = point;
        ui->review = review;
        ui->advice = key;
        ui->notice_key = key ? advance(&ui->serial) : 0;
        ui->accepted = 0;
        ui->changed = ui->requested = now;
        ui->until = now + (reminder ? 3500 : 2900);
        ui->remind = now + 12500;
        if (key && campaign->report)
            campaign->report("ui.advice", key, 1, 0);
    } else if (reminder && now >= ui->remind && (!key || ui->accepted)) {
        ui->until = now + 2600;
        ui->remind = now + 12500;
        if (key) {
            ui->notice_key = advance(&ui->serial);
            ui->accepted = 0;
            ui->requested = now;
            if (campaign->report)
                campaign->report("ui.advice", key, 1, 1);
        }
    }
    frame->notice_key = frame->prompt = 0;
    frame->notice[0] = 0;
    if (!frame->suspended && !ui->owner && now >= ui->changed && now - ui->changed >= 140
        && ((key && !ui->accepted) || now < ui->until)) {
        memcpy(frame->notice, next, sizeof next);
        frame->notice_key = ui->notice_key;
        frame->prompt = review;
    }
}
