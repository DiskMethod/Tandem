#ifndef TANDEM_WORLD_WITHDRAWAL
#define TANDEM_WORLD_WITHDRAWAL

/* AC6 may finish a basic combatant AND disable its placement between
   two world samples. Neither missing nor hidden is an ending. Accept
   only a terminal on the same previously observed combat life. */
static bool wx_same_combat(const Campaign *campaign, unsigned i, uint32_t life) {
    const WLEntity *entity = wl_at(i);
    const WTrack *track = w_track(i);
    return entity && life && wl_can_talk(campaign) && av_listening(campaign)
           && al_ordinary(wl.map, i) && !track->ref.ac && !w_staged_member(campaign->staged, i)
           && !track->terminal && !track->inert && track->seen == ws.sweep && track->ref.actor
           && track->life && entity->witness.life == life && entity->witness.body == track->life
           && entity->witness.revision == atomic_load(&w_revision)
           && entity->witness.active >= track->bound
           && w_recent(campaign->now, entity->witness.active, W_VITAL_MS) && ct_owned(track, life)
           && w_keep(&track->ref, campaign->read)
           && w_hostile(campaign->read, campaign->self->actor, track->ref.actor);
}

/* The first zero was queued while the placement was visible. The next
   independent native observation shows BOTH zero AP and an end bit on
   that exact incarnation. Identify its last visible placement, not a
   command to activate or hide it. Never advertise an archived pose. */
static void wx_capture(const Campaign *campaign, unsigned i, WFrame *frame) {
    if (!campaign->host || frame->flags != (W_HIDDEN | W_DEFEAT) || frame->health
        || !wx_same_combat(campaign, i, frame->lifetime))
        return;
    const WTrack *track = w_track(i);
    const WLEntity *entity = wl_at(i);
    const WLFact *a = &entity->truth;
    if (!track->sent || !track->drains || track->applied_hp || track->phase != W_DRAINED
        || !track->dry_at || track->dry_at < entity->witness.active
        || !w_recent(campaign->now, entity->observed, WD_EXPIRE)
        || entity->observed >= campaign->now || entity->observed < track->dry_at
        || entity->known != a->frame || !a->frame || a->state != WORLD_EMPTY || a->ap
        || a->life != frame->lifetime || a->base != frame->base || a->maximum != frame->maximum
        || (a->placement ^ frame->placement) != 1 || (a->placement & 1))
        return;
    frame->placement = a->placement;
    frame->flags = W_DEFEAT | W_WITHDRAWN;
    if (campaign->report)
        campaign->report("world.exit-seen", i, frame->lifetime, campaign->now - track->dry_at);
}

/* No new binding, transform, wake, replay of a weapon, or attempt
   against a locally protected actor. The ordinary AP setter and native
   ending checks still run. If either local observation is missing the
   actor can only finish on its own game. */
enum WXOutcome { WX_SKIP, WX_OBSERVED, WX_CHECK };

static enum WXOutcome wx_local(const Campaign *campaign, unsigned i, const WFrame *frame,
                               const WLive *live) {
    const WTrack *track = w_track(i);
    if (campaign->host || !wx_same_combat(campaign, i, frame->lifetime) || !track->last_frame
        || track->bound_to != frame->lifetime || track->blocked_life >= frame->lifetime
        || w_motion_at(w_remote(i)) < track->bound
        || !w_recent(campaign->now, track->timeline.sample, W_VITAL_MS)
        || frame->placement != (live->spawn & ~1u) || frame->base != (uint32_t)live->ap.base
        || frame->maximum != (uint32_t)live->ap.maximum || track->timeline.spawn != frame->placement
        || (live->retiring & 0x40))
        return WX_SKIP;
    /* AC6 may already have hidden the local copy too. Record a real
       ending without asking it to show, move, spend AP or die again. */
    if (!live->ap.current && (live->ended & 7))
        return WX_OBSERVED;
    if ((live->blocked & 1) || (live->seat.flags & 3) || live->seat.want != 4)
        return WX_SKIP;
    if (!live->ap.current)
        return track->set_zero == frame->lifetime ? WX_CHECK : WX_SKIP;
    TandemRead read = campaign->read;
    uint8_t bits;
    return w_playing(live) && track->timeline.at.ap && !av_blocked(&track->ref, read)
                   && GET(track->ref.actor, 0x365, bits) && !(bits & 0x20)
                   && av_open(read, track->ref.data, 0x33) != AV_NONE && w_keep(&track->ref, read)
               ? WX_CHECK
               : WX_SKIP;
}
#endif
