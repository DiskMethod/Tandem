#ifndef TANDEM_STORY_OPENING_H
#define TANDEM_STORY_OPENING_H

static void visit_tick(const Campaign *campaign, const Area *area) {
    Inputs *inputs = &story.input;
    uint64_t t = inputs->token;
    const VisitRule *v = visit_for(area);
    if (v) {
        unsigned state = (atomic_load(&bridge.raised[v->input]) == t)
                         + 2u * (atomic_load(&bridge.used[v->input]) == t)
                         + 4u * (atomic_load(&bridge.visit.read) == t)
                         + 8u * (atomic_load(&bridge.visit.returned) == t)
                         + 16u * (atomic_load(&bridge.visit.timeout) == t);
        if (state != inputs->visit_bits) {
            trace(campaign, "story.visit", campaign->mission, v->signal, state);
            inputs->visit_bits = state;
        }
    }
    const OpeningRule *o = opening_for(area);
    if (o && !inputs->enqueued && atomic_load(&bridge.visit.enqueued) == t) {
        inputs->enqueued = true;
        trace(campaign, "story.enqueued", campaign->mission, o->event, inputs->visit_bits);
    }
}

/* "Can see the body" and "both controllers have started the fight"
   are different observations. Do not derive one from the other. */
static bool divergent_slots(const StoryFrame *local, const StoryFrame *peer) {
    return local->cp == CP_SAVED && peer->cp == CP_SAVED
           && (local->marker != peer->marker || local->cp_cell != peer->cp_cell);
}

static const char split_hint[] =
    "Different checkpoints. Restart the mission together or return to garage.";

bool story_checkpoint_split(const Campaign *campaign) {
    if (!campaign || !same_attempt(campaign) || retry_predecessor(&story.me, &story.peer)
        || retry_predecessor(&story.peer, &story.me))
        return false;
    unsigned conflict = duo_spawn_conflict(&story.me.duo, &story.peer.duo);
    return divergent_slots(&story.me, &story.peer)
           || (!story.departure.eligible && (conflict == RETRY_CELL || conflict == RETRY_LOCATION));
}

/* The native game may briefly save on opposite sides of a frame.
   Require an unchanged pair of positive observations before notifying.
   A KO can legitimately be one marker behind. The same checkpoint
   recorded on two different maps is not a delayed marker. */
static void checkpoint_watch(const Campaign *campaign) {
    Inputs *inputs = &story.input;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!divergent_slots(local, peer)) {
        if (inputs->split.told && local->cp == CP_SAVED && peer->cp == CP_SAVED)
            trace(campaign, "story.cp-align", local->live, local->marker, peer->marker);
        inputs->split.since = 0;
        inputs->split.told = false;
        return;
    }
    if (!inputs->split.since || inputs->split.a != local->marker || inputs->split.b != peer->marker
        || inputs->split.here != local->cp_cell || inputs->split.there != peer->cp_cell) {
        inputs->split.a = local->marker;
        inputs->split.b = peer->marker;
        inputs->split.here = local->cp_cell;
        inputs->split.there = peer->cp_cell;
        inputs->split.since = campaign->now;
        inputs->split.told = false;
    }
    bool split_transfer = local->marker == peer->marker && local->cp_cell && peer->cp_cell
                          && local->cp_cell != peer->cp_cell && local->down != peer->down;
    if (((local->down || peer->down) && !split_transfer) || !local->focus || !peer->focus
        || local->pause || peer->pause || local->film || peer->film
        || !recent(campaign->now, story.rx, 500) || field_action(local->plan.kind)
        || field_action(peer->plan.kind)) {
        inputs->split.since = campaign->now;
        return;
    }
    if (recent(campaign->now, inputs->split.since, split_transfer ? 6000 : 2600))
        return;
    story.issue = ISSUE_STARTS;
    if (split_transfer)
        story.cue = CUE_SPLIT_RESTART;
    if (!inputs->split.told) {
        trace(campaign, "story.cp-split", local->live, local->marker, peer->marker);
        note(campaign, split_hint);
        inputs->split.told = true;
    }
    say("%s", split_hint);
}

/* On each copy, wait at the actual registered expression. Either pilot
   can satisfy the comparison. A ready bit is not a synthetic source or a
   receipt: only the callback that returned true can announce DONE. Keep
   that receipt through reordered frames, pauses and a slower second poll. */
static void opening_tick(const Campaign *campaign, const Area *area, unsigned i) {
    Inputs *inputs = &story.input;
    StoryFrame *m = &story.me, *p = &story.peer;
    const OpeningRule *o = opening_for(area);
    if (!o || (i != o->lead && i != o->finish))
        return;
    uint64_t t = inputs->token, clock = callback_now();
    uint8_t before = m->hit[i], peer = p->hit[i];
    bool local = atomic_load(&bridge.raised[i]) == t;
    bool consumed = atomic_load(&bridge.used[i]) == t || (before & SG_DONE);
    bool previous = i == o->lead || ((m->hit[o->lead] & SG_DONE) && (p->hit[o->lead] & SG_DONE));
    bool passenger = m->down || p->down;
    bool eligible = previous && !(m->down && p->down) && !m->pause && !p->pause && !m->film
                    && !p->film && !field_action(m->plan.kind) && !field_action(p->plan.kind)
                    && m->focus && p->focus && recent(campaign->now, story.rx, 325)
                    && (passenger
                        || (!divergent_slots(m, p) && campaign->synced
                            && campaign->scene == campaign->peer_scene));
    bool observing = eligible && recent(clock, atomic_load(&bridge.inside_at[i]), 300)
                     && (atomic_load(&bridge.watching[i]) == t
                         || recent(campaign->now, inputs->gauge.seen[i], 325));
    bool origin = local || (peer & SG_SOURCE);
    bool ready = observing && (peer & SG_POLL) && origin;
    uint8_t next = consumed
                       ? SG_DONE | SG_READY | SG_POLL
                             | ((before & SG_DONE) ? (before & SG_SOURCE) : (local ? SG_SOURCE : 0))
                   : observing ? SG_POLL | (local ? SG_SOURCE : 0) | (ready ? SG_READY : 0)
                               : 0;
    bool grant = !consumed && ready && (before & SG_READY) && (peer & SG_READY);
    if (next != before) {
        m->hit[i] = next;
        story.urgent = true;
        trace(campaign, "story.unlock", m->live, i, next);
    }
    atomic_store(&bridge.cross_before[i], grant ? clock + 175 : 0);
    atomic_store(&bridge.permit[i], grant ? t : 0);
    if (!previous || !origin || (consumed && (peer & SG_DONE))) {
        inputs->since[i] = 0;
        return;
    }
    if (!inputs->since[i])
        inputs->since[i] = campaign->now;
    if (!recent(campaign->now, inputs->since[i], 1500) && !m->pause && !m->film
        && !divergent_slots(m, p) && !(m->down && p->down)) {
        say("Waiting for the same objective on both screens. Approach the terminal together.");
    }
}

/* Share only a pointer to static local ordinals with the world update.
   The world must additionally verify the current actor and an inactive
   controller. No actor pointer, pose, AP, or activation goes on this wire. */
const StagedGroup *story_staged(const Campaign *campaign) {
    const Inputs *inputs = &story.input;
    if (!campaign || !campaign->engine || !campaign->world || !inputs->token
        || inputs->local != campaign->epoch || inputs->peer != campaign->peer_epoch
        || inputs->mission != campaign->mission || atomic_load(&bridge.active) != inputs->token
        || !story_simulation(campaign))
        return NULL;
    const OpeningRule *o = opening_for(story_map(inputs->mission));
    if (!o || (story.me.hit[o->finish] & SG_DONE)
        || atomic_load(&bridge.used[o->finish]) == inputs->token)
        return NULL;
    return &o->actors;
}
#endif
