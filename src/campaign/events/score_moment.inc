#ifndef TANDEM_STORY_SCORE_MOMENT_H
#define TANDEM_STORY_SCORE_MOMENT_H

/* Conditions are not health setters. For a positive ratio wait, witness
   two independent, still-live samples across the exact compiled level.
   At zero AP, on a repair above the level, or on another incarnation, the
   live proof disappears. The terminal director is a separate policy. */
static enum ScoreDecision sc_moment(const Campaign *campaign, const MomentRule *rule,
                                    MomentNode *node, unsigned i, uint64_t id, uint64_t now,
                                    bool remote, bool local) {
    if (!campaign->step || (id & 255) != 1 || (!ed_level(rule) && !sc_effect(rule)))
        return SC_STOCK;
    ScoreBook *b = &story.input.score;
    ScoreCrossing *x = b->crossing + i;
    bool ratio = ed_level(rule);
    uint64_t previous = 0;
    if (ratio)
        previous = atomic_exchange(&node->decision, 0);
    if (!ed_live(campaign) || !ed_open(node, id, now))
        return SC_STOCK;
    bool effect = !ratio;
    if (effect && (!local || (!campaign->host && !remote)))
        return SC_STOCK;
    const ScoreReceipt *receipt = b->peer + i;
    const ScoreRow *source = &receipt->value;
    bool current =
        !campaign->host && source->cycle == 1 && recent(campaign->now, receipt->at, SC_FRESH);
    if (effect && !campaign->host && (!current || source->kind != SC_EFFECT))
        return SC_STOCK;
    WorldStep v;
    bool known = campaign->step(campaign, (uint16_t)rule->subject, UINT16_MAX, &v);
    uint64_t raw = atomic_load(&node->native_result);
    uint64_t at = atomic_load(&node->observed);
    if (ratio && raw != id && raw != (id | MOMENT_CAPTURE))
        return SC_STOCK;
    bool crossed = ratio && known && sc_sample(x, rule, &v, campaign->now);
    bool original = raw == (id | MOMENT_CAPTURE);
    if (atomic_load(&node->occurrence) != id)
        return SC_STOCK;
    if (campaign->host) {
        if (!known)
            return SC_STOCK;
        if (effect)
            sc_offer(campaign, SC_EFFECT, i, 1, (uint16_t)rule->subject, &v);
        else if (x->poll != at) {
            x->poll = at;
            if (crossed && original && local)
                sc_offer(campaign, SC_CROSS, i, 1, (uint16_t)rule->subject, &v);
            else if (remote && !original && !x->low && !local)
                sc_offer(campaign, SC_ABOVE, i, 1, (uint16_t)rule->subject, &v);
            else if (b->offer[i].at)
                b->offer[i] = (ScorePost){0};
        }
        return SC_STOCK;
    }
    if (!current)
        return SC_STOCK;
    if (local && remote && (source->kind == SC_EFFECT || source->kind == SC_CROSS)) {
        /* The ordinary native results already agree. Only defer the
           ballot while the matching local actor catches up. The native
           deadline is not extended, even if this datagram is repeated. */
        if (!known || !sc_covers(&v, source)) {
            ++b->delayed;
            if (campaign->interest)
                campaign->interest(campaign, (uint16_t)rule->subject, UINT16_MAX, WORLD_RECONCILE);
            return SC_DEFER;
        }
        return SC_STOCK;
    }
    if (effect || !receipt->paired || !known || source->life != v.life)
        return SC_STOCK;
    if (source->kind == SC_ABOVE && !remote && local && !x->low
        && recent(now, atomic_load(&node->started), 3100)) {
        /* Active opposition only. Do not turn a late host sample into
           permanent permission to block a local success. */
        atomic_store(&node->decision_until, ed_deadline(campaign, now, receipt->at, SC_FRESH));
        atomic_store(&node->decision, id);
        if (previous != id)
            trace(campaign, "clock.above", i, v.life, source->frame);
        return SC_DEFER;
    }
    if (source->kind != SC_CROSS || !remote || local || original || !crossed
        || !sc_covers(&v, source) || v.frame < receipt->paired
        || !recent(now, story.input.moments.peer_at[i], 1500) || !campaign->step_current
        || !campaign->step_current(campaign, &v))
        return SC_STOCK;
    /* The actor tracked from high through low on this PC. Host observed
       the original condition twice, the local native wait is still
       polling, and the local body has landed the later sample. The
       normal script witness and the two-way echo are still required. */
    uint64_t event = id | MOMENT_REPAIR;
    atomic_store(&node->decision_until, ed_deadline(campaign, now, receipt->at, SC_FRESH));
    atomic_store(&node->decision, event);
    if (previous != event) {
        ++b->eligible;
        trace(campaign, "clock.cross", i, v.life, source->frame);
    }
    return SCORE_RECOVER_LEVEL;
}
#endif
