/* Reject inconsistent plans and area-local indices before replacing the peer snapshot. */
static bool known_or_nil(uint16_t id) {
    return !id || contract(id);
}

static bool field_action(unsigned kind) {
    return kind == PLAN_RETRY || kind == PLAN_RESTART;
}

static bool ballot_valid(const Ballot *ballot, bool host) {
    if (!ballot->kind)
        return !ballot->id && !ballot->ticket && !ballot->marker && !ballot->mode && !ballot->stage
               && !ballot->vote;
    if (!ballot->ticket || !story_activity(ballot->id) || ballot->kind > PLAN_RESTART
        || ballot->mode < MODE_STORY || (!field_action(ballot->kind) && !contract(ballot->id))
        || ballot->mode > MODE_REPLAY || ballot->stage < PLAN_PROPOSED
        || ballot->stage > PLAN_CANCELED || (!host && ballot->stage == PLAN_RELEASED)
        || ballot->vote > VOTE_NO
        || (ballot->stage >= PLAN_READY && ballot->stage <= PLAN_APPLIED
            && ballot->vote != VOTE_YES))
        return false;
    if (ballot->kind == PLAN_SORTIE && ballot->protection)
        return ballot->vote == VOTE_YES && ballot->protection >= SAVE_WAIT
               && ballot->protection <= SAVE_SKIP
               && (ballot->stage == PLAN_READY
                   || (ballot->protection == SAVE_SKIP
                       && (ballot->stage == PLAN_RELEASED || ballot->stage == PLAN_APPLIED)));
    return !ballot->marker
           || (ballot->kind == PLAN_RETRY && story_marker(story_map(ballot->id), ballot->marker));
}

static bool failure_edges(unsigned edges);

static bool terminal_echo(const StoryFrame *frame) {
    return frame->defeat && !frame->down && !frame->knockout && frame->defeat == frame->witness
           && frame->live && frame->outcome.stamp && frame->outcome.id == frame->live
           && frame->outcome.mode == frame->mode && failure_edges(frame->outcome.edges)
           && !frame->handoff && !frame->retry && !frame->pending && !frame->menu_mode
           && !frame->plan.kind && !frame->pause && !frame->film && !hall_retiring(&frame->hall)
           && frame->duo.state == DUO_FLYING && frame->duo.ticket;
}

static bool frame_valid(const StoryFrame *frame) {
    if (!outcome_valid(&frame->outcome)
        || (frame->live && frame->outcome.stamp
            && (frame->outcome.id != frame->live || frame->outcome.mode != frame->mode)))
        return false;
    if (!order_valid(&frame->order) || !hall_valid(&frame->hall))
        return false;
    if (hall_retiring(&frame->hall)) {
        /* Mutually exclusive uses of the same 32 bytes. During teardown
           a receipt can outlive its actor, never identify another one. */
        const HallWire *h = &frame->hall;
        if (frame->pending || frame->plan.kind || frame->order.stage || frame->cue.phase
            || frame->reel.phase || frame->retry || frame->pause || frame->clip || frame->duo.armed
            || (frame->live
                && (h->id != frame->live || h->mode != frame->mode
                    || (frame->host ? h->host : h->wing) != frame->epoch
                    || h->ticket != frame->duo.ticket)))
            return false;
    } else if (frame->live && frame->hall.source)
        return false;
    if (frame->order.stage && frame->order.stage != ORDER_WITHDRAW) {
        if (frame->consent != frame->order.id
            || (frame->order.stage == ORDER_REVIEW ? frame->launch != 0
                                                   : frame->launch != frame->order.ticket))
            return false;
    } else if (frame->launch)
        return false;
    if (!frame->seq || !cine_valid(&frame->cue) || !reel_valid(&frame->reel)
        || frame->version != STORY_VERSION || frame->table != STORY_SCHEMA
        || (frame->show.scene && !frame->cue.phase) || (frame->show.reel && !frame->reel.phase)
        || (frame->host ? (frame->show.scene == 1 || frame->show.reel == 1
                           || (frame->show.scene && frame->cue.phase == CINE_WAIT)
                           || (frame->show.reel && frame->reel.phase == REEL_READY))
                        : (frame->show.scene > 1 || frame->show.reel > 1))
        || frame->host > 1 || frame->mode > MODE_REPLAY || frame->menu_mode > MODE_REPLAY
        || frame->book > 1 || frame->cp > CP_SAVED || frame->film > 1 || frame->down > 1
        || (frame->retry && !field_action(frame->retry)) || !duo_wire_ok(&frame->duo)
        || (frame->duo.activity == DUO_GARAGE_GAP
            && (frame->live || frame->focus || frame->film || frame->pending || frame->menu_mode))
        || (frame->duo.activity == DUO_LOAD_VIEW
            && (!frame->live || !frame->focus || frame->film || frame->pending || frame->menu_mode))
        || frame->pause > 1 || frame->opened > PAUSE_BACK
        || (frame->opened == PAUSE_BACK
            && (frame->film || frame->pending || frame->menu_mode || !frame->mode))
        || (frame->pause && (!frame->revision || !frame->live)) || (frame->opened && !frame->pause)
        || (!!frame->scene != !!frame->clip) || (frame->skip && !frame->clip)
        || frame->scene == UINT32_MAX || frame->answer > 2 || frame->agreed > 2
        || frame->released > 2 || frame->focus > 1 || !known_or_nil(frame->due)
        || frame->handoff > NEXT_CYCLE || frame->dialog > PROMPT_REQUEST
        || (frame->answer && (!frame->dialog || frame->dialog == PROMPT_REQUEST))
        || (frame->dialog == PROMPT_TAKEN && !frame->released) || (frame->veto && frame->agreed)
        || frame->veto > 1
        || (frame->defeat
            && (!contract(frame->live) || (frame->down ? !frame->knockout : !terminal_echo(frame))))
        || frame->route_veto > 1
        || (frame->route_veto
            && (!contract(frame->live) || !contract(frame->live)->group
                || frame->consent == frame->live))
        || (frame->launch && !frame->consent) || (frame->agreed && frame->answer != frame->agreed)
        || (frame->released && frame->released != frame->agreed)
        || ((frame->available | frame->cleared | frame->locked | frame->menu_mask) & ~ALL_CONTRACTS)
        || (frame->available & (frame->cleared | frame->locked)) || frame->cycle > 10000
        || (!frame->book
            && (frame->available | frame->cleared | frame->locked | frame->chapter | frame->cycle))
        || (frame->live && !story_activity(frame->live)) || !known_or_nil(frame->pending)
        || !known_or_nil(frame->credit) || !known_or_nil(frame->consent)
        || !ballot_valid(&frame->plan, frame->host))
        return false;
    if (frame->menu_mode) {
        if (!(frame->menu_mask & bit_for(frame->highlight)))
            return false;
    } else if (frame->menu_mask || frame->highlight)
        return false;
    const Area *area = story_map(frame->live);
    if (!moment_valid(area, &frame->moments, frame->host != 0)
        || !milestone_valid(area, &frame->milestones)
        || !radio_valid(area, frame->radio, frame->speech) || !wave_valid(area, &frame->waves))
        return false;
    if (!supply_stages_valid(frame->supply, supply_mask(area)))
        return false;
    if ((frame->reading.page || frame->reading.left)
        && (!area || !frame->focus || !valid_page(frame->reading.page, frame->host != 0)
            || (frame->reading.left
                && (!moment_span(area)->limit
                    || frame->reading.left > 101u + 100u * moment_span(area)->limit))))
        return false;
    if ((!area && (frame->cp_history || frame->knockout || frame->witness))
        || (area && (area->n_marker > CP_MARK_BITS || (frame->cp_history >> area->n_marker)))
        || frame->down != !!frame->knockout || (frame->down && frame->witness))
        return false;
    if (frame->boarding_stage > BOARDING_DEPARTED
        || (!!frame->boarding_site != !!frame->boarding_stage)
        || (frame->boarding_site
            && (!area || frame->boarding_site > area->n_input
                || !story_travel(&sensors[area->input + frame->boarding_site - 1]))))
        return false;
    if (!gauge_valid(area, &frame->gauge) || (frame->gauge.rule && !frame->focus))
        return false;
    if (!frame->live && (frame->mode || frame->cp || frame->focus || frame->retry || frame->down))
        return false;
    if (!area && frame->cp == CP_SAVED)
        return false;
    if (frame->cp == CP_SAVED ? (!story_marker(area, frame->marker) || !frame->cp_cell
                                 || frame->cp_cell == UINT32_MAX)
                              : (frame->marker || frame->cp_cell))
        return false;
    if (duo_retry_load(frame->duo.ticket)
        && (!frame->epoch
            || frame->epoch == (frame->host ? frame->duo.arrival.host : frame->duo.arrival.wing)))
        return false;
    if ((frame->dialog || frame->veto) && (!area || !area->choice))
        return false;
    unsigned flags = area ? area->n_flag : 0;
    for (unsigned i = 0; i < FLAG_WORDS; i++) {
        unsigned n = flags >= 64 ? 64 : flags;
        if ((n < 64 && frame->known[i] >> n) || (frame->on[i] & ~frame->known[i]))
            return false;
        flags -= n;
    }
    uint32_t waiting_subject = 0, proved_subject = 0;
    for (unsigned i = 0; i < MAX_INPUTS; i++) {
        bool level = (frame->level[i / 64] >> (i % 64)) & 1;
        const InputRule *rule = story_rule(area, i);
        if (!rule) {
            if (level || frame->hit[i] || frame->cycles[i])
                return false;
        } else if (rule->kind == FILM_END) {
            if (level || (frame->hit[i] < 8 && (frame->cycles[i] >> frame->hit[i])))
                return false;
        } else if (phase_member(rule) || personal_exposure(area, i)
                   || (story_encounter(rule->kind)
                       && !td_permits(td_encounter(frame->live), area->mst, i))) {
            if (level || frame->cycles[i] || frame->hit[i])
                return false;
        } else if (story_phrase(rule)) {
            const PilotPhrase *phrase = phrase_rule(area, rule->event);
            if (!phrase || level || frame->cycles[i] || frame->hit[i] >= phrase->count
                || (i != phrase->first && frame->hit[i]))
                return false;
        } else if (story_boundary(rule)) {
            if (level || frame->cycles[i] || frame->hit[i] > CROSSING_RELEASED
                || (frame->hit[i] && boundary_key(area, i) != i))
                return false;
        } else if (story_unlock(rule)) {
            const OpeningRule *o = opening_for(area);
            unsigned x = frame->hit[i];
            if (!o || level || frame->cycles[i] || x > 15 || (x && !(x & SG_POLL))
                || ((x & SG_DONE) && !(x & SG_READY))
                || (i == o->finish && x && !(frame->hit[o->lead] & SG_DONE)))
                return false;
        } else if (rule->kind == ACCESS_DONE && circuit_for(area, i)) {
            /* The same completed control owns this pulse and verified AI result. */
            if (level
                || (frame->cycles[i]
                    && (!frame->hit[i] || (frame->cycles[i] != 1 && frame->cycles[i] != 3))))
                return false;
        } else if (story_encounter(rule->kind)) {
            if (ep_owner(frame) && frame->hit[i] && ep_rule(rule)) {
                if (proved_subject && proved_subject != rule->object)
                    return false;
                proved_subject = rule->object;
            }
            if ((level && !ep_shape(frame, rule, i, &waiting_subject))
                || (frame->hit[i] && !frame->host) || ((frame->cycles[i] & 1) != !!frame->hit[i])
                || (frame->hit[i] < 8 && (frame->cycles[i] >> frame->hit[i])))
                return false;
        } else if (frame->cycles[i] || (level && (!frame->hit[i] || !story_level(rule->kind))))
            return false;
    }
    /* A successful direct condition and an outstanding negative can
       share a lifetime, but one cannot sign a different actor's wait. */
    if (proved_subject
        && (!ep_airborne(frame) || !frame->host
            || (waiting_subject && waiting_subject != proved_subject)))
        return false;
    return !!(waiting_subject || proved_subject) == !!ep_owner(frame);
}
