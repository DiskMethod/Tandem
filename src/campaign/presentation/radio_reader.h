#ifndef TANDEM_STORY_RADIO_READER_H
#define TANDEM_STORY_RADIO_READER_H

/* f57(0) asks whether the owner is free. It does NOT identify a line.
   Never intercept the wait that clears a previous speaker. Admit only
   the empty -> exact accepted line transition on the mission channel,
   followed by an actual busy poll on that very same local owner. */
typedef struct {
    uintptr_t channel, manager;
    uint64_t token, subject;
    unsigned key, line;
} RadioIntent;

static void radio_retire(void) {
    RadioReader *r = &bridge.radio;
    uint64_t scope = atomic_load(&r->node.scope);
    if (scope && atomic_load(&r->node.finished) >> 8 != scope)
        atomic_compare_exchange_strong(&r->node.scope, &scope, 0);
}

static RadioIntent radio_begin(TandemRead read, const Area *area, uint64_t token, uintptr_t owner,
                               const StoryTalkCall *call) {
    uint32_t script, prev;
    uintptr_t channel, manager;
    uint64_t subject;
    if (!token || !read || call->code != 1 || call->query || call->argc != 4 || call->known != 15
        || call->arg[0] <= 0 || call->arg[1] != -1 || call->arg[2] != -1 || call->arg[3] != 1
        || !area || !sequence_area(area) || (unsigned)call->arg[0] / 10000u != 10000u + area->mst
        || !GET(owner, 8, manager) || !GET(owner, 0x10, channel) || !GET(owner, 0x28, subject)
        || !GET(channel, 0, script) || script != sequence_area(area)->script
        || !GET(channel, 4, prev) || prev != UINT32_MAX || !story_ptr(read, channel, 0x48, subject)
        || !story_ptr(read, manager, 0x48, owner))
        return (RadioIntent){0};
    unsigned line = (unsigned)call->arg[0];
    return (RadioIntent){channel, manager, token, subject, radio_key(area, line), line};
}

static uint64_t radio_next_serial(_Atomic(uint64_t) *counter, uint64_t token, unsigned bits) {
    uint64_t value = atomic_load(counter), mask = (1u << bits) - 1;
    for (;;) {
        uint64_t n = 1;
        if (value >> bits == token) {
            n = value & mask;
            if (!n || n == mask)
                n = 0;
            else
                ++n;
        }
        uint64_t next = (token << bits) | n;
        if (atomic_compare_exchange_weak(counter, &value, next))
            return next;
    }
}

static void radio_registered(TandemRead read, uintptr_t image, const Area *area, uintptr_t owner,
                             const RadioIntent *intent) {
    RadioReader *r = &bridge.radio;
    const RadioRule *rule = radio_rule(area, intent->key);
    uintptr_t hub, chan = intent->channel;
    uint32_t line, script;
    uint8_t accepted, active;
    uint64_t subject = intent->subject, token = intent->token;
    if (!token || !read || !area || !sequence_area(area)
        || intent->line / 10000u != 10000u + area->mst || atomic_load(&bridge.active) != token
        || !story_ptr(read, owner, 8, intent->manager)
        || !story_ptr(read, intent->manager, 0x48, owner) || !story_ptr(read, owner, 0x10, chan)
        || !story_ptr(read, chan, 0x48, subject) || !GET(chan, 4, line) || line != intent->line
        || !GET(chan, 0x3c, accepted) || accepted != 1 || !GET(chan, 0x2d, active) || active != 1
        || !GET(image, RADIO_HUB, hub) || !GET(hub, 0x51f0, script)
        || script != sequence_area(area)->script || !story_ptr(read, hub, 0x51e8, subject)
        || !story_ptr(read, image, RADIO_HUB, hub) || !story_ptr(read, owner, 0x10, chan)
        || atomic_load(&bridge.active) != token)
        return;
    /* Record only the latest accepted mission-channel cue between game
       ticks, never the audio or text. Bits 63:24 are this local visit;
       the sequence exposes a coalesced observation. Diagnostic coverage
       must not expand the authored whitelist of post-line handshakes. */
    uint64_t observed = atomic_load(&r->accepted);
    while (atomic_load(&bridge.active) == token) {
        unsigned n = observed >> 24 == token ? ((observed >> 14) & 1023u) + 1u : 1u;
        uint64_t value = (token << 24) | ((uint64_t)(n & 1023u) << 14) | (line % 10000u);
        if (atomic_compare_exchange_weak(&r->accepted, &observed, value))
            break;
    }
    unsigned family = radio_family(area, intent->key);
    if (!radio_span(area) || (rule && (rule->line != line || !family)))
        return;
    uint64_t stamp = radio_next_serial(&r->seq, token, 16);
    RadioTx tx = {.ticket = (uint16_t)stamp, .key = (uint8_t)intent->key};
    if (rule)
        tx.turn = (uint8_t)radio_next_serial(&r->turn[family - 1], token, 8);
    else
        tx = radio_cue(area, tx.ticket, line);
    atomic_store(&r->node.scope, 0);
    if (!tx.turn || !tx.ticket)
        return; /* saturate until the next epoch */
    atomic_store(&r->context, chan);
    atomic_store(&r->subject, subject);
    atomic_store(&r->node.owner, intent->manager);
    atomic_store(&r->identity, (tx.key << 8) | tx.turn);
    atomic_store(&r->born, callback_now());
    if (atomic_load(&bridge.active) == token)
        atomic_store(&r->node.scope, stamp);
}

static void radio_poll(TandemRead read, uintptr_t owner, uint64_t token, const Area *area,
                       const StoryTalkCall *call, TalkResult *result) {
    RadioReader *r = &bridge.radio;
    MilestoneNode *node = &r->node;
    uint64_t stamp = atomic_load(&node->scope);
    if (!token || stamp >> 16 != token || !(uint16_t)stamp
        || atomic_load(&node->finished) >> 8 == stamp || !call->query || call->code != 57
        || call->argc != 1 || call->known != 1 || call->arg[0] || result->type != 2
        || (unsigned)result->value > 1)
        return;
    uint64_t now = callback_now(), born = atomic_load(&r->born), subject = atomic_load(&r->subject);
    unsigned identity = atomic_load(&r->identity);
    RadioTx tx = {(uint16_t)stamp, (uint8_t)(identity >> 8), (uint8_t)identity};
    const RadioRule *rule = radio_rule(area, tx.key);
    uint32_t expected = rule ? rule->line : radio_exact(area, tx);
    uintptr_t mgr = atomic_load(&node->owner), chan = atomic_load(&r->context);
    uint32_t line, script;
    uint8_t playing;
    /* Accept normal line retirement only after the same line was observed busy. */
    if (!read || !expected || now < born || now - born >= RADIO_LIFE_MS
        || !story_ptr(read, owner, 8, mgr) || !story_ptr(read, mgr, 0x40, owner)
        || !story_ptr(read, owner, 0x18, chan) || !story_ptr(read, owner, 0x28, subject)
        || !story_ptr(read, chan, 0x48, subject) || !GET(chan, 0, script)
        || script != sequence_area(area)->script || !GET(chan, 4, line) || !GET(chan, 0x2d, playing)
        || !((line == expected && playing == 1)
             || (line == UINT32_MAX && !playing && atomic_load(&node->negative) == stamp))
        || !story_ptr(read, owner, 0x18, chan) || atomic_load(&bridge.active) != token) {
        atomic_compare_exchange_strong(&node->scope, &stamp, 0);
        return;
    }
    unsigned limit = atomic_load(&r->coupled) == stamp ? RADIO_EXACT_MS : RADIO_HOLD_MS;
    joint_poll(node, mgr, token, stamp, now, limit, result);
}

static void radio_read(TandemRead read, uintptr_t image, uintptr_t owner, uintptr_t args,
                       uint64_t token, const Area *area, TalkResult *result) {
    uint64_t obligation = atomic_load(&bridge.outcome) >> 8;
    StoryTalkCall call = {.query = 1, .code = 57};
    if (!obligation || !radio_span(area) || story_map((uint16_t)obligation) != area
        || callback_now() >= atomic_load(&bridge.outcome_until)
        || !mission_source(read, image, (uint16_t)obligation, owner, true)
        || !talk_args(read, image, args, &call))
        return;
    radio_poll(read, owner, token, area, &call, result);
}

/* Observe the first matching local event append separately. A released
   f57 is not a queue entry, much less proof that its objective completed. */
typedef struct {
    uint64_t scope;
    uintptr_t manager;
    unsigned count, event;
} RadioOrder;

static RadioOrder radio_order(TandemRead read, const Area *area, uintptr_t owner, uint64_t token,
                              const StoryTalkCall *call) {
    RadioReader *r = &bridge.radio;
    uint64_t stamp = atomic_load(&r->node.scope);
    if (call->code != 214 || call->query || call->argc != 2 || call->known != 3 || call->arg[0]
        || !stamp || stamp >> 16 != token || atomic_load(&r->node.finished) >> 8 != stamp
        || atomic_load(&r->queued) >> 8 == stamp)
        return (RadioOrder){0};
    const RadioRule *rule = radio_rule(area, atomic_load(&r->identity) >> 8);
    uintptr_t mgr = atomic_load(&r->node.owner);
    MilestoneQueue q;
    if (!rule || call->arg[1] != rule->event || !story_ptr(read, owner, 8, mgr)
        || !story_ptr(read, mgr, 0x48, owner) || !milestone_queue(read, mgr, &q))
        return (RadioOrder){0};
    return (RadioOrder){stamp, mgr, (unsigned)((q.end - q.first) / 32), rule->event};
}

static void radio_queued(TandemRead read, const Area *area, uintptr_t owner, RadioOrder intent) {
    if (!intent.scope || intent.scope >> 16 != atomic_load(&bridge.active))
        return;
    bool added = event_appended(read, area, owner, intent.manager, intent.count, 0, intent.event);
    if (atomic_load(&bridge.radio.node.scope) == intent.scope)
        atomic_store(&bridge.radio.queued, (intent.scope << 8) | (added ? 1u : 2u));
}
#endif
