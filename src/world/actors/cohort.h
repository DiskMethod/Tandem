#ifndef TANDEM_SHARED_COHORT_H
#define TANDEM_SHARED_COHORT_H

/* Never infer the size of a group from the currently loaded slots. The
   roster is authored; a derived "remaining" is valid only if *every*
   member is known. No script permission is returned by this routine. */
bool world_cohort(const Campaign *campaign, uint16_t entity, WorldCohort *out) {
    if (!out)
        return false;
    *out = (WorldCohort){0};
    if (!wl_same(campaign) || !w_session(campaign) || !campaign->engine || campaign->duel
        || !ws.scan || campaign->scene != campaign->peer_scene || ws.now != campaign->now
        || !campaign->scene || campaign->scene == UINT32_MAX)
        return false;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject || !subject->count || subject->count > WORLD_COHORT
        || !!subject->named == wr_group(entity))
        return false;
    WorldCohort b = {.count = subject->count};
    unsigned rev = atomic_load(&w_revision);
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        const WLEntity *e = wl_at(i);
        if (!e || w_proxy(i) || w_staged_member(campaign->staged, i))
            return false;
        const WTrack *track = w_cached(i);
        unsigned word = j / WORLD_GROUP_BITS;
        uint32_t life = e->truth.life, mask = UINT32_C(1) << (j % WORLD_GROUP_BITS);
        if (!life || !track->life || track->inert || e->truth.frame != e->known
            || (campaign->host ? track->life : track->bound_to) != life || life != e->witness.life
            || track->life != e->witness.body || e->witness.revision != rev || !e->witness.active)
            return false;
        b.life[j] = life;
        if (e->truth.state == WORLD_ENDED && e->retired == life) {
            b.ended[word] |= mask;
            b.frame[j] = e->witness.end_frame;
            if (e->witness.concluded
                && (campaign->host ? track->terminal
                                   : (track->bar_defeat == life && track->proof_revision == rev)))
                b.confirmed[word] |= mask;
        } else if (e->truth.state == WORLD_ACTIVE && e->truth.ap && e->retired != life
                   && w_recent(campaign->now, e->observed, W_AUTH_MS)) {
            b.live[word] |= mask;
            if (ct_owned(track, life) && track->timeline.at.ap == e->truth.ap)
                b.frame[j] = campaign->host ? track->timeline.at.edge : track->timeline.at.frame;
            if (!track->terminal && track->seen == ws.sweep && track->ref.actor
                && wl_body(campaign, i, e) == BODY_PRESENT
                && w_recent(campaign->now, track->authority, W_AUTH_MS))
                b.confirmed[word] |= mask;
        }
    }
    if (rev != atomic_load(&w_revision))
        return false;
    *out = b;
    return true;
}

/* One request per authored subject, bounded cadence at each placement.
   Prefer unresolved members. This is useful BEFORE a native order can be
   inspected, not only after both games already saw the actor. */
void world_interest(const Campaign *campaign, uint16_t entity, uint16_t placement, WorldCue cue) {
    if (!wl_same(campaign) || !w_session(campaign) || !campaign->engine || campaign->duel
        || campaign->scene != campaign->peer_scene || (campaign->down && campaign->peer_down)
        || cue < WORLD_PREPARE || cue > WORLD_RECONCILE)
        return;
    const WSubject *subject = w_subject(w_route(campaign->mission), entity);
    if (!subject)
        return;
    bool scan = false;
    for (unsigned j = 0; j < subject->count; j++) {
        unsigned i = w_members[subject->first + j];
        if (placement != UINT16_MAX && placement != i)
            continue;
        WLEntity *e = wl_at(i);
        if (!e || w_proxy(i) || w_staged_member(campaign->staged, i)
            || (e->truth.state == WORLD_ENDED && e->witness.concluded)
            || (e->cue >= cue && w_recent(campaign->now, e->interest, 180)))
            continue;
        WorldBody b = wl_body(campaign, i, e);
        if (b == BODY_PRESENT && w_recent(campaign->now, e->observed, 120)
            && cue != WORLD_ACTIVATION)
            continue;
        e->cue = cue;
        e->interest = campaign->now;
        if (campaign->host && b == BODY_PRESENT && cue == WORLD_ACTIVATION)
            w_track(i)->rush = true;
        if (world_pending(b))
            scan = true;
    }
    if (scan && ws.visit == ws.queued && !w_recent(campaign->now, ws.scan, 80)
        && !w_recent(campaign->now, ws.alert_scan, W_SCAN)) {
        ws.alert_scan = campaign->now;
        ws.rescan = true;
    }
}
#endif
