#ifndef TANDEM_STORY_RADIO_TICK_H
#define TANDEM_STORY_RADIO_TICK_H

/* Admission is bilateral while both are actually polling the same
   authored continuation. A receipt is a comparison, never an instruction to
   play, stop or skip. No pause, voice forwarding or ESD calls here. */
static void speech_send(RadioTx tx, RadioRx rx) {
    StoryFrame *local = &story.me;
    if (memcmp(&local->radio, &tx, sizeof tx) || memcmp(&local->speech, &rx, sizeof rx)) {
        local->radio = tx;
        local->speech = rx;
        story.urgent = true;
    }
}

static void speech_drop(void) {
    atomic_store(&bridge.radio.node.scope, 0);
    atomic_store(&bridge.radio.node.invite, 0);
    atomic_store(&bridge.radio.node.grant, 0);
    story.input.radio = (RadioWork){0};
    speech_send((RadioTx){0}, (RadioRx){0});
}

/* On a short one-way echo gap the partner may still be speaking. Keep
   the existing observation (not its authority) through the shared pause.
   A new line, actor/mission change, positive answer while disconnected,
   or the first stale controller drops it. No new permission is issued. */
static void speech_interrupt(const Campaign *campaign) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    const DuoDeparture *departure = &story.departure;
    MilestoneNode *n = &bridge.radio.node;
    uint64_t scope = atomic_load(&n->scope);
    uint64_t gap = duo_silence(departure, campaign->now);
    if (!scope || scope >> 16 != story.input.token || !same_attempt(campaign) || !campaign->world
        || !campaign->scene || campaign->scene != campaign->peer_scene
        || (local->down && peer->down) || local->film || peer->film || local->retry || peer->retry
        || local->dialog || peer->dialog || campaign->action == CAMPAIGN_DECLINE
        || field_action(local->plan.kind) || field_action(peer->plan.kind) || !departure->settled
        || departure->pending || departure->interrupted || departure->local != campaign->epoch
        || departure->other != campaign->peer_epoch || local->duo.state != DUO_FLYING
        || peer->duo.state != DUO_FLYING || local->duo.ticket != peer->duo.ticket
        || gap < DUO_HICCUP || gap >= FRESH || atomic_load(&n->negative) != scope
        || !recent(callback_now(), atomic_load(&n->polled), 410)) {
        speech_drop();
        return;
    }
    atomic_store(&n->grant, 0);
    atomic_store(&n->until, 0);
}

static void speech_tick(const Campaign *campaign, const Area *area) {
    const StoryFrame *local = &story.me, *peer = &story.peer;
    RadioReader *r = &bridge.radio;
    MilestoneNode *n = &r->node;
    RadioWork *w = &story.input.radio;
    uint64_t voice = atomic_load(&r->accepted);
    if (story.input.token && (voice >> 24) == story.input.token
        && voice != story.input.last_voice) {
        story.input.last_voice = voice;
        unsigned who = (local->down ? 1u : 0u) | (peer->down ? 2u : 0u);
        trace(campaign, "story.voice", local->live, voice & 16383u,
              ((voice >> 14) & 1023u) | (who << 10));
    }
    uint64_t stamp = atomic_load(&n->scope), now = callback_now();
    if (!stamp || stamp >> 16 != story.input.token || !(uint16_t)stamp) {
        speech_send((RadioTx){0}, (RadioRx){0});
        return;
    }
    unsigned id = atomic_load(&r->identity);
    RadioTx tx = {(uint16_t)stamp, (uint8_t)(id >> 8), (uint8_t)id};
    const RadioRule *rule = radio_rule(area, tx.key);
    unsigned exact = radio_exact(area, tx);
    if ((!rule && !exact) || !tx.turn || !recent(now, atomic_load(&r->born), RADIO_LIFE_MS)) {
        speech_drop();
        return;
    }
    if (w->paired != stamp)
        *w = (RadioWork){.paired = stamp};
    bool busy = atomic_load(&n->negative) == stamp;
    bool polling = busy && recent(now, atomic_load(&n->polled), 410);
    bool positive = atomic_load(&n->positive) == stamp;
    bool withdrew = atomic_load(&n->retracted) == stamp;
    uint64_t done = atomic_load(&n->finished), since = atomic_load(&n->started);
    unsigned end = (done >> 8) == stamp ? (unsigned)(done & 255) : 0;
    if (!end && (withdrew || (busy && !polling && !positive))) {
        speech_drop();
        return;
    }
    if (!end && !busy) {
        speech_send((RadioTx){0}, (RadioRx){0});
        return;
    }
    /* A spectator can still be listening. The bound cue on each PC
       must remain unchanged even when the mission uses alternatives. */
    bool eligible = campaign->engine && campaign->world && campaign->synced && campaign->guest
                    && !local->film && !peer->film && local->focus && peer->focus && !local->pause
                    && !peer->pause && !(local->down && peer->down) && !local->retry && !peer->retry
                    && !local->dialog && !peer->dialog && campaign->action != CAMPAIGN_DECLINE
                    && !field_action(local->plan.kind) && !field_action(peer->plan.kind);
    bool fresh = eligible && recent(campaign->now, story.rx, 340);
    bool variant = peer->radio.key != tx.key;
    bool matched =
        radio_together(area, tx, peer->radio) && (!w->other || w->facing == peer->radio.key);
    if (!w->other && polling && matched && fresh
        && (peer->speech.phase == MS_POLL
            || (peer->speech.phase == MS_POSITIVE && peer->speech.echo == tx.ticket))
        && (!variant || recent(now, atomic_load(&r->born), 1500))) {
        w->other = peer->radio.ticket;
        w->facing = peer->radio.key;
        if (variant && rule)
            trace(campaign, "story.radio-pair", rule->event, tx.key, peer->radio.key);
    }
    bool paired = matched && w->other == peer->radio.ticket && peer->speech.echo == tx.ticket
                  && peer->speech.phase >= MS_POLL && peer->speech.phase <= MS_SHARED;
    bool retain =
        eligible && atomic_load(&n->invite) == stamp && recent(campaign->now, story.rx, DUO_HICCUP);
    /* A fast local completion can precede the first round-trip. The
       provisional hold only bridges an exact live partner poll, never
       grants completion, and expires with its original short budget. */
    bool pending = fresh && matched && !variant && w->other == peer->radio.ticket
                   && peer->speech.phase == MS_POLL && !peer->speech.echo;
    bool invite = !end && busy && !withdrew && (((fresh || retain) && paired) || pending);
    unsigned phase = end ? (end == MS_PEER ? MS_SHARED : MS_NATIVE)
                     : positive && w->other
                         ? (paired && peer->speech.phase >= MS_POSITIVE ? MS_ECHO : MS_POSITIVE)
                         : MS_POLL;
    if (atomic_load(&n->scope) != stamp)
        return;
    /* Keep waiting for a slower speaker only with a renewed receipt for
       the very same line. The poll invitation still expires in 320 ms.
       An unrelated, absent or stale speaker cannot hold the story. */
    if (paired && !variant && fresh && invite)
        atomic_store(&r->coupled, stamp);
    atomic_store(&n->until, invite ? now + 320 : 0);
    atomic_store(&n->invite, invite ? stamp : 0);
    atomic_store(&n->grant, invite && paired && fresh && positive && peer->speech.phase >= MS_ECHO
                                ? stamp
                                : 0);
    if (end && w->reported != stamp) {
        w->reported = stamp;
        w->closed = now;
        uint64_t elapsed = since && now >= since ? now - since : 0;
        if (rule)
            trace(campaign, "story.radio", local->live, rule->event,
                  (int64_t)(((elapsed > 65535 ? 65535 : elapsed) << 24) | (end << 16)
                            | (tx.turn << 8) | tx.key));
        uint64_t born = atomic_load(&r->born);
        unsigned line = (rule ? rule->line : exact) % 10000;
        trace(campaign, "story.speech-end", line, ((int64_t)tx.ticket << 16) | end,
              (int64_t)(((since >= born ? since - born : 0) << 24)
                        | (elapsed > 65535 ? 65535 : elapsed)));
    }
    uint64_t queued = atomic_load(&r->queued);
    if (rule && end && queued >> 8 == stamp && w->order != stamp) {
        trace(campaign, "story.radio-order", local->live, rule->event,
              (int64_t)(((queued & 255) << 16) | (tx.turn << 8) | tx.key));
        w->order = stamp;
    }
    if (end && !recent(now, w->closed, 1050)) {
        speech_drop();
        return;
    }
    speech_send(tx, (RadioRx){w->other, (uint8_t)phase, (uint8_t)end});
}
#endif
