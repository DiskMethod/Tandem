#ifndef TANDEM_CIRCUIT_TICK_H
#define TANDEM_CIRCUIT_TICK_H

static bool scan_in_progress(const Area *area, const InputRule *rule, const GaugeState *s,
                             uint64_t t) {
    return rule->kind == ACCESS_DONE && !rule->witness && !story_travel(rule)
           && !single_door(area, rule) && s->trying == rule->object && s->holding && s->receiver
           && duty_scan(t, s->receiver, callback_now());
}

static void circuit_tick(const Campaign *campaign, const Area *area, unsigned i, bool finished) {
    const TdCircuit *p = circuit_for(area, i);
    if (!p)
        return;
    unsigned j = (unsigned)(p - td_circuits);
    Inputs *inputs = &story.input;
    uint64_t token = inputs->token, now = callback_now();
    CircuitReceipt *r = bridge.circuits + j;
    const WaveSpan *span = wave_span(area);
    if (!token || !span || p->arm >= span->length)
        return;
    const WaveCheck *output = inputs->waves.row + p->arm;
    if (finished && !inputs->circuits[j].accepted)
        inputs->circuits[j].accepted = campaign->now;
    bool live = campaign->engine && campaign->linked && campaign->synced && campaign->world
                && campaign->guest && campaign->scene && campaign->scene == campaign->peer_scene
                && story.me.focus && story.peer.focus && !story.me.pause && !story.peer.pause
                && !story.me.film && !story.peer.film && !story.me.retry && !story.peer.retry
                && !(story.me.down && story.peer.down) && atomic_load(&bridge.active) == token
                && recent(campaign->now, story.rx, 350)
                && recent(campaign->now, inputs->circuits[j].accepted, 29000);
    /* With no local status the original inverse is immediately true.
       Do not advance the other script at button time: the original
       timed alternative might still have twelve seconds left to run.
       Require its specific AI order AND the local actor readback first. */
    bool native = atomic_load(&r->seen) == token && recent(now, atomic_load(&r->at), 30000);
    bool shared = atomic_load(&r->used) == token;
    const WaveArm *arm = wave_arms + span->base + p->arm;
    uint64_t called = atomic_load(&bridge.waves.at[arm->rule - span->first]);
    bool proved = native && !shared && output->matched && called && called >= atomic_load(&r->at);
    uint8_t mask = story.me.hit[i] && native && !shared ? (proved ? 3 : 1) : 0;
    if (story.me.cycles[i] != mask) {
        story.me.cycles[i] = mask;
        story.urgent = true;
    }
    bool permit = live && !output->matched && !output->closed && !native && !shared
                  && story.peer.hit[i] && story.peer.hit[i] == inputs->received[i]
                  && story.peer.cycles[i] == 3;
    atomic_store(&r->until, permit ? now + 250 : 0);
    atomic_store(&r->approved, permit ? token : 0);
    unsigned progress = native | ((atomic_load(&r->inverse) == token) << 1) | (shared << 2)
                        | (permit ? 8u : 0u) | (output->matched ? 16u : 0u)
                        | (output->met ? 32u : 0u);
    if (progress && inputs->circuits[j].report != progress) {
        inputs->circuits[j].report = progress;
        trace(campaign, "story.circuit", p->actor, (p->event << 8) | p->slot, progress);
    }
}
#endif
