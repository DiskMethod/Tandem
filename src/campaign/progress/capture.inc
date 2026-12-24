/* Choose when to offer an earned, stable journal to the recovery worker. No disk I/O here. */
uint64_t story_point_awards(void) {
    const OutcomeWork *outcome = &story.outcome;
    const StoryFrame *local = &story.me;
    return local->book && local->cycle && local->cycle == outcome->claim_cycle
               ? outcome->fresh_claims & local->cleared
               : 0;
}

uint16_t story_point_leg(void) {
    const OutcomeWork *outcome = &story.outcome;
    return outcome->chain_claims && !outcome->rolled && outcome->entered_uncleared && outcome->token
                   && outcome->chain_leg == story.me.live && outcome->origin == story.me.cycle
                   && story.me.mode == MODE_STORY
                   && !(outcome->chain_claims & bit_for(outcome->chain_leg))
               ? outcome->chain_leg
               : 0;
}

uint64_t story_point_passage(void) {
    const OutcomeWork *outcome = &story.outcome;
    uint64_t chain = outcome->chain_claims;
    /* Only a closed run of locally cleared, originally uncleared sorties.
       The final peer outcome, writer, matching book, cycle and idle
       garage are checked separately by after_clear_capture. */
    return chain && (chain & (chain - 1)) && outcome->chain_leg && !outcome->rolled
                   && outcome->chain_leg == story.me.outcome.id
                   && outcome->chain_leg == story.me.credit && (chain & bit_for(outcome->chain_leg))
                   && !(chain & ~story_point_awards()) && !(chain & ~outcome->required)
                   && !(chain & outcome->expected)
               ? chain
               : 0;
}

bool story_can_recap(const Campaign *campaign) {
    const StoryFrame *local = &story.me;
    if (!campaign || !campaign->world || campaign->mission != AC6_GARAGE_MISSION
        || !atomic_load(&installed) || story.exit.active || local->live || local->focus
        || local->pending || local->retry || local->launch || local->film || reel_busy(&local->reel)
        || story.input.reader.local || story_reading() || story_wait_ticket() || story.post
        || waiting_result() || (local->plan.kind && local->plan.stage != PLAN_CANCELED))
        return false;
    unsigned room = story_lobby();
    if (room == LOBBY_DESIGN || room == LOBBY_STORE)
        return false;
    /* Display only. Do not restart an announcement at each short
       presentation gap. Authoritative samples below still expire at
       240ms and no missing frame can start or advance a capture. */
    return room == LOBBY_GARAGE || room == LOBBY_SORTIE || hangar_phase() != HANGAR_ABSENT
           || (local->menu_mode && recent(campaign->now, story.menu_at, MENU_MS));
}

static bool point_departing(const Ballot *ballot) {
    /* Highlighting, proposing and voting never run the stock row.
       Only RELEASE may start that transition. Retry, actual pending
       selections, movies, loads and native handoffs still veto capture. */
    return ballot->kind && ballot->stage != PLAN_CANCELED
           && !(ballot->kind == PLAN_SORTIE
                && (ballot->stage == PLAN_PROPOSED || ballot->stage == PLAN_READY));
}

/* A copy of the post-sortie files is a background operation, NOT an
   invitation to drive the menu. Both campaigns must have independently
   reported the same fresh clear and left the exact admitted attempt.
   A radio conversation in the garage need not own a command list. */
static bool after_clear_capture(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const OutcomeWire *a = &local->outcome, *b = &peer->outcome;
    const OutcomeWork *outcome = &story.outcome;
    return campaign->world && campaign->mission == AC6_GARAGE_MISSION
           && campaign->peer_mission == AC6_GARAGE_MISSION && story.writer == WRITER_IDLE
           && !local->pause && !peer->pause && !story.input.reader.local && !story_reading()
           && !story_wait_ticket() && !outcome->rolled && !outcome->token && outcome->epoch
           && campaign->epoch == outcome->epoch + 1 && outcome->entered_uncleared
           && outcome->origin == local->cycle && story.credit_cycle == local->cycle && local->credit
           && local->credit == peer->credit && local->credit == a->id && a->mode == MODE_STORY
           && same_outcome(a, b) && (a->edges & b->edges & ESD_CLEAR)
           && !((a->edges | b->edges) & (ESD_CYCLE | ESD_FOLLOW))
           && (story_point_awards() & bit_for(a->id)) && hangar_uncovered();
}

/* The actual turn drops the old journal's credit and claim fields.
   Preserve that distinction. Only a new worker snapshot can request
   this evidence. An ending never becomes a made-up regular clear. */
static bool after_turn_capture(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const OutcomeWork *outcome = &story.outcome;
    const OutcomeWire *a = &local->outcome, *b = &peer->outcome;
    if (!outcome->rolled || outcome->token || !outcome->verified_turn
        || outcome->verified_turn != a->stamp || !outcome->epoch
        || campaign->epoch != outcome->epoch + 1 || !outcome->origin
        || outcome->origin != outcome->from_cycle || !outcome->source || outcome->source != a->id
        || a->mode != MODE_STORY || !same_outcome(a, b) || !(a->edges & b->edges & ESD_CLEAR)
        || ((a->edges | b->edges) & ESD_FOLLOW) || !next_book_seen(local, outcome)
        || !next_book_seen(peer, outcome))
        return false;
    const Area *area = story_map(a->id);
    const SequenceArea *sequence = area ? sequence_area(area) : NULL;
    return sequence && sequence->ending && campaign->world
           && campaign->mission == AC6_GARAGE_MISSION
           && campaign->peer_mission == AC6_GARAGE_MISSION && story.writer == WRITER_IDLE
           && !local->pause && !peer->pause && !story.input.reader.local && !story_reading()
           && !story_wait_ticket() && hangar_uncovered();
}

static unsigned query_point(const Campaign *campaign, PointBook *out, bool *between,
                            bool include_turn) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (between)
        *between = false;
    *out = (PointBook){0};
    if (!campaign || !campaign->linked || !atomic_load(&installed) || story.exit.active
        || hall_retiring(&peer->hall))
        return 0;
    if (story_personal(campaign->mission) || story_personal(campaign->peer_mission))
        return 0;
    if (local->live || local->focus || contract(campaign->mission) || story.post || local->launch)
        return PR_AWAY;
    if (!peer_fresh(campaign) || !recent(campaign->now, story.rx, 750)
        || local->epoch != campaign->epoch || peer->epoch != campaign->peer_epoch
        || peer->saw_epoch != campaign->epoch || local->film || peer->film
        || reel_busy(&local->reel) || reel_busy(&peer->reel) || local->pending || local->retry
        || story.manual_launched || point_departing(&local->plan))
        return 0;
    bool garage = campaign->mission == AC6_GARAGE_MISSION || story_lobby() != LOBBY_UNKNOWN
                  || local->menu_mode;
    if (!garage)
        return campaign->mission < 0 && !campaign->world ? PR_REST : 0;
    /* Ordinary requests still need a positive interactive menu. Only
       the mailbox sampler can ask for the more restrictive end-of-run
       background path. It cannot authorize votes or prove a usable list. */
    bool gap = false, background = false;
    if (!local->menu_mode && story_lobby() == LOBBY_UNKNOWN) {
        enum HangarPhase phase = hangar_phase();
        if (campaign->mission != AC6_GARAGE_MISSION)
            return PR_REST;
        background =
            between && phase != HANGAR_PRESENT
            && (after_clear_capture(campaign) || (include_turn && after_turn_capture(campaign)));
        if (!background && phase == HANGAR_ABSENT)
            return PR_REST;
        gap = !background && phase == HANGAR_BETWEEN;
        if (gap && (!between || story.writer != WRITER_IDLE))
            return PR_REST;
    }
    if (!local->book || !local->cycle || !(local->available | local->cleared)
        || !recent(campaign->now, story.book_at, 650))
        return PR_REST;
    *out =
        (PointBook){local->cleared, local->locked, local->available, local->chapter, local->cycle};
    unsigned flags = PR_REST | PR_GARAGE;
    if (story.writer != WRITER_IDLE)
        return flags | PR_WRITING;
    if (!story.outcome.expected && !outcome_pending(local, peer) && story.departure.confirmed
        && duo_silence(&story.departure, campaign->now) < DUO_HICCUP && !peer->live && !peer->focus
        && !peer->pending && !peer->launch && !peer->retry && !point_departing(&peer->plan)
        && !waiting_result() && matching_books(local, peer))
        flags |= PR_BOOKS;
    if (background) {
        if (flags & PR_BOOKS)
            return flags | PR_AFTER_CLEAR | (story_point_passage() ? PR_CHAIN : 0);
        *out = (PointBook){0};
        return PR_REST;
    }
    if (gap) {
        if (flags & PR_BOOKS)
            *between = true;
        else
            *out = (PointBook){0};
        return PR_REST;
    }
    if ((flags & PR_BOOKS) && story.outcome.rolled && story.outcome.from_cycle == 10000
        && next_book_seen(local, &story.outcome))
        flags |= PR_CAPPED_TURN;
    /* An inhabited garage alone does not prove that Missions works.
       Record a positive, shared story-list observation separately. */
    /* The recovery worker samples between menu callbacks. Use only the recent scalar copy from the
     * menu reader. The live view is already out of scope. */
    if ((flags & PR_BOOKS) && recent(campaign->now, story.menu_at, MENU_MS)
        && local->menu_mode == MODE_STORY && story.menu.mode == MODE_STORY
        && story.menu.mask == local->menu_mask && peer->menu_mode == MODE_STORY
        && (local->menu_mask & peer->menu_mask & local->available))
        flags |= PR_LIST;
    return flags;
}

unsigned story_read_point(const Campaign *campaign, PointBook *out, bool *between) {
    return query_point(campaign, out, between, false);
}

bool story_read_capture(const Campaign *campaign, StoryCapture *out) {
    if (!out)
        return false;
    *out = (StoryCapture){0};
    bool between = false;
    PointBook book;
    unsigned flags = query_point(campaign, &book, &between, true);
    if (!(flags & PR_BOOKS) || between || !campaign->room || !campaign->epoch
        || !campaign->peer_epoch)
        return false;
    bool turn = after_turn_capture(campaign);
    if (!turn && !after_clear_capture(campaign))
        return false;
    *out = (StoryCapture){.book = book,
                          .room = campaign->room,
                          .host_epoch = campaign->host ? campaign->epoch : campaign->peer_epoch,
                          .wing_epoch = campaign->host ? campaign->peer_epoch : campaign->epoch,
                          .receipt = story.me.outcome.stamp,
                          .mission = story.me.outcome.id,
                          .from_cycle = story.outcome.origin,
                          .rollover = turn,
                          .passage = turn ? 0 : story_point_passage()};
    return true;
}
