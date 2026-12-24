#ifndef TANDEM_MISSION_CHOICE_H
#define TANDEM_MISSION_CHOICE_H

/* A pilot chooses a row, not the cursor position that happens to be
   visible when the other player replies. The receipt belongs only to
   this visit to this player's own list. No peer data can create it. */
static bool local_choice_live(const Campaign *campaign) {
    const LocalChoice *choice = &story.choice;
    const StoryFrame *local = &story.me;
    return choice->id && choice->visit && choice->visit == story.menu_arm
           && choice->room == campaign->room && choice->epoch == campaign->epoch
           && choice->other == campaign->peer_epoch && campaign->linked && !story.post
           && !local->focus && !local->live && !local->pending && !local->film
           && campaign->mission == AC6_GARAGE_MISSION && !story.exit.active
           && !story.manual_launched && choice->mask == story.menu.mask
           && choice->mode == story.menu.mode && (choice->mask & bit_for(choice->id))
           && (!local->book || !local->cycle || same_journal(&choice->book, local));
}

static bool choice_matches(const Campaign *campaign, const Ballot *ballot) {
    const LocalChoice *choice = &story.choice;
    return ballot->kind == PLAN_SORTIE && choice->id == ballot->id && choice->mode == ballot->mode
           && (!choice->ticket || choice->ticket == ballot->ticket) && local_choice_live(campaign)
           && campaign->mission_view && campaign->now == story.menu_at
           && story.me.menu_mode == choice->mode && story.me.menu_mask == choice->mask
           && same_journal(&choice->book, &story.me);
}

static bool choose_row(const Campaign *campaign, uint16_t id) {
    const StoryFrame *local = &story.me;
    if (!id || !contract(id) || !story.menu_arm || !campaign->mission_view || !local->menu_mode
        || local->menu_mode != story.menu.mode || story.menu_at != campaign->now
        || local->menu_mask != story.menu.mask || !(local->menu_mask & bit_for(id)) || !local->book
        || !local->cycle || !campaign->room || !peer_fresh(campaign)
        || campaign->mission != AC6_GARAGE_MISSION || story.post || local->live || local->pending
        || local->film || local->focus || story.exit.active || story.manual_launched
        || (local->menu_mode == MODE_STORY && !(local->available & bit_for(id))))
        return false;
    if (local_choice_live(campaign) && story.choice.id == id) {
        trace(campaign, "sortie.repeat", id, local->menu_mode, campaign->host);
        return true;
    }
    story.choice = (LocalChoice){.visit = story.menu_arm,
                                 .mask = local->menu_mask,
                                 .room = campaign->room,
                                 .epoch = campaign->epoch,
                                 .other = campaign->peer_epoch,
                                 .id = id,
                                 .mode = local->menu_mode,
                                 .book = {.available = local->available,
                                          .cleared = local->cleared,
                                          .locked = local->locked,
                                          .chapter = local->chapter,
                                          .cycle = local->cycle}};
    trace(campaign, "sortie.choice", id, local->menu_mode, campaign->host);
    return true;
}

/* The normal game callback activates the focused row. Restore our OWN
   choice only when both are ready, and immediately verify the live row
   again. Never issue a blind activate if a menu move is asynchronous. */
static bool choice_focus(const Campaign *campaign, const Ballot *ballot) {
    const Ballot *other = &story.peer.plan;
    const Contract *entry = contract(ballot->id);
    if (!entry || !campaign->mission_view || !story.menu_arm || story.menu_at != campaign->now
        || !same_plan(ballot, other) || other->vote != VOTE_YES
        || (ballot->vote != VOTE_YES && !choice_matches(campaign, ballot)))
        return false;
    Menu current;
    if (!read_menu(campaign->read, campaign->image, campaign->mission_view, &current)
        || current.mode != ballot->mode || current.instance != story.menu.instance
        || current.mask != story.menu.mask || !(current.mask & bit_for(ballot->id)))
        return false;
    if (current.current == ballot->id)
        return true;
    if (recent(campaign->now, story.nav_at, 180))
        return false;
    story.nav_at = campaign->now;
    unsigned index = current.index[entry - contracts];
    bool moved = move_row(campaign->image, campaign->mission_view, index);
    trace(campaign, "sortie.refocus", ballot->id, index, moved);
    if (!moved || !read_menu(campaign->read, campaign->image, campaign->mission_view, &current)
        || current.mode != ballot->mode || current.instance != story.menu.instance
        || current.mask != story.menu.mask || current.current != ballot->id)
        return false;
    story.me.highlight = current.current;
    story.menu = current;
    return true;
}
#endif
