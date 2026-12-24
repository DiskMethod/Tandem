#ifndef TANDEM_STORY_FILM_TICK_H
#define TANDEM_STORY_FILM_TICK_H

/* Repeated movie IDs aren't identities. Use the script, slot, registration
   number and the same admitted pair of live epochs. The last eight positive
   observations survive a lost packet or a fast transition to the next wait. */
static bool film_ended(const StoryFrame *frame, unsigned i, unsigned n) {
    unsigned seen = frame->hit[i];
    return n && seen >= n && seen - n < 8 && ((frame->cycles[i] >> (seen - n)) & 1);
}

static void film_tick(const Campaign *campaign, const InputRule *rule, unsigned i) {
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t current = atomic_load(&bridge.cycle[i]);
    if ((current >> 8) != inputs->token || !(current & 255))
        return;
    unsigned n = (unsigned)(current & 255);
    if (n > local->hit[i]) {
        unsigned shift = n - local->hit[i];
        local->cycles[i] = shift >= 8 ? 0 : (uint8_t)(local->cycles[i] << shift);
        local->hit[i] = (uint8_t)n;
        inputs->since[i] = 0;
        story.urgent = true;
    }
    if (n != local->hit[i])
        return;
    bool remote = film_ended(peer, i, n);
    if (atomic_load(&bridge.positive[i]) != current) {
        if (remote && local->film)
            inputs->sent_film = true;
        return;
    }
    if (!(local->cycles[i] & 1)) {
        local->cycles[i] |= 1;
        inputs->since[i] = campaign->now;
        story.urgent = true;
        trace(campaign, "cine.wait", local->live, rule->event, (rule->slot << 8) | n);
    }
    if (atomic_load(&bridge.passed[i]) == current)
        return;
    /* A movie can start much later on a slow client, or be omitted by
       AC6 on one side. Never require an unobserved show indefinitely.
       Timeout / Decline only lets AC6 evaluate its own result again. */
    unsigned limit = peer->film ? CINE_END_MS : peer->hit[i] == n ? 12000 : 6000;
    uint64_t ticket = show_key(SCRIPT_AFTER, (current << 8) | i);
    unsigned reason = remote                                                                 ? 1
                      : (campaign->action == CAMPAIGN_DECLINE || end_wait(campaign, ticket)) ? 2
                      : !recent(campaign->now, inputs->since[i], limit)                      ? 3
                                                                                             : 0;
    if (reason) {
        atomic_store(&bridge.passed[i], current);
        trace(campaign, "story.film", local->live, rule->event, reason);
        uint64_t elapsed = campaign->now - inputs->since[i];
        trace(campaign, "cine.wait-end", local->live, rule->event,
              (int64_t)(((elapsed > UINT32_MAX ? UINT32_MAX : elapsed) << 24)
                        | ((uint64_t)reason << 16) | ((uint64_t)rule->slot << 8) | n));
    } else if (recent(callback_now(), atomic_load(&bridge.inside_at[i]), 400)) {
        inputs->waiting_film = true;
        inputs->film_wait = ticket;
    }
}
#endif
