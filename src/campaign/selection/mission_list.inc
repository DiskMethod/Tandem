/* Bind input to the live list visit, not just a highlighted row. */
/* Keep a menu's contents briefly, never the view. The engine cannot be
   invoked from the overlay, network or observer. */
static uint16_t menu_tick(const Campaign *campaign, bool fresh) {
    StoryFrame *local = &story.me;
    Menu list = {0};
    story.review.clicked = false;
    bool same_maps = campaign->epoch == local->epoch && campaign->peer_epoch == local->saw_epoch;
    if (!fresh || !same_maps || !campaign->library || campaign->mission != AC6_GARAGE_MISSION
        || story.post || local->live || local->pending || local->film || crew_required())
        atomic_store(&bridge.opening, 0);
    uint16_t clicked = 0;
    if (campaign->mission_view
        && read_menu(campaign->read, campaign->image, campaign->mission_view, &list)) {
        uint64_t press = atomic_exchange(&bridge.pressed, 0);
        uint64_t opening = atomic_exchange(&bridge.opening, 0);
        bool same = same_maps && story.menu_arm && list.mode == story.menu.mode
                    && list.mask == story.menu.mask && list.instance == story.menu.instance;
        if (same && (press >> 16) == story.menu_arm && (list.mask & bit_for((uint16_t)press)))
            clicked = (uint16_t)press; /* pointer movement after a press isn't a different press */
        else if (same && press && press == story.review.prompt
                 && press == atomic_load(&bridge.review) && story.review.arm == story.menu_arm
                 && (uint16_t)press == list.current) {
            story.review.clicked = true;
            clicked = list.current;
        }
        if (!same) {
            atomic_store(&bridge.armed, 0);
            atomic_store(&bridge.invitation, 0);
            Journal current;
            if (opening && !story.menu_arm && !local->menu_mode && !local->focus
                && (uint8_t)(opening >> 16) == list.mode && (list.mask & bit_for((uint16_t)opening))
                && recent(callback_now(), opening >> 24, 350)
                && list.instance == atomic_load(&bridge.opening_instance)
                && list.mask == atomic_load(&bridge.opening_mask)
                && read_journal(campaign, &current) && same_journal(&current, local)) {
                clicked = (uint16_t)opening;
                trace(campaign, "sortie.open", clicked, list.mode, campaign->host);
            }
            story.menu_arm = ((uint64_t)serial() << 8) | list.mode;
            trace(campaign, "story.menu", list.current, list.mode, (int64_t)list.mask);
        }
        story.menu = list;
        story.menu_at = campaign->now;
        story.previous_mode = list.mode;
        story.menu_turn = atomic_load(&control.menu_turn);
        local->menu_mask = list.mask;
        local->menu_mode = list.mode;
        local->highlight = list.current;
        if (fresh) {
            atomic_store(&bridge.list_instance, list.instance);
            atomic_store(&bridge.list_mask, list.mask);
            atomic_store(&bridge.menu_expires, callback_now() + MENU_INPUT_MS);
            atomic_store(&bridge.capture_until, callback_now() + 8000);
            atomic_store(&bridge.armed, story.menu_arm);
        } else {
            atomic_store(&bridge.armed, 0);
            atomic_store(&bridge.invitation, 0);
        }
    } else if (campaign->mission_view || !fresh || !same_maps
               || !recent(campaign->now, story.menu_at, MENU_MS)) {
        local->menu_mode = 0;
        local->menu_mask = 0;
        local->highlight = 0;
        /* A hitch is not Back. Keep only the interceptor's identity,
           not a list, a vote or a journal witness. The *next* real
           press must pass read_menu both before and after the update.
           An intervening UI screen, new map or lost peer revokes it. */
        if (story.menu_arm && fresh && !campaign->mission_view
            && campaign->mission == AC6_GARAGE_MISSION && same_maps && !local->focus
            && !local->pending && !story.post && !hangar_ready()
            && atomic_load(&control.menu_turn) - story.menu_turn <= 1
            && recent(campaign->now, story.menu_at, MENU_INPUT_MS))
            return 0;
        story.menu_arm = 0;
        if (campaign->mission_view)
            atomic_store(&bridge.opening, 0);
        atomic_store(&bridge.armed, 0);
        atomic_store(&bridge.pressed, 0);
        atomic_store(&bridge.invitation, 0);
    }
    return clicked;
}

static bool cross_route(const Ballot *ballot) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!matching_books(local, peer))
        return true;
    if (ballot->mode != MODE_STORY)
        return false;
    return !(local->available & bit_for(ballot->id));
}

static bool needs_result(const StoryFrame *a, const StoryFrame *b) {
    if (!a->credit || !b->book)
        return false;
    return !(b->cleared & bit_for(a->credit));
}

static bool waiting_result(void) {
    return needs_result(&story.me, &story.peer) || needs_result(&story.peer, &story.me);
}

/* An unanswered receipt can be retried by selecting that same story
   mission if AC6 still offers it. Likewise let a naturally offered
   successor resolve a missing direct handoff. Neither path clears the
   receipt; only the actual local journal or admission can do that. */
static bool pending_other(const Ballot *ballot) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!outcome_pending(local, peer))
        return false;
    if (ballot->mode != MODE_STORY
        || (result_disputed(local, peer) && ballot->id != local->outcome.id))
        return true;
    for (unsigned i = 0; i < 2; i++) {
        const StoryFrame *side = i ? peer : local;
        const Contract *last = contract(side->outcome.id);
        if (side->handoff == NEXT_CHAIN && last && last->follow == ballot->id)
            continue;
        if ((side->handoff && side->outcome.id != ballot->id)
            || (side->due && side->due != ballot->id))
            return true;
    }
    return false;
}
