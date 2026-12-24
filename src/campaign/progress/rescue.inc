#ifndef TANDEM_STORY_RESCUE_H
#define TANDEM_STORY_RESCUE_H

/* One living pilot crossed a checkpoint. This is permission to recover
   the other AC in the current world, NOT to copy a checkpoint, change a
   mission flag, clear an objective or authorize a checkpoint restart.
   A second, independent KO beacon and live pose are checked in lifeline.h. */
static bool rescue_owner(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (!campaign || !campaign->world || !campaign->state || campaign->state->gate != GATE_INACTIVE
        || !campaign->down || campaign->peer_down || !story.cp_baseline || !local->down
        || peer->down || !local->focus || !peer->focus || local->film || peer->film || local->pause
        || peer->pause || story_paused() || local->pending || peer->pending
        || field_action(local->plan.kind) || field_action(peer->plan.kind) || !local->cp
        || peer->cp != CP_SAVED || !peer->marker || !peer->cp_cell || peer->cp_cell == UINT32_MAX
        || !recent(campaign->now, story.rx, 450) || !story_approved(campaign) || !recovery_window())
        return false;
    uint64_t bit = checkpoint_bit(local->live, peer->marker);
    return bit && local->knockout && local->knockout == peer->witness
           && !((story.previous_marks | peer->cp_history) & bit);
}

static bool rescue_split(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    if (campaign->scene != campaign->peer_scene || !campaign->scene || campaign->scene == UINT32_MAX
        || (peer->cp_cell != campaign->peer_scene && !map_key(story_map(peer->live), peer->cp_cell))
        || local->marker == peer->marker)
        return false;
    /* Empty or known pre-KO checkpoint only. Two *different new*
       checkpoints, an unreadable store or the same marker in a different
       physical cell are disagreement, not a survivor crossing. */
    return local->cp == CP_EMPTY
           || (local->cp == CP_SAVED
               && (checkpoint_bit(local->live, local->marker) & story.previous_marks));
}

static void rescue_tick(const Campaign *campaign) {
    const StoryFrame *peer = &story.peer;
    if (!rescue_owner(campaign) || !rescue_split(campaign)) {
        story.rescue.marker = 0;
        story.rescue.ready = false;
        return;
    }
    /* The living game must independently publish this new state on
       multiple advancing heartbeats after it acknowledged the same KO.
       Do not accumulate time by polling a retained frame or a pause. */
    if (story.rescue.epoch != campaign->epoch || story.rescue.peer != campaign->peer_epoch
        || story.rescue.marker != peer->marker || story.rescue.cell != peer->cp_cell
        || story.rescue.knockout != story.me.knockout
        || !recent(campaign->now, story.rescue.last, 450)) {
        story.rescue.epoch = campaign->epoch;
        story.rescue.peer = campaign->peer_epoch;
        story.rescue.marker = peer->marker;
        story.rescue.cell = peer->cp_cell;
        story.rescue.knockout = story.me.knockout;
        story.rescue.seq = peer->seq;
        story.rescue.since = story.rescue.last = campaign->now;
        story.rescue.ready = false;
        trace(campaign, "pilot.crossing", peer->live, peer->marker, peer->witness);
        return;
    }
    if ((int32_t)(peer->seq - story.rescue.seq) <= 0)
        return;
    story.rescue.last = campaign->now;
    story.rescue.seq = peer->seq;
    if (!story.rescue.ready && campaign->now - story.rescue.since >= 360) {
        story.rescue.ready = true;
        trace(campaign, "pilot.crossed", peer->live, peer->marker, peer->witness);
    }
}

uint16_t story_recovery(const Campaign *campaign) {
    if (!campaign || !campaign->engine || !rescue_owner(campaign))
        return 0;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    bool together =
        local->cp == CP_SAVED && local->marker == peer->marker && local->cp_cell == peer->cp_cell;
    if (!together
        && (!story.rescue.ready || story.rescue.epoch != campaign->epoch
            || story.rescue.peer != campaign->peer_epoch || story.rescue.knockout != local->knockout
            || story.rescue.marker != peer->marker || story.rescue.cell != peer->cp_cell
            || !recent(campaign->now, story.rescue.last, 450) || !rescue_split(campaign)))
        return 0;
    CheckpointInfo again = observe_checkpoint(campaign, local->marker, local->cp_cell);
    return again.state == local->cp && again.marker == local->marker && again.cell == local->cp_cell
               ? peer->marker
               : 0;
}

/* Only a natural region receipt on the OTHER game counts. A projection
   into our event graph never populates Inputs.last. A checkpoint can be
   shared (game state) while the second pilot is still physically below. */
uint16_t story_ascent(const Campaign *campaign) {
    if (!campaign || !campaign->world || !campaign->engine || !campaign->state
        || campaign->state->gate != GATE_INACTIVE || !campaign->synced || !campaign->linked
        || campaign->down || campaign->peer_down || campaign->action
        || campaign->scene != campaign->peer_scene || !campaign->scene
        || campaign->scene == UINT32_MAX)
        return 0;
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const Inputs *inputs = &story.input;
    const Area *area = story_map(local->live);
    const Passage *r = passage_for(area);
    if (!r || !inputs->token || inputs->mission != local->live || local->live != campaign->mission
        || inputs->local != campaign->epoch || inputs->peer != campaign->peer_epoch
        || !recent(campaign->now, story.rx, 320) || local->down || peer->down || local->film
        || peer->film || local->pause || peer->pause || story_paused() || !local->focus
        || !peer->focus || local->pending || peer->pending || local->boarding_site
        || peer->boarding_site || local->due || peer->due || !recovery_window()
        || field_action(local->plan.kind) || field_action(peer->plan.kind)
        || !story_approved(campaign) || local->cp != CP_SAVED || peer->cp != CP_SAVED
        || local->marker != peer->marker || local->cp_cell != peer->cp_cell
        || (local->cp_cell != campaign->scene && !map_key(area, local->cp_cell))
        || ((local->outcome.edges | peer->outcome.edges)
            & (ESD_CLEAR | ESD_RESULTS | ESD_OTHER | ESD_FOLLOW | ESD_CYCLE)))
        return 0;
    if (local->marker == r->passed) {
        if (inputs->last[r->sensor] || !recent(campaign->now, inputs->lease[r->sensor], 24000))
            return 0;
    } else if (local->marker == r->opened) {
        if (inputs->last[r->left] || inputs->last[r->right]
            || !recent(campaign->now, inputs->lease[r->left], 17000)
            || !recent(campaign->now, inputs->lease[r->right], 17000))
            return 0;
    } else
        return 0;
    CheckpointInfo actual = observe_checkpoint(campaign, local->marker, local->cp_cell);
    return actual.state == CP_SAVED && actual.marker == local->marker
                   && actual.cell == local->cp_cell
               ? local->marker
               : 0;
}
#endif
