/* Exchange phrase observations, never an instruction to complete a line. */
/* A report is the one target which satisfied the full native expression
   on one pilot. The remaining rows never carry pulses or sticky levels.
   No acknowledgement, passage or result is synthesized for the sender. */
static void phrase_tick(const Campaign *campaign, const Area *area, const InputRule *rule,
                        unsigned i) {
    const PilotPhrase *phrase = phrase_rule(area, rule->event);
    if (!phrase || phrase->first != i)
        return;
    Inputs *inputs = &story.input;
    StoryFrame *local = &story.me, *peer = &story.peer;
    uint64_t token = inputs->token, proof = atomic_load(&bridge.positive[i]);
    unsigned choice = (unsigned)(proof & 255);
    if (!inputs->out_seq[i] && (proof >> 8) == token && choice && choice < phrase->count) {
        local->hit[i] = inputs->out_seq[i] = (uint8_t)choice;
        inputs->since[i] = campaign->now;
        trace(campaign, "story.phrase", local->live, rule->event, choice);
        story.urgent = true;
    }
    if (local->hit[i] && !recent(campaign->now, inputs->since[i], 5000)) {
        local->hit[i] = 0;
        story.urgent = true;
    }
    if (atomic_load(&bridge.used[i]) == token && !inputs->recovered[i]) {
        inputs->recovered[i] = true;
        trace(campaign, "story.phrase-used", local->live, rule->event, inputs->received[i]);
    }
    uint8_t need = peer->hit[i];
    if (need && !inputs->received[i]) {
        inputs->received[i] = need;
        inputs->lease[i] = campaign->now;
    }
    bool armed = need && need < phrase->count && inputs->received[i] == need && !inputs->out_seq[i]
                 && !inputs->recovered[i] && recent(campaign->now, inputs->lease[i], 5000)
                 && recent(campaign->now, story.rx, 340) && campaign->world && campaign->synced
                 && local->focus && peer->focus && !local->pause && !peer->pause && !local->retry
                 && !peer->retry && !local->film && !peer->film && !peer->down;
    atomic_store(&bridge.cross_before[i], armed ? callback_now() + 225 : 0);
    atomic_store(&bridge.permit[i], armed ? (token << 8) | need : 0);
}
