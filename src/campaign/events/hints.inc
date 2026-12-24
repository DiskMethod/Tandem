/* Build hints from conditions the local mission is still polling. */
/* Only an outstanding local, currently polled stock condition can ask
   for a hint. The two observations of the unmet condition are separate
   from the world proof. This does not satisfy or release the event. */
uint16_t story_cleanup_wait(const Campaign *campaign) {
    const Inputs *inputs = &story.input;
    if (!campaign || !campaign->engine || !campaign->world || !campaign->synced || !campaign->linked
        || !campaign->guest || (campaign->down && campaign->peer_down) || !inputs->token
        || inputs->local != campaign->epoch || inputs->peer != campaign->peer_epoch
        || inputs->mission != campaign->mission || story.me.film || story.peer.film
        || story.me.pause || story.peer.pause || !story.me.focus || !story.peer.focus
        || !recent(campaign->now, story.rx, 450))
        return 0;
    const Area *area = story_map(campaign->mission);
    const WFinish *finish = area ? finish_wait(area->mst) : NULL;
    if (!finish || !story_simulation(campaign) || !campaign->scene
        || campaign->scene != campaign->peer_scene)
        return 0;
    const MomentSpan *span = moment_span(area);
    unsigned site = finish->site;
    if (site >= span->count || atomic_load(&bridge.moments.armed) != inputs->token)
        return 0;
    const MomentRule *rule = moments + span->first + site;
    float count = 0;
    memcpy(&count, &rule->value, sizeof count);
    if (rule->event != finish->event || rule->slot || rule->kind != MOMENT_HEALTH || rule->test != 5
        || rule->subject != finish->group || rule->operand || rule->guard || rule->lead
        || count != (float)finish->required)
        return 0;
    const MomentNode *node = bridge.moments.sites + site;
    uint64_t id = atomic_load(&node->occurrence), at = atomic_load(&node->observed);
    uint64_t start = atomic_load(&node->run_since), now = callback_now();
    unsigned edge = (unsigned)(id & 15);
    if (!edge || id >> 8 != inputs->token || !start || at < start || at - start < 1100
        || !recent(now, at, 280) || !atomic_load(&node->owner) || !atomic_load(&node->event)
        || atomic_load(&node->signal) == id || moment_edge(&story.me.moments, site) == edge
        || moment_edge(&story.peer.moments, site) == edge
        || (atomic_load(&node->consumed) & ~UINT64_C(0xf0)) == id
        || atomic_load(&node->occurrence) != id || atomic_load(&node->run_since) != start
        || atomic_load(&bridge.moments.armed) != inputs->token)
        return 0;
    return finish->group;
}

uint64_t story_lookout(const Campaign *campaign) {
    const Inputs *inputs = &story.input;
    if (!campaign || !td_detector(campaign->mission) || !campaign->engine || !campaign->world
        || !campaign->synced || !campaign->linked || !inputs->token
        || inputs->local != campaign->epoch || inputs->peer != campaign->peer_epoch
        || inputs->mission != campaign->mission || campaign->down || campaign->peer_down
        || story.me.film || story.peer.film || !story_simulation(campaign))
        return 0;
    return lookout_read(inputs->token);
}
