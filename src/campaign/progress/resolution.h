#ifndef TANDEM_STORY_RESOLUTION_H
#define TANDEM_STORY_RESOLUTION_H

/* A result is a veto over a competing recovery, not an award. Positive
   evidence can arrive through three paths: the interpreter callback, the
   peer snapshot, or a new entry in this attempt's local book. Never
   infer any of these from a boss AP value, a timeout or a previous win. */
enum {
    RESOLUTION_BOOK = 1u << 8,
    RESOLUTION_WIN = ESD_CLEAR | ESD_RESULTS | ESD_FOLLOW | ESD_CYCLE | RESOLUTION_BOOK,
    RESOLUTION_END = RESOLUTION_WIN | ESD_OTHER
};

static bool same_outcome(const OutcomeWire *a, const OutcomeWire *b) {
    return a->stamp && a->stamp == b->stamp && a->id == b->id && a->mode == b->mode;
}

static bool live_receipt(void) {
    const OutcomeWork *outcome = &story.outcome;
    const StoryFrame *local = &story.me;
    return outcome->token && local->live && outcome->epoch == local->epoch && local->outcome.stamp
           && local->outcome.id == local->live && local->outcome.mode == local->mode;
}

/* Take the union while the two reports still refer to this admission.
   The network worker can deliver a result and the next loading record
   between two engine steps. Only a new outcome token clears this latch. */
static void remember_finish(void) {
    if (!live_receipt())
        return;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    OutcomeWork *outcome = &story.outcome;
    if (same_outcome(&local->outcome, &peer->outcome) && local->saw_epoch
        && peer->epoch == local->saw_epoch && peer->saw_epoch == local->epoch)
        outcome->finish_seen |= peer->outcome.edges & RESOLUTION_END;
    if (outcome->entered_uncleared && local->mode == MODE_STORY && local->book && local->cycle
        && local->cycle == outcome->origin && (local->cleared & bit_for(local->live)))
        outcome->finish_seen |= RESOLUTION_BOOK;
}

static unsigned own_edges(void) {
    uint64_t raw = atomic_load(&bridge.outcome);
    return story.me.outcome.edges | (raw >> 8 == story.outcome.token ? (uint8_t)raw : 0);
}

static unsigned finish_signals(void) {
    if (!live_receipt())
        return 0;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    unsigned edges = story.outcome.finish_seen | own_edges();
    if (same_outcome(&local->outcome, &peer->outcome))
        edges |= peer->outcome.edges;
    return edges & RESOLUTION_END;
}

/* Both commands must come from the SAME interpreter. A single menu
   request or decline is not a loss. Do not combine two half reports. */
static bool failure_edges(unsigned edges) {
    return !(edges & RESOLUTION_WIN)
           && (edges & (ESD_OFFER | ESD_OTHER)) == (ESD_OFFER | ESD_OTHER);
}

static bool failed_sortie(void) {
    if (story.split_stamp || story.interrupted_retry)
        return true;
    return live_receipt()
           && (failure_edges(own_edges())
               || (same_outcome(&story.me.outcome, &story.peer.outcome)
                   && failure_edges(story.peer.outcome.edges)));
}

/* A deliberate recovery after a failed mission is still allowed. A
   successful result, queued handoff or changed winning book must not
   be overwritten, even by a vote already on the way to the other AC. */
static bool result_preempts_retry(bool automatic) {
    return !!(finish_signals() & (automatic ? RESOLUTION_END : RESOLUTION_WIN))
           || (live_receipt()
               && (story.me.handoff
                   || (same_outcome(&story.me.outcome, &story.peer.outcome) && story.peer.handoff)))
           || (automatic && (story.split_stamp || story.split_held));
}
#endif
